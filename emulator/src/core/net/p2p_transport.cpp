// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <bit>
#include <cstring>
#include <ctime>
#include <iterator>
#include <string>
#include <tuple>
#include <fmt/format.h>

#include "common/logging/log.h"
#include "common/time_of_day.h"
#include "core/net/p2p_transport.h"

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#endif

namespace Core::Net::P2P {

struct DatagramBinding {
    struct Packet {
        std::vector<u8> payload;
        Endpoint from;
        u16 src_vport;
    };
    u16 vport = 0;
    std::shared_ptr<Readiness> readiness;
    std::optional<std::pair<Endpoint, u16>> peer; // set by SetPeer
    std::deque<Packet> queue;
    size_t bytes = 0;
};

struct Connection {
    ConnectionKey key;
    Protection protection;
    std::unique_ptr<TcpConnection> tcp;
    std::shared_ptr<Readiness> readiness;
    std::weak_ptr<ListenerState> listener; // during handshake
    bool pending_accept = false;           // not in accept queue yet
    bool released = true;                  // no socket owns it
    u32 reported_retransmissions = 0;
};

struct ListenerState {
    u16 vport = 0;
    int backlog = 1;
    Protection protection;
    std::shared_ptr<Readiness> readiness;
    std::deque<std::shared_ptr<Connection>> accept_queue;
    int half_open = 0;
    bool closed = false;
};

namespace {

auto Canonical(const Endpoint& e) {
    std::array<u8, 16> address{};
    u16 port = 0;
    u32 scope = 0;
    if (e.Family() == AF_INET) {
        const auto* in = reinterpret_cast<const sockaddr_in*>(&e.addr);
        std::memcpy(address.data(), &in->sin_addr, 4);
        port = in->sin_port;
    } else if (e.Family() == AF_INET6) {
        const auto* in6 = reinterpret_cast<const sockaddr_in6*>(&e.addr);
        std::memcpy(address.data(), &in6->sin6_addr, 16);
        port = in6->sin6_port;
        scope = in6->sin6_scope_id;
    }
    return std::tuple{e.Family(), address, port, scope};
}

// Relay protocol. Every packet starts with the magic and a kind;
// addresses are IPv4, 4 bytes + 2 bytes port, network order.
//   Register:    count, count addresses we are known by      (to the relay)
//   RegisterAck: accepted count, our address as the relay sees it
//   Send:        destination address, our address, payload   (to the relay)
//   Receive:     sender address, payload                     (from the relay)
constexpr std::array<u8, 4> RelayMagic{'F', 'Z', 'R', '1'};
enum RelayKind : u8 { RelayRegister = 1, RelayRegisterAck = 2, RelaySend = 3, RelayReceive = 4 };
constexpr size_t RelayHeaderSize = RelayMagic.size() + 1;
constexpr size_t RelayAddressSize = 6;
constexpr size_t RelayMaxIdentities = 4;
// The signaling handshake retries every 500 ms and gives up after 30 s.
constexpr auto RelayDirectTimeout = std::chrono::seconds(3);     // no direct answer: add the relay
constexpr auto RelayDirectFresh = std::chrono::seconds(15);      // direct traffic this recent wins
constexpr auto RelayConfirmed = std::chrono::seconds(15);        // relayed traffic this recent
constexpr auto RelayProbeInterval = std::chrono::seconds(5);     // direct copy while on the relay
constexpr auto RelayRegisterInterval = std::chrono::seconds(10); // the relay forgets after 30 s
constexpr auto RelayRegisterRetry = std::chrono::seconds(2);
constexpr auto RelayAckLifetime = std::chrono::seconds(30);
// A relay carrying peers is asked more often, so a dead one is left within a few seconds.
constexpr auto RelayInUseInterval = std::chrono::seconds(2);
constexpr auto RelayAckTimeout = std::chrono::seconds(3); // registers unanswered: relay is down
// A peer that sends through several relays delivers each packet through all of them within
// milliseconds; one that has settled on a relay goes quiet on the others.
constexpr auto RelaySettledWindow = std::chrono::seconds(1);
constexpr auto RelayRttSlack = std::chrono::milliseconds(5); // closer than this: list order wins
constexpr size_t RelayMaxUnconfirmed = 3;
constexpr size_t RelayMaxPaths = 256;
constexpr size_t MaxPlainQueue = 8;
// The relay served to other players, with the limits of the standalone one.
constexpr auto ServedLifetime = std::chrono::seconds(30);
constexpr size_t ServedMaxClients = 64;
constexpr size_t ServedMaxPacket = 2048;

constexpr u32 Bit(size_t i) {
    return 1u << i;
}

void PutRelayAddress(std::vector<u8>& out, const Endpoint& e) {
    const auto* in = reinterpret_cast<const sockaddr_in*>(&e.addr);
    const auto* ip = reinterpret_cast<const u8*>(&in->sin_addr);
    const auto* port = reinterpret_cast<const u8*>(&in->sin_port);
    out.insert(out.end(), ip, ip + 4);
    out.insert(out.end(), port, port + 2);
}

Endpoint GetRelayAddress(const u8* bytes) {
    Endpoint e;
    auto* in = reinterpret_cast<sockaddr_in*>(&e.addr);
    in->sin_family = AF_INET;
    std::memcpy(&in->sin_addr, bytes, 4);
    std::memcpy(&in->sin_port, bytes + 4, 2);
    return e;
}

bool SameIPv4(const Endpoint& a, const Endpoint& b) {
    return a.Family() == AF_INET && b.Family() == AF_INET &&
           reinterpret_cast<const sockaddr_in*>(&a.addr)->sin_addr.s_addr ==
               reinterpret_cast<const sockaddr_in*>(&b.addr)->sin_addr.s_addr;
}

bool IsRelayPacket(std::span<const u8> packet) {
    return packet.size() >= RelayHeaderSize &&
           std::memcmp(packet.data(), RelayMagic.data(), RelayMagic.size()) == 0;
}

std::string Describe(const Endpoint& e) {
    char address[INET6_ADDRSTRLEN] = "?";
    if (e.Family() == AF_INET) {
        inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in*>(&e.addr)->sin_addr, address,
                  sizeof(address));
    } else if (e.Family() == AF_INET6) {
        inet_ntop(AF_INET6, &reinterpret_cast<const sockaddr_in6*>(&e.addr)->sin6_addr, address,
                  sizeof(address));
    }
    return fmt::format("{}:{}", address, e.Port());
}

bool Within(const std::optional<Clock::time_point>& since, Clock::time_point now,
            Clock::duration window) {
    return since && now - *since < window;
}

constexpr auto TrafficReportInterval = std::chrono::seconds(10);

long long Milliseconds(Clock::duration d) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(d).count();
}

using Common::TimeOfDay;

} // namespace

Endpoint Endpoint::FromSockaddr(const sockaddr* sa, socklen_t len) {
    Endpoint e;
    std::memcpy(&e.addr, sa, std::min<size_t>(static_cast<size_t>(len), sizeof(e.addr)));
    return e;
}

Endpoint Endpoint::IPv4(const char* dotted, u16 port) {
    Endpoint e;
    auto* in = reinterpret_cast<sockaddr_in*>(&e.addr);
    in->sin_family = AF_INET;
    in->sin_port = htons(port);
    inet_pton(AF_INET, dotted, &in->sin_addr);
    return e;
}

socklen_t Endpoint::Length() const {
    return Family() == AF_INET6 ? sizeof(sockaddr_in6) : sizeof(sockaddr_in);
}

u16 Endpoint::Port() const {
    return ntohs(std::get<2>(Canonical(*this)));
}

bool Endpoint::operator<(const Endpoint& other) const {
    return Canonical(*this) < Canonical(other);
}

bool Endpoint::operator==(const Endpoint& other) const {
    return Canonical(*this) == Canonical(other);
}

bool ConnectionKey::operator<(const ConnectionKey& other) const {
    if (!(peer == other.peer)) {
        return peer < other.peer;
    }
    return std::tie(peer_vport, local_vport) < std::tie(other.peer_vport, other.local_vport);
}

void ReadinessFlag::Set(bool ready) {
    if (ready == ready_) {
        return;
    }
    ready_ = ready;
    if (ready) {
        wake_.Signal();
    } else {
        wake_.Drain();
    }
}

Transport::Transport(int family, std::unique_ptr<Codec> codec, const TransportConfig& config)
    : family_(family), codec_(std::move(codec)), config_(config),
      signaling_(std::max<size_t>(config.signaling_channels, 1)),
      iss_state_(static_cast<u64>(Clock::now().time_since_epoch().count()) ^
                 reinterpret_cast<uintptr_t>(this)),
      receive_buffer_(65536) {}

std::shared_ptr<Transport> Transport::Create(int family, const Endpoint& bind_address,
                                             std::unique_ptr<Codec> codec,
                                             const TransportConfig& config, Error* error) {
    std::shared_ptr<Transport> t(new Transport(family, std::move(codec), config));
    if (!t->kick_.Valid()) {
        *error = Error::NoBufs;
        return nullptr;
    }
    t->socket_ = Host::CreateSocket(family, SOCK_DGRAM, 0, error);
    if (t->socket_ == Host::InvalidSocket) {
        return nullptr;
    }
    // Exclusive port. Nobody else should get the port we advertise.
    if ((*error = Host::PrepareBind(t->socket_, false, false)) != Error::Ok ||
        (*error = Host::Bind(t->socket_, bind_address.Sockaddr(), bind_address.Length())) !=
            Error::Ok) {
        return nullptr;
    }
    const int buffer = 1 << 20; // absorb bursts
    setsockopt(t->socket_, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&buffer),
               sizeof(buffer));
    sockaddr_storage actual{};
    socklen_t actual_len = sizeof(actual);
    getsockname(t->socket_, reinterpret_cast<sockaddr*>(&actual), &actual_len);
    t->bound_port_ =
        Endpoint::FromSockaddr(reinterpret_cast<sockaddr*>(&actual), actual_len).Port();
    t->thread_ = std::thread([raw = t.get()] { raw->ThreadMain(); });
    *error = Error::Ok;
    return t;
}

Transport::~Transport() {
    stop_.store(true);
    kick_.Signal();
    if (thread_.joinable()) {
        thread_.join();
    }
    Host::CloseSocket(socket_); // thread is stopped by now
}

void Transport::SetOutgoingLossForTesting(double probability) {
    std::scoped_lock lock{mutex_};
    loss_for_testing_ = probability;
}

std::shared_ptr<DatagramSocket> Transport::CreateDatagram() {
    return std::shared_ptr<DatagramSocket>(new DatagramSocket(shared_from_this()));
}

std::shared_ptr<StreamSocket> Transport::CreateStream() {
    return std::shared_ptr<StreamSocket>(new StreamSocket(shared_from_this(), nullptr));
}

Error Transport::SendSignaling(std::span<const u8> data, const Endpoint& to) {
    std::scoped_lock lock{mutex_};
    return SendPacket(codec_->EncodeSignaling(data, to), to);
}

bool Transport::RecvSignaling(size_t channel, std::vector<u8>* data, Endpoint* from) {
    std::scoped_lock lock{mutex_};
    if (channel >= signaling_.size() || signaling_[channel].empty()) {
        return false;
    }
    auto& queue = signaling_[channel];
    *data = std::move(queue.front().first);
    *from = queue.front().second;
    queue.pop_front();
    return true;
}

Error Transport::SendPlain(std::span<const u8> data, const Endpoint& to) {
    std::scoped_lock lock{mutex_};
    plain_peer_ = to;
    return SendDirect(data, to);
}

bool Transport::RecvPlain(std::vector<u8>* data) {
    std::scoped_lock lock{mutex_};
    if (plain_.empty()) {
        return false;
    }
    *data = std::move(plain_.front());
    plain_.pop_front();
    return true;
}

void Transport::ThreadMain() {
    while (!stop_.load()) {
        std::optional<Clock::time_point> deadline;
        {
            std::scoped_lock lock{mutex_};
            deadline = EarliestDeadline();
            sleeping_until_ = deadline.value_or(Clock::time_point::max());
        }
        const auto result = Host::WaitOne(socket_, Host::Readable, kick_, deadline);
        if (stop_.load()) {
            return;
        }
        if (result == Host::WaitResult::Woken) {
            kick_.Drain();
        }

        std::scoped_lock lock{mutex_};
        sleeping_until_ = Clock::time_point::min();
        const auto now = Clock::now();
        for (int i = 0; i < 1024; ++i) { // don't starve timers
            sockaddr_storage from{};
            socklen_t from_len = sizeof(from);
            const auto r = Host::RecvFrom(socket_, receive_buffer_.data(), receive_buffer_.size(),
                                          0, reinterpret_cast<sockaddr*>(&from), &from_len);
            if (r.error != Error::Ok) {
                break;
            }
            OnReceive({receive_buffer_.data(), static_cast<size_t>(r.value)},
                      Endpoint::FromSockaddr(reinterpret_cast<sockaddr*>(&from), from_len), now);
        }
        RunTimers(now);
    }
}

std::optional<Clock::time_point> Transport::EarliestDeadline() const {
    std::optional<Clock::time_point> earliest;
    for (const auto& [_, connection] : connections_) {
        const auto d = connection->tcp->NextDeadline();
        if (d && (!earliest || *d < *earliest)) {
            earliest = d;
        }
    }
    if (relay_ && !relay_identity_.empty()) {
        for (const RelayServer& relay : relays_) {
            if (relay.address.Family() != 0 && (!earliest || relay.next_register < *earliest)) {
                earliest = relay.next_register;
            }
        }
    }
    if (!traffic_.empty() && (!earliest || traffic_report_ < *earliest)) {
        earliest = traffic_report_;
    }
    if (!delayed_.empty() && (!earliest || delayed_.front().due < *earliest)) {
        earliest = delayed_.front().due;
    }
    return earliest;
}

void Transport::RunTimers(Clock::time_point now) {
    SendDelayed(Clock::now());
    RelayTimer(now);
    if (!traffic_.empty() && now >= traffic_report_) {
        ReportTraffic(now);
    }
    std::vector<std::shared_ptr<Connection>> due;
    for (const auto& [_, connection] : connections_) {
        if (const auto d = connection->tcp->NextDeadline(); d && *d <= now) {
            due.push_back(connection);
        }
    }
    for (const auto& connection : due) {
        connection->tcp->OnTimer(now);
        Update(connection);
    }
}

Transport::PeerTraffic& Transport::Traffic(const Endpoint& peer, Clock::time_point now) {
    if (traffic_.empty()) {
        traffic_since_ = now;
        traffic_report_ = now + TrafficReportInterval;
        if (traffic_report_ < sleeping_until_) {
            sleeping_until_ = traffic_report_;
            kick_.Signal();
        }
    }
    return traffic_[peer];
}

void Transport::CountReceived(const Endpoint& from, size_t bytes, Clock::time_point now) {
    PeerTraffic& t = Traffic(from, now);
    ++t.received_packets;
    t.received_bytes += bytes;
    if (t.last_received) {
        t.longest_gap = std::max(t.longest_gap, now - *t.last_received);
    }
    t.last_received = now;
}

void Transport::CountSent(const Endpoint& to, size_t bytes) {
    PeerTraffic& t = Traffic(to, Clock::now());
    ++t.sent_packets;
    t.sent_bytes += bytes;
}

void Transport::NoteSignalingRtt(const Endpoint& peer, Clock::duration rtt) {
    std::scoped_lock lock{mutex_};
    const auto it = traffic_.find(peer);
    if (it == traffic_.end()) {
        return; // no game traffic with this peer
    }
    it->second.rtt_total += rtt;
    it->second.rtt_max = std::max(it->second.rtt_max, rtt);
    ++it->second.rtt_samples;
}

std::string Transport::RouteName(const Endpoint& peer) const {
    if (!relay_) {
        return "direct";
    }
    const auto it = relay_paths_.find(peer);
    if (it == relay_paths_.end() || it->second.route == 0) {
        return "direct";
    }
    std::string through;
    for (size_t i = 0; i < relays_.size(); ++i) {
        if (it->second.route & Bit(i)) {
            through += (through.empty() ? "" : ", ") + Describe(relays_[i].address);
        }
    }
    return "relay via " + through;
}

void Transport::ReportTraffic(Clock::time_point now) {
    for (auto& [key, connection] : connections_) {
        const u32 total = connection->tcp->Retransmissions();
        if (total == connection->reported_retransmissions) {
            continue;
        }
        if (const auto it = traffic_.find(key.peer); it != traffic_.end()) {
            it->second.retransmissions += total - connection->reported_retransmissions;
        }
        connection->reported_retransmissions = total;
    }
    const std::string time = TimeOfDay();
    for (auto it = traffic_.begin(); it != traffic_.end();) {
        PeerTraffic& t = it->second;
        if (t.sent_packets == 0 && t.received_packets == 0) {
            it = traffic_.erase(it);
            continue;
        }
        // A peer that went silent has its silence so far counted as the current gap.
        std::string gap = "nothing received yet";
        if (t.last_received) {
            gap = fmt::format("longest gap between received packets {} ms",
                              Milliseconds(std::max(t.longest_gap, now - *t.last_received)));
        }
        std::string rtt = "no signaling rtt";
        if (t.rtt_samples != 0) {
            rtt = fmt::format("signaling rtt {} ms (max {} ms, {} samples)",
                              Milliseconds(t.rtt_total / t.rtt_samples), Milliseconds(t.rtt_max),
                              t.rtt_samples);
        }
        LOG_INFO(Lib_Net,
                 "{} P2P peer {} ({}): sent {} packets / {} bytes, received {} / {}, {}, {}, "
                 "{} datagrams dropped unread, {} stream retransmissions, over {} ms",
                 time, Describe(it->first), RouteName(it->first), t.sent_packets, t.sent_bytes,
                 t.received_packets, t.received_bytes, gap, rtt, t.dropped, t.retransmissions,
                 Milliseconds(now - traffic_since_));
        t = PeerTraffic{.last_received = t.last_received};
        ++it;
    }
    traffic_since_ = now;
    traffic_report_ = now + TrafficReportInterval;
}

void Transport::Reschedule(const Connection& connection) {
    if (const auto d = connection.tcp->NextDeadline(); d && *d < sleeping_until_) {
        sleeping_until_ = *d;
        kick_.Signal();
    }
}

Error Transport::SendPacket(std::span<const u8> packet, const Endpoint& to) {
    if (loss_for_testing_ > 0) {
        loss_rng_ ^= loss_rng_ << 13;
        loss_rng_ ^= loss_rng_ >> 7;
        loss_rng_ ^= loss_rng_ << 17;
        if (static_cast<double>(loss_rng_ >> 11) / static_cast<double>(1ull << 53) <
            loss_for_testing_) {
            return Error::Ok;
        }
    }
    bool direct = true;
    u32 relays = 0;
    const auto now = Clock::now();
    if (relay_) {
        ChooseRoute(to, now, &direct, &relays);
    }
    Error error = Error::Ok;
    for (size_t i = 0; i < relays_.size(); ++i) {
        if (relays & Bit(i)) {
            relays_[i].last_forward = now;
            error = SendViaRelay(packet, to, relays_[i].address);
        }
    }
    if (direct) {
        error = SendDirect(packet, to);
    }
    return error;
}

void Transport::SetOutgoingDelayForTesting(Clock::duration delay, Clock::duration jitter) {
    std::scoped_lock lock{mutex_};
    delay_for_testing_ = delay;
    jitter_for_testing_ = jitter;
}

Error Transport::SendDirect(std::span<const u8> packet, const Endpoint& to) {
    if (delay_for_testing_ <= Clock::duration{} && jitter_for_testing_ <= Clock::duration{}) {
        return SendNow(packet, to);
    }
    auto due = Clock::now() + delay_for_testing_;
    if (jitter_for_testing_ > Clock::duration{}) {
        loss_rng_ ^= loss_rng_ << 13;
        loss_rng_ ^= loss_rng_ >> 7;
        loss_rng_ ^= loss_rng_ << 17;
        due += Clock::duration{static_cast<Clock::rep>(
            loss_rng_ % static_cast<u64>(jitter_for_testing_.count() + 1))};
    }
    const auto after = std::ranges::upper_bound(delayed_, due, {}, &DelayedPacket::due);
    delayed_.insert(after, {due, {packet.begin(), packet.end()}, to});
    if (due < sleeping_until_) {
        sleeping_until_ = due;
        kick_.Signal();
    }
    return Error::Ok;
}

void Transport::SendDelayed(Clock::time_point now) {
    while (!delayed_.empty() && delayed_.front().due <= now) {
        SendNow(delayed_.front().packet, delayed_.front().to);
        delayed_.pop_front();
    }
}

Error Transport::SendNow(std::span<const u8> packet, const Endpoint& to) {
    const auto r =
        Host::SendTo(socket_, packet.data(), packet.size(), 0, to.Sockaddr(), to.Length());
    return r.error;
}

Error Transport::SendViaRelay(std::span<const u8> packet, const Endpoint& to,
                              const Endpoint& relay) {
    std::vector<u8> wrapped;
    wrapped.reserve(RelayHeaderSize + 2 * RelayAddressSize + packet.size());
    wrapped.insert(wrapped.end(), RelayMagic.begin(), RelayMagic.end());
    wrapped.push_back(RelaySend);
    PutRelayAddress(wrapped, to);
    PutRelayAddress(wrapped, relay_identity_.front());
    wrapped.insert(wrapped.end(), packet.begin(), packet.end());
    return SendDirect(wrapped, relay);
}

void Transport::SetRelay(const std::optional<RelayConfig>& config) {
    std::scoped_lock lock{mutex_};
    relay_ = config;
    relays_.clear();
    if (relay_) {
        for (const Endpoint& address : relay_->relays) {
            if (relays_.size() < MaxRelays && !RelayIndex(address)) {
                relays_.push_back({.address = address, .next_register = Clock::now()});
            }
        }
    }
    relay_paths_.clear();
    kick_.Signal();
}

void Transport::UpdateRelays(const std::vector<Endpoint>& relays) {
    std::scoped_lock lock{mutex_};
    if (!relay_) {
        return;
    }
    for (size_t i = 0; i < relays_.size(); ++i) {
        const Endpoint& address = relays_[i].address;
        if (address.Family() == 0 || std::ranges::find(relays, address) != relays.end()) {
            continue;
        }
        LOG_INFO(Lib_Net, "P2P relay {}: no longer listed", Describe(address));
        relays_[i] = RelayServer{};
        for (auto& [_, path] : relay_paths_) {
            path.relay_rx[i].reset();
            if (path.relay == i) {
                path.relay.reset();
            }
        }
    }
    for (const Endpoint& address : relays) {
        if (address.Family() != AF_INET || RelayIndex(address)) {
            continue;
        }
        const RelayServer added{.address = address, .next_register = Clock::now()};
        const auto vacant = std::ranges::find_if(
            relays_, [](const RelayServer& relay) { return relay.address.Family() == 0; });
        if (vacant != relays_.end()) {
            *vacant = added;
        } else if (relays_.size() < MaxRelays) {
            relays_.push_back(added);
        }
    }
    relay_->relays.clear();
    for (const RelayServer& relay : relays_) {
        if (relay.address.Family() != 0) {
            relay_->relays.push_back(relay.address);
        }
    }
    kick_.Signal();
}

std::vector<Endpoint> Transport::ReachableRelays() const {
    std::scoped_lock lock{mutex_};
    const u32 usable = UsableRelays(Clock::now());
    std::vector<Endpoint> reachable;
    for (size_t i = 0; i < relays_.size(); ++i) {
        if (usable & Bit(i)) {
            reachable.push_back(relays_[i].address);
        }
    }
    return reachable;
}

void Transport::ServeRelay(bool on) {
    std::scoped_lock lock{mutex_};
    serve_relay_ = on;
    if (!on) {
        relay_clients_.clear();
        relay_client_addresses_.clear();
        relay_client_names_.clear();
    }
}

void Transport::SetRelayIdentity(std::vector<Endpoint> addresses) {
    std::erase_if(addresses, [](const Endpoint& e) { return e.Family() != AF_INET; });
    if (addresses.size() > RelayMaxIdentities) {
        addresses.resize(RelayMaxIdentities);
    }
    std::scoped_lock lock{mutex_};
    if (addresses == relay_identity_) {
        return;
    }
    relay_identity_ = std::move(addresses);
    for (RelayServer& relay : relays_) {
        relay.announced = false;
        relay.next_register = Clock::now();
    }
    kick_.Signal();
}

bool Transport::RelayUsable(const RelayServer& relay, Clock::time_point now) const {
    return Within(relay.last_ack, now, RelayAckLifetime) &&
           !(relay.unanswered_since && now - *relay.unanswered_since >= RelayAckTimeout);
}

u32 Transport::UsableRelays(Clock::time_point now) const {
    u32 usable = 0;
    for (size_t i = 0; i < relays_.size(); ++i) {
        if (RelayUsable(relays_[i], now)) {
            usable |= Bit(i);
        }
    }
    return usable;
}

u32 Transport::ListedRelays() const {
    u32 listed = 0;
    for (size_t i = 0; i < relays_.size(); ++i) {
        if (relays_[i].address.Family() != 0) {
            listed |= Bit(i);
        }
    }
    return listed;
}

// Lowest round trip first; relays never measured come last.
u32 Transport::FastestRelays(u32 candidates, size_t count) const {
    u32 chosen = 0;
    for (size_t n = 0; n < count; ++n) {
        std::optional<size_t> best;
        for (size_t i = 0; i < relays_.size(); ++i) {
            if (!(candidates & Bit(i)) || (chosen & Bit(i))) {
                continue;
            }
            const auto& rtt = relays_[i].rtt;
            const auto& best_rtt = best ? relays_[*best].rtt : std::nullopt;
            if (!best || (rtt && (!best_rtt || *rtt + RelayRttSlack < *best_rtt))) {
                best = i;
            }
        }
        if (!best) {
            break;
        }
        chosen |= Bit(*best);
    }
    return chosen;
}

void Transport::RelayTimer(Clock::time_point now) {
    if (!relay_ || relay_identity_.empty()) {
        return;
    }
    for (RelayServer& relay : relays_) {
        if (relay.address.Family() == 0) {
            continue;
        }
        const bool usable = RelayUsable(relay, now);
        if (relay.usable && !usable) {
            LOG_WARNING(Lib_Net, "P2P relay {}: no answer, not used until it answers again",
                        Describe(relay.address));
            relay.announced = false;
        }
        relay.usable = usable;
        if (now < relay.next_register) {
            continue;
        }
        std::vector<u8> packet(RelayMagic.begin(), RelayMagic.end());
        packet.push_back(RelayRegister);
        packet.push_back(static_cast<u8>(relay_identity_.size()));
        for (const Endpoint& address : relay_identity_) {
            PutRelayAddress(packet, address);
        }
        SendDirect(packet, relay.address);
        relay.last_register = now;
        if (!relay.unanswered_since) {
            relay.unanswered_since = now;
        }
        relay.next_register = now + RelayRegisterRetry; // pushed back by the answer
    }
    if (relay_paths_.size() > RelayMaxPaths) {
        std::erase_if(relay_paths_, [now](const auto& entry) {
            return now - entry.second.last_used > std::chrono::minutes(2);
        });
    }
}

std::optional<size_t> Transport::RelayIndex(const Endpoint& endpoint) const {
    for (size_t i = 0; i < relays_.size(); ++i) {
        if (relays_[i].address == endpoint) {
            return i;
        }
    }
    return std::nullopt;
}

bool Transport::IsRelayablePeer(const Endpoint& endpoint) const {
    // A relay address can be a peer too: players serve the relay from their P2P port.
    if (endpoint.Family() != AF_INET) {
        return false;
    }
    const u32 ip = ntohl(reinterpret_cast<const sockaddr_in*>(&endpoint.addr)->sin_addr.s_addr);
    if (ip == 0 || ip == 0xffffffffu || (ip >> 28) == 0xe) {
        return false; // unspecified, broadcast, multicast
    }
    return std::ranges::find(relay_->direct_only, endpoint) == relay_->direct_only.end();
}

void Transport::SetRoute(PeerPath& path, const Endpoint& peer, u32 relays, const char* reason) {
    if (path.route == relays && (relays == 0 || path.route_reason == reason)) {
        return;
    }
    path.route = relays;
    path.route_reason = reason;
    if (relays == 0) {
        LOG_INFO(Lib_Net, "P2P peer {}: direct again ({})", Describe(peer), reason);
        return;
    }
    std::string through;
    for (size_t i = 0; i < relays_.size(); ++i) {
        if (relays & Bit(i)) {
            const auto& rtt = relays_[i].rtt;
            fmt::format_to(
                std::back_inserter(through), "{}{} ({})", through.empty() ? "" : ", ",
                Describe(relays_[i].address),
                rtt ? fmt::format("{} ms",
                                  std::chrono::duration_cast<std::chrono::milliseconds>(*rtt).count())
                    : std::string{"no round trip yet"});
        }
    }
    LOG_INFO(Lib_Net, "P2P peer {}: through relay{} {} ({})", Describe(peer),
             std::popcount(relays) > 1 ? "s" : "", through, reason);
}

// Both ends of a pair must settle on the same relay, but neither knows the other's round trips.
// So only one end picks: the one whose address sorts first (both compare the same two
// addresses). The other sends through every relay the peer reaches it by until the peer has
// settled, then uses the relay the peer uses.
u32 Transport::ChooseRelays(PeerPath& path, const Endpoint& peer, Clock::time_point now,
                            u32 usable) {
    u32 confirmed = 0;
    std::optional<size_t> newest;
    for (size_t i = 0; i < relays_.size(); ++i) {
        if ((usable & Bit(i)) && Within(path.relay_rx[i], now, RelayConfirmed)) {
            confirmed |= Bit(i);
            if (!newest || *path.relay_rx[i] > *path.relay_rx[*newest]) {
                newest = i;
            }
        }
    }
    if (confirmed == 0) {
        path.relay.reset();
        const u32 relays = FastestRelays(usable, RelayMaxUnconfirmed);
        SetRoute(path, peer, relays, "trying, no answer through a relay yet");
        return relays;
    }
    const bool kept = path.relay && (confirmed & Bit(*path.relay));
    if (relay_identity_.front() < peer) {
        if (!kept) {
            path.relay = std::countr_zero(FastestRelays(confirmed, 1));
        }
        SetRoute(path, peer, Bit(*path.relay), "lowest round trip, chosen by us");
        return Bit(*path.relay);
    }
    bool settled = true;
    for (size_t i = 0; i < relays_.size(); ++i) {
        if (i != *newest && path.relay_rx[i] &&
            *path.relay_rx[*newest] - *path.relay_rx[i] < RelaySettledWindow) {
            settled = false;
        }
    }
    if (settled) {
        path.relay = *newest;
    } else if (!kept) {
        path.relay.reset();
        SetRoute(path, peer, confirmed, "waiting for the peer to pick one");
        return confirmed;
    }
    SetRoute(path, peer, Bit(*path.relay), "the relay the peer uses");
    return Bit(*path.relay);
}

void Transport::ChooseRoute(const Endpoint& to, Clock::time_point now, bool* direct,
                            u32* relays) {
    if (!IsRelayablePeer(to)) {
        return;
    }
    PeerPath& path = relay_paths_[to];
    path.last_used = now;
    u32 usable = UsableRelays(now);
    u32 listed = ListedRelays();
    if (const auto self = RelayIndex(to)) { // the peer's own relay does not lead to it
        usable &= ~Bit(*self);
        listed &= ~Bit(*self);
    }
    if (relay_->relay_only) {
        // Before the server has told us our address there is nothing to send as.
        *direct = false;
        if (!relay_identity_.empty()) {
            *relays = ChooseRelays(path, to, now, usable != 0 ? usable : listed);
        }
        return;
    }
    if (Within(path.last_direct_rx, now, RelayDirectFresh)) {
        path.relay.reset();
        SetRoute(path, to, 0, "direct traffic seen");
        return;
    }
    if (!path.unanswered_since) {
        path.unanswered_since = now;
    }
    if (relay_identity_.empty() || usable == 0) {
        SetRoute(path, to, 0, "no relay reachable");
        return;
    }
    // The peer reaching us through a relay means it is registered there, so that relay alone
    // is enough. Until then the relays are a guess and the direct copy stays.
    bool confirmed = false;
    for (size_t i = 0; i < relays_.size(); ++i) {
        confirmed |= (usable & Bit(i)) && Within(path.relay_rx[i], now, RelayConfirmed);
    }
    if (!confirmed && now - *path.unanswered_since < RelayDirectTimeout) {
        return;
    }
    *relays = ChooseRelays(path, to, now, usable);
    *direct = !confirmed;
    if (confirmed && now - path.last_probe >= RelayProbeInterval) {
        path.last_probe = now; // lets a direct path that starts working be noticed
        *direct = true;
    }
}

void Transport::OnReceive(std::span<const u8> packet, const Endpoint& from, Clock::time_point now) {
    if (plain_peer_ && from == *plain_peer_) {
        if (plain_.size() < MaxPlainQueue) {
            plain_.emplace_back(packet.begin(), packet.end());
        }
        return;
    }
    if (IsRelayPacket(packet)) {
        const u8 kind = packet[RelayMagic.size()];
        if (kind == RelayRegister || kind == RelaySend) {
            if (serve_relay_) {
                ServeRelayPacket(packet, from, now);
            }
        } else if (relay_) {
            if (const auto relay = RelayIndex(from)) {
                HandleRelayPacket(*relay, packet, now);
            }
        }
        return;
    }
    if (relay_ && IsRelayablePeer(from)) {
        if (relay_->relay_only || relay_->block_direct) {
            return;
        }
        if (const auto it = relay_paths_.find(from); it != relay_paths_.end()) {
            it->second.last_direct_rx = now;
            it->second.unanswered_since.reset();
        }
    }
    HandlePacket(packet, from, now);
}

void Transport::SweepRelayClients(Clock::time_point now) {
    relay_clients_swept_ = now;
    for (auto it = relay_clients_.begin(); it != relay_clients_.end();) {
        if (it->second.until >= now) {
            ++it;
            continue;
        }
        const Endpoint real = it->second.real;
        if (const auto own = relay_client_addresses_.find(real);
            own != relay_client_addresses_.end()) {
            std::erase(own->second, it->first);
            if (own->second.empty()) {
                relay_client_addresses_.erase(own);
                std::erase_if(relay_client_names_, [&](const auto& entry) {
                    return entry.first.first == real || entry.first.second == real;
                });
            }
        }
        it = relay_clients_.erase(it);
    }
}

// Same rules as the standalone relay: only registered senders reach registered addresses, and an
// address can only be registered from its own IP.
void Transport::ServeRelayPacket(std::span<const u8> packet, const Endpoint& from,
                                 Clock::time_point now) {
    if (from.Family() != AF_INET || packet.size() > ServedMaxPacket) {
        return;
    }
    if (now - relay_clients_swept_ >= std::chrono::seconds(1)) {
        SweepRelayClients(now);
    }
    const auto body = packet.subspan(RelayHeaderSize);
    if (packet[RelayMagic.size()] == RelayRegister) {
        if (body.empty()) {
            return;
        }
        const size_t count = std::min<size_t>(body[0], RelayMaxIdentities);
        if (body.size() < 1 + count * RelayAddressSize) {
            return;
        }
        std::vector<Endpoint> accepted;
        for (size_t i = 0; i < count; ++i) {
            const Endpoint address = GetRelayAddress(body.data() + 1 + i * RelayAddressSize);
            if (address.Port() == 0 || !SameIPv4(address, from) ||
                std::ranges::find(accepted, address) != accepted.end()) {
                continue;
            }
            const auto current = relay_clients_.find(address);
            if (current == relay_clients_.end() && relay_clients_.size() >= ServedMaxClients) {
                continue;
            }
            if (current == relay_clients_.end() || !(current->second.real == from)) {
                LOG_INFO(Lib_Net, "P2P relay served: {} registered from {}", Describe(address),
                         Describe(from));
                if (current != relay_clients_.end()) {
                    if (const auto old = relay_client_addresses_.find(current->second.real);
                        old != relay_client_addresses_.end()) {
                        std::erase(old->second, address);
                    }
                }
            }
            relay_clients_[address] = {from, now + ServedLifetime};
            accepted.push_back(address);
        }
        if (!accepted.empty()) {
            relay_client_addresses_[from] = accepted; // the first is the main one
        }
        std::vector<u8> reply(RelayMagic.begin(), RelayMagic.end());
        reply.push_back(RelayRegisterAck);
        reply.push_back(static_cast<u8>(accepted.size()));
        PutRelayAddress(reply, from);
        SendDirect(reply, from);
        return;
    }
    if (body.size() < 2 * RelayAddressSize) {
        return;
    }
    const auto own = relay_client_addresses_.find(from);
    if (own == relay_client_addresses_.end() || own->second.empty()) {
        return;
    }
    const Endpoint destination = GetRelayAddress(body.data());
    const auto entry = relay_clients_.find(destination);
    if (entry == relay_clients_.end() || entry->second.until < now) {
        return;
    }
    const Endpoint destination_real = entry->second.real;
    // The destination must see the sender under the address it knows it by: the one it writes
    // to itself, if it already did; else the declared one, if it really is the sender's.
    relay_client_names_[{from, destination_real}] = destination;
    const auto is_own = [&](const Endpoint& address) {
        return std::ranges::find(own->second, address) != own->second.end();
    };
    Endpoint sender = own->second.front();
    if (const auto named = relay_client_names_.find({destination_real, from});
        named != relay_client_names_.end() && is_own(named->second)) {
        sender = named->second;
    } else if (const Endpoint declared = GetRelayAddress(body.data() + RelayAddressSize);
               is_own(declared)) {
        sender = declared;
    }
    std::vector<u8> forwarded;
    forwarded.reserve(packet.size());
    forwarded.insert(forwarded.end(), RelayMagic.begin(), RelayMagic.end());
    forwarded.push_back(RelayReceive);
    PutRelayAddress(forwarded, sender);
    const auto data = body.subspan(2 * RelayAddressSize);
    forwarded.insert(forwarded.end(), data.begin(), data.end());
    SendDirect(forwarded, destination_real);
}

void Transport::HandleRelayPacket(size_t index, std::span<const u8> packet,
                                  Clock::time_point now) {
    RelayServer& relay = relays_[index];
    const auto body = packet.subspan(RelayHeaderSize);
    switch (packet[RelayMagic.size()]) {
    case RelayRegisterAck: {
        if (body.size() < 1 + RelayAddressSize || relay_identity_.empty()) {
            return;
        }
        const bool accepted = body[0] != 0;
        relay.unanswered_since.reset();
        if (accepted) {
            const auto sample = now - relay.last_register;
            relay.rtt = relay.rtt ? (*relay.rtt * 3 + sample) / 4 : sample;
            relay.last_ack = now;
            relay.next_register =
                relay.last_register + (now - relay.last_forward < RelayConfirmed
                                           ? RelayInUseInterval
                                           : RelayRegisterInterval);
        }
        if (!relay.announced) {
            relay.announced = true;
            const std::string seen = Describe(GetRelayAddress(body.data() + 1));
            if (accepted) {
                LOG_INFO(Lib_Net,
                         "P2P relay {}: registered as {} ({} of {} addresses), seen as {}, "
                         "round trip {} ms",
                         Describe(relay.address), Describe(relay_identity_.front()), body[0],
                         relay_identity_.size(), seen,
                         std::chrono::duration_cast<std::chrono::milliseconds>(
                             relay.rtt.value_or(Clock::duration{}))
                             .count());
            } else {
                LOG_WARNING(Lib_Net, "P2P relay {}: registration as {} refused, seen as {}",
                            Describe(relay.address), Describe(relay_identity_.front()), seen);
            }
        }
        break;
    }
    case RelayReceive: {
        if (body.size() < RelayAddressSize) {
            return;
        }
        const Endpoint peer = GetRelayAddress(body.data());
        if (!IsRelayablePeer(peer)) {
            return;
        }
        PeerPath& path = relay_paths_[peer];
        path.relay_rx[index] = now;
        path.last_used = now;
        HandlePacket(body.subspan(RelayAddressSize), peer, now);
        break;
    }
    default:
        break;
    }
}

u32 Transport::NewIss() {
    iss_state_ += 0x9e3779b97f4a7c15ull;
    u64 z = iss_state_;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    z ^= z >> 31;
    const auto clock =
        std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch())
            .count() /
        4;
    return static_cast<u32>(z) + static_cast<u32>(clock);
}

u16 Transport::AllocateVport(bool stream) {
    const u16 first = stream ? 49152 : 32768;
    const u16 last = stream ? 65535 : 49999;
    u16& next = stream ? next_stream_port_ : next_datagram_vport_;
    for (int attempt = 0; attempt <= last - first; ++attempt) {
        const u16 vport = next;
        next = next == last ? first : static_cast<u16>(next + 1);
        const bool used =
            stream ? (stream_vports_in_use_.contains(vport) || listeners_.contains(vport))
                   : datagram_bindings_.contains(vport);
        if (!used) {
            return vport;
        }
    }
    return 0;
}

void Transport::HandlePacket(std::span<const u8> packet, const Endpoint& from,
                             Clock::time_point now) {
    Codec::Decoded decoded = codec_->Decode(packet, from);
    switch (decoded.kind) {
    case Codec::Kind::Stream:
        CountReceived(from, packet.size(), now);
        HandleStreamSegment(decoded.payload, from, now);
        break;
    case Codec::Kind::Datagram:
        CountReceived(from, packet.size(), now);
        HandleDatagram(decoded, from);
        break;
    case Codec::Kind::Signaling: {
        const size_t channel =
            config_.classify_signaling ? config_.classify_signaling(decoded.payload) : 0;
        if (channel < signaling_.size() &&
            signaling_[channel].size() < config_.signaling_queue_packets) {
            signaling_[channel].emplace_back(std::move(decoded.payload), from);
        }
        break;
    }
    case Codec::Kind::Invalid:
        break;
    }
}

void Transport::HandleDatagram(Codec::Decoded& decoded, const Endpoint& from) {
    const auto it = datagram_bindings_.find(decoded.dst_vport);
    if (it == datagram_bindings_.end()) {
        return;
    }
    DatagramBinding& binding = *it->second;
    if (binding.peer &&
        !(binding.peer->first == from && binding.peer->second == decoded.src_vport)) {
        return; // not from the connected peer
    }
    if (binding.bytes + decoded.payload.size() > config_.datagram_queue_bytes) {
        ++traffic_[from].dropped;
        return; // queue full, drop like UDP
    }
    binding.bytes += decoded.payload.size();
    binding.queue.push_back({std::move(decoded.payload), from, decoded.src_vport});
    binding.readiness->readable.Set(true);
}

void Transport::HandleStreamSegment(std::span<const u8> bytes, const Endpoint& from,
                                    Clock::time_point now) {
    std::optional<PseudoHeader> pseudo;
    if (config_.verify_stream_checksum) {
        pseudo = codec_->StreamPseudoHeader(from);
    }
    const auto seg = ParseTcpSegment(bytes, pseudo ? &*pseudo : nullptr);
    if (!seg) {
        return;
    }
    const ConnectionKey key{from, seg->src_port, seg->dst_port};
    if (const auto it = connections_.find(key); it != connections_.end()) {
        const auto connection = it->second;
        if (connection->tcp->State() != TcpState::Closed) {
            connection->tcp->OnSegment(*seg, now);
            Update(connection);
            return;
        }
        if (connection->released) {
            connections_.erase(it);
        }
    }

    const bool bare_syn =
        (seg->flags & (TcpFlag::Syn | TcpFlag::Ack | TcpFlag::Rst)) == TcpFlag::Syn;
    if (bare_syn && !connections_.contains(key)) {
        const auto lit = listeners_.find(seg->dst_port);
        if (lit != listeners_.end()) {
            const auto listener = lit->second;
            if (static_cast<int>(listener->accept_queue.size()) + listener->half_open >=
                listener->backlog) {
                return; // backlog full, peer will retry
            }
            const auto connection =
                NewConnection(key, listener->protection, std::make_shared<Readiness>());
            connection->listener = listener;
            connection->pending_accept = true;
            ++listener->half_open;
            connection->tcp->AcceptSyn(*seg, now);
            Update(connection);
            return;
        }
    }
    // Nobody listening, RST so the peer fails fast.
    if (!pseudo) {
        pseudo = codec_->StreamPseudoHeader(from);
    }
    if (const auto rst = BuildResetFor(*pseudo, *seg)) {
        const auto packet = codec_->EncodeStream(*rst, from, {});
        CountSent(from, packet.size());
        SendPacket(packet, from);
    }
}

std::shared_ptr<Connection> Transport::NewConnection(const ConnectionKey& key,
                                                     Protection protection,
                                                     std::shared_ptr<Readiness> readiness) {
    auto connection = std::make_shared<Connection>();
    connection->key = key;
    connection->protection = protection;
    connection->readiness = std::move(readiness);
    const Endpoint peer = key.peer;
    connection->tcp = std::make_unique<TcpConnection>(
        config_.tcp, codec_->StreamPseudoHeader(peer), key.local_vport, key.peer_vport, NewIss(),
        [this, peer, protection](std::span<const u8> segment) {
            const auto packet = codec_->EncodeStream(segment, peer, protection);
            CountSent(peer, packet.size());
            SendPacket(packet, peer);
        });
    connections_[key] = connection;
    return connection;
}

void Transport::Update(const std::shared_ptr<Connection>& connection) {
    TcpConnection& tcp = *connection->tcp;
    if (connection->pending_accept) {
        const auto listener = connection->listener.lock();
        const TcpState state = tcp.State();
        if (!listener || listener->closed) {
            connection->pending_accept = false;
            tcp.Abort(); // listener is gone
        } else if (state != TcpState::SynReceived) {
            connection->pending_accept = false;
            --listener->half_open;
            connection->listener.reset();
            if (state != TcpState::Closed) {
                listener->accept_queue.push_back(connection);
                listener->readiness->readable.Set(true);
            }
        }
    }
    connection->readiness->readable.Set(tcp.Readable());
    connection->readiness->writable.Set(tcp.Writable());
    if (tcp.State() == TcpState::Closed && connection->released) {
        const auto it = connections_.find(connection->key);
        if (it != connections_.end() && it->second == connection) {
            connections_.erase(it);
        }
    }
}

DatagramSocket::DatagramSocket(std::shared_ptr<Transport> transport)
    : transport_(std::move(transport)), readiness_(std::make_shared<Readiness>()) {
    readiness_->writable.Set(true); // UDP is always writable
}

DatagramSocket::~DatagramSocket() {
    Close();
}

Error DatagramSocket::Bind(u16 vport) {
    std::scoped_lock lock{transport_->mutex_};
    return BindLocked(vport);
}

Error DatagramSocket::BindLocked(u16 vport) {
    if (binding_) {
        return Error::Inval;
    }
    if (vport == 0 && (vport = transport_->AllocateVport(false)) == 0) {
        return Error::AddrNotAvail;
    }
    if (transport_->datagram_bindings_.contains(vport)) {
        return Error::AddrInUse;
    }
    binding_ = std::make_shared<DatagramBinding>();
    binding_->vport = vport;
    binding_->readiness = readiness_;
    binding_->peer = peer_;
    transport_->datagram_bindings_[vport] = binding_;
    return Error::Ok;
}

Error DatagramSocket::SetPeer(const Endpoint& peer, u16 vport) {
    std::scoped_lock lock{transport_->mutex_};
    if (vport == 0) {
        return Error::AddrNotAvail;
    }
    peer_ = std::pair{peer, vport};
    if (binding_) {
        binding_->peer = peer_;
    }
    return Error::Ok;
}

void DatagramSocket::SetProtection(Protection protection) {
    std::scoped_lock lock{transport_->mutex_};
    protection_ = protection;
}

IoResult DatagramSocket::SendTo(std::span<const u8> data, const Endpoint* to, u16 to_vport,
                                Protection extra) {
    std::scoped_lock lock{transport_->mutex_};
    if (!binding_ && BindLocked(0) != Error::Ok) { // implicit bind
        return {0, Error::AddrNotAvail};
    }
    if (to == nullptr) {
        if (!peer_) {
            return {0, Error::DestAddrReq};
        }
        to = &peer_->first;
        to_vport = peer_->second;
    }
    if (to_vport == 0) {
        return {0, Error::AddrNotAvail};
    }
    const Protection protection{protection_.crypto || extra.crypto,
                                protection_.signature || extra.signature};
    const auto packet =
        transport_->codec_->EncodeDatagram(binding_->vport, to_vport, data, *to, protection);
    transport_->CountSent(*to, packet.size());
    const Error e = transport_->SendPacket(packet, *to);
    if (e == Error::WouldBlock || e == Error::NoBufs) {
        // PS4 drops instead of returning ENOBUFS
        return {data.size(), Error::Ok};
    }
    return e == Error::Ok ? IoResult{data.size(), Error::Ok} : IoResult{0, e};
}

IoResult DatagramSocket::RecvFrom(std::span<u8> out, bool peek, Endpoint* from, u16* from_vport) {
    std::scoped_lock lock{transport_->mutex_};
    if (!binding_ || binding_->queue.empty()) {
        return {0, Error::WouldBlock};
    }
    auto& packet = binding_->queue.front();
    const size_t n = std::min(out.size(), packet.payload.size()); // rest is discarded
    std::copy_n(packet.payload.begin(), n, out.begin());
    if (from) {
        *from = packet.from;
    }
    if (from_vport) {
        *from_vport = packet.src_vport;
    }
    if (!peek) {
        binding_->bytes -= packet.payload.size();
        binding_->queue.pop_front();
        if (binding_->queue.empty()) {
            readiness_->readable.Set(false);
        }
    }
    return {n, Error::Ok};
}

u32 DatagramSocket::Events() const {
    std::scoped_lock lock{transport_->mutex_};
    return Host::EvOut | (binding_ && !binding_->queue.empty() ? static_cast<u32>(Host::EvIn) : 0u);
}

u16 DatagramSocket::BoundVport() const {
    std::scoped_lock lock{transport_->mutex_};
    return binding_ ? binding_->vport : 0;
}

u16 DatagramSocket::TransportPort() const {
    return transport_->BoundPort();
}

bool DatagramSocket::GetPeer(Endpoint* peer, u16* peer_vport) const {
    std::scoped_lock lock{transport_->mutex_};
    if (!peer_) {
        return false;
    }
    *peer = peer_->first;
    *peer_vport = peer_->second;
    return true;
}

Protection DatagramSocket::GetProtection() const {
    std::scoped_lock lock{transport_->mutex_};
    return protection_;
}

void DatagramSocket::Close() {
    std::scoped_lock lock{transport_->mutex_};
    if (!binding_) {
        return;
    }
    const auto it = transport_->datagram_bindings_.find(binding_->vport);
    if (it != transport_->datagram_bindings_.end() && it->second == binding_) {
        transport_->datagram_bindings_.erase(it);
    }
    binding_.reset();
}

StreamSocket::StreamSocket(std::shared_ptr<Transport> transport,
                           std::shared_ptr<Readiness> readiness)
    : transport_(std::move(transport)),
      readiness_(readiness ? std::move(readiness) : std::make_shared<Readiness>()) {}

StreamSocket::~StreamSocket() {
    Close();
}

void StreamSocket::SetProtection(Protection protection) {
    std::scoped_lock lock{transport_->mutex_};
    protection_ = protection;
}

Error StreamSocket::Bind(u16 vport) {
    std::scoped_lock lock{transport_->mutex_};
    return BindLocked(vport);
}

Error StreamSocket::BindLocked(u16 vport) {
    if (bound_vport_ != 0 || closed_) {
        return Error::Inval;
    }
    if (vport == 0 && (vport = transport_->AllocateVport(true)) == 0) {
        return Error::AddrNotAvail;
    }
    if (transport_->stream_vports_in_use_.contains(vport)) {
        return Error::AddrInUse;
    }
    ++transport_->stream_vports_in_use_[vport];
    bound_vport_ = vport;
    owns_vport_ = true;
    return Error::Ok;
}

Error StreamSocket::Listen(int backlog) {
    std::scoped_lock lock{transport_->mutex_};
    if (connection_ || closed_) {
        return Error::Inval;
    }
    if (bound_vport_ == 0 && BindLocked(0) != Error::Ok) {
        return Error::AddrNotAvail;
    }
    const int clamped = std::clamp(backlog, 1, transport_->config_.max_backlog);
    if (listener_) {
        listener_->backlog = clamped;
        return Error::Ok;
    }
    listener_ = std::make_shared<ListenerState>();
    listener_->vport = bound_vport_;
    listener_->backlog = clamped;
    listener_->protection = protection_;
    listener_->readiness = readiness_;
    transport_->listeners_[bound_vport_] = listener_;
    return Error::Ok;
}

Error StreamSocket::Connect(const Endpoint& peer, u16 peer_vport) {
    std::scoped_lock lock{transport_->mutex_};
    if (listener_ || closed_) {
        return Error::Inval;
    }
    if (connection_) {
        const TcpState state = connection_->tcp->State();
        return state == TcpState::SynSent || state == TcpState::SynReceived ? Error::Already
                                                                            : Error::IsConn;
    }
    if (peer_vport == 0) {
        return Error::AddrNotAvail;
    }
    if (bound_vport_ == 0 && BindLocked(0) != Error::Ok) {
        return Error::AddrNotAvail;
    }
    const ConnectionKey key{peer, peer_vport, bound_vport_};
    if (transport_->connections_.contains(key)) {
        return Error::AddrInUse; // e.g. old connection in TIME-WAIT
    }
    connection_ = transport_->NewConnection(key, protection_, readiness_);
    connection_->released = false;
    connection_->tcp->Connect(Clock::now());
    transport_->Update(connection_);
    transport_->Reschedule(*connection_);
    return Error::InProgress;
}

Error StreamSocket::ConnectResult() const {
    std::scoped_lock lock{transport_->mutex_};
    if (!connection_) {
        return Error::NotConn;
    }
    const TcpConnection& tcp = *connection_->tcp;
    if (tcp.PendingError() != Error::Ok) {
        return tcp.PendingError();
    }
    switch (tcp.State()) {
    case TcpState::SynSent:
    case TcpState::SynReceived:
        return Error::InProgress;
    case TcpState::Closed:
        return Error::NotConn;
    default:
        return Error::Ok;
    }
}

std::shared_ptr<StreamSocket> StreamSocket::Accept(Endpoint* peer, u16* peer_vport, Error* error) {
    std::scoped_lock lock{transport_->mutex_};
    if (!listener_) {
        *error = Error::Inval;
        return nullptr;
    }
    if (listener_->accept_queue.empty()) {
        *error = Error::WouldBlock;
        return nullptr;
    }
    auto connection = std::move(listener_->accept_queue.front());
    listener_->accept_queue.pop_front();
    if (listener_->accept_queue.empty()) {
        readiness_->readable.Set(false);
    }
    connection->released = false;
    std::shared_ptr<StreamSocket> accepted(new StreamSocket(transport_, connection->readiness));
    accepted->protection_ = connection->protection;
    accepted->bound_vport_ = connection->key.local_vport; // listener owns the vport
    accepted->connection_ = connection;
    if (peer) {
        *peer = connection->key.peer;
    }
    if (peer_vport) {
        *peer_vport = connection->key.peer_vport;
    }
    transport_->Update(connection);
    *error = Error::Ok;
    return accepted;
}

IoResult StreamSocket::Send(std::span<const u8> data) {
    std::scoped_lock lock{transport_->mutex_};
    if (!connection_) {
        return {0, Error::NotConn};
    }
    const auto r = connection_->tcp->Send(data, Clock::now());
    transport_->Update(connection_);
    transport_->Reschedule(*connection_);
    return {r.bytes, r.error};
}

IoResult StreamSocket::Recv(std::span<u8> out, bool peek) {
    std::scoped_lock lock{transport_->mutex_};
    if (!connection_) {
        return {0, Error::NotConn};
    }
    if (read_shutdown_) {
        return {0, Error::Ok};
    }
    const auto r = connection_->tcp->Recv(out, peek, Clock::now());
    transport_->Update(connection_);
    return {r.bytes, r.error};
}

Error StreamSocket::Shutdown(int how) {
    std::scoped_lock lock{transport_->mutex_};
    if (!connection_) {
        return Error::NotConn;
    }
    if (how < 0 || how > 2) {
        return Error::Inval;
    }
    if (how != 1) {
        read_shutdown_ = true;
        readiness_->readable.Set(true); // reads return EOF now
    }
    if (how != 0) {
        connection_->tcp->Shutdown(Clock::now());
        transport_->Update(connection_);
        transport_->Reschedule(*connection_);
    }
    return Error::Ok;
}

void StreamSocket::Close() {
    std::scoped_lock lock{transport_->mutex_};
    if (closed_) {
        return;
    }
    closed_ = true;
    if (listener_) {
        listener_->closed = true;
        const auto it = transport_->listeners_.find(listener_->vport);
        if (it != transport_->listeners_.end() && it->second == listener_) {
            transport_->listeners_.erase(it);
        }
        for (const auto& pending : listener_->accept_queue) {
            pending->tcp->Abort(); // reset unaccepted, like BSD
            transport_->Update(pending);
        }
        listener_->accept_queue.clear();
        listener_.reset();
    }
    if (connection_) {
        connection_->released = true;
        connection_->tcp->Close(Clock::now()); // FIN, or RST if data is unread
        transport_->Update(connection_);
        transport_->Reschedule(*connection_);
        connection_.reset();
    }
    if (owns_vport_) {
        auto& count = transport_->stream_vports_in_use_[bound_vport_];
        if (--count <= 0) {
            transport_->stream_vports_in_use_.erase(bound_vport_);
        }
        owns_vport_ = false;
    }
}

void StreamSocket::Abort() {
    std::scoped_lock lock{transport_->mutex_};
    if (connection_) {
        connection_->tcp->Abort();
        transport_->Update(connection_);
    }
}

u32 StreamSocket::Events() const {
    std::scoped_lock lock{transport_->mutex_};
    if (listener_) {
        return listener_->accept_queue.empty() ? 0u : static_cast<u32>(Host::EvIn);
    }
    if (!connection_) {
        return 0;
    }
    const TcpConnection& tcp = *connection_->tcp;
    u32 events = 0;
    if (tcp.Readable() || read_shutdown_) {
        events |= Host::EvIn;
    }
    if (tcp.Writable()) {
        events |= Host::EvOut;
    }
    if (tcp.PendingError() != Error::Ok) {
        events |= Host::EvErr;
    }
    if (tcp.State() == TcpState::Closed || tcp.State() == TcpState::TimeWait || tcp.ReceivedFin()) {
        events |= Host::EvHup; // TODO: peer FIN alone is RDHUP on Linux, not HUP
    }
    return events;
}

std::optional<TcpState> StreamSocket::State() const {
    std::scoped_lock lock{transport_->mutex_};
    return connection_ ? std::optional{connection_->tcp->State()} : std::nullopt;
}

bool StreamSocket::GetPeer(Endpoint* peer, u16* peer_vport) const {
    std::scoped_lock lock{transport_->mutex_};
    if (!connection_) {
        return false;
    }
    *peer = connection_->key.peer;
    *peer_vport = connection_->key.peer_vport;
    return true;
}

u16 StreamSocket::BoundVport() const {
    std::scoped_lock lock{transport_->mutex_};
    return bound_vport_;
}

u16 StreamSocket::TransportPort() const {
    return transport_->BoundPort();
}

Protection StreamSocket::GetProtection() const {
    std::scoped_lock lock{transport_->mutex_};
    return protection_;
}

} // namespace Core::Net::P2P
