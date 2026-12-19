// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <utility>
#include <vector>
#include <fmt/format.h>

#include "common/logging/log.h"
#include "core/libraries/net/net.h"
#include "core/libraries/net/net_log.h"
#include "core/libraries/net/net_p2p.h"
#include "core/libraries/net/net_translate.h"
#include "core/net/guest_net.h"
#include "core/net/p2p_codec.h"

#ifndef _WIN32
#include <netdb.h>
#endif

namespace Libraries::Net {

namespace {

using Host::Error;

enum SignalingChannel : size_t { Signaling = 0, Control = 1, Matching2 = 2, ChannelCount };

size_t ClassifySignaling(std::span<const u8> packet) {
    if (packet.size() < 5 || std::memcmp(packet.data(), "SHAD", 4) != 0) {
        return Signaling;
    }
    switch (packet[4]) {
    case 0x10:
        return Control;
    case 0x21:
        return Matching2;
    default:
        return Signaling;
    }
}

struct P2PState {
    std::mutex mutex;
    std::shared_ptr<P2P::Transport> transport;
    std::shared_ptr<P2P::Keyring> keyring = std::make_shared<P2P::Keyring>();
    u16 configured_port = 3658; // host order
    u32 advertised_addr = 0;    // network order
    std::chrono::steady_clock::time_point retry_after{};
    std::pair<u16, Error> last_failure{0, Error::Ok};
    std::optional<P2P::RelayConfig> relay;
    u32 observed_addr = 0; // network order, from the server's STUN echo
    u16 observed_port = 0;
    bool serve_relay = false;
};

constexpr u16 DefaultRelayPort = 31316;

P2P::Endpoint MakeEndpoint(u32 addr, u16 port) { // network order
    sockaddr_in in{};
    in.sin_family = AF_INET;
    in.sin_addr.s_addr = addr;
    in.sin_port = port;
    return P2P::Endpoint::FromSockaddr(reinterpret_cast<const sockaddr*>(&in), sizeof(in));
}

// Addresses a peer may have been given for us, the server's view first. The advertised
// address differs from it when UPnP or the configuration supplies another one.
std::vector<P2P::Endpoint> RelayIdentity(const P2PState& state, const SystemHooks& hooks) {
    std::vector<P2P::Endpoint> addresses;
    if (state.observed_addr != 0 && state.observed_port != 0) {
        addresses.push_back(MakeEndpoint(state.observed_addr, state.observed_port));
    }
    const u32 advertised = state.advertised_addr != 0 ? state.advertised_addr
                           : hooks.public_addr        ? hooks.public_addr()
                                                      : 0;
    const u16 bound = state.transport ? state.transport->BoundPort() : 0;
    if (!addresses.empty() && advertised != 0 && bound != 0) {
        const auto other = MakeEndpoint(advertised, sceNetHtons(bound));
        if (!(other == addresses.front())) {
            addresses.push_back(other);
        }
    }
    return addresses;
}

void ApplyRelay(const P2PState& state, const SystemHooks& hooks) {
    if (state.transport) {
        state.transport->SetRelay(state.relay);
        state.transport->SetRelayIdentity(RelayIdentity(state, hooks));
        state.transport->ServeRelay(state.serve_relay);
    }
}

P2PState& P2PStateInstance() {
    static P2PState state;
    return state;
}

void LogBroadcast(std::span<const u8> packet, const P2P::Endpoint& from) {
    char address[INET6_ADDRSTRLEN] = "?";
    const auto* sa = from.Sockaddr();
    if (sa->sa_family == AF_INET) {
        inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in*>(sa)->sin_addr, address,
                  sizeof(address));
    } else if (sa->sa_family == AF_INET6) {
        inet_ntop(AF_INET6, &reinterpret_cast<const sockaddr_in6*>(sa)->sin6_addr, address,
                  sizeof(address));
    }
    std::string hex;
    const size_t shown = std::min<size_t>(packet.size(), 64);
    hex.reserve(shown * 3);
    for (size_t i = 0; i < shown; ++i) {
        fmt::format_to(std::back_inserter(hex), "{}{:02x}", i == 0 ? "" : " ", packet[i]);
    }
    LOG_WARNING(Lib_Net,
                "P2P broadcast packet received (layout assumed; please report this line): "
                "from {}:{}, {} bytes: {}{}",
                address, from.Port(), packet.size(), hex, packet.size() > shown ? " ..." : "");
}

constexpr u16 P2PPortFallbacks = 16;

u16 StartLocked(P2PState& state, u16 udp_port, bool allow_fallback) {
    if (!Host::Initialize()) {
        return 0;
    }
    P2P::TransportConfig config;
    config.signaling_channels = ChannelCount;
    config.classify_signaling = ClassifySignaling;
    const auto try_port = [&](u16 port, Error* error) {
        auto codec = std::make_unique<P2P::FramingCodec>(state.keyring, LogBroadcast);
        return P2P::Transport::Create(AF_INET, P2P::Endpoint::IPv4("0.0.0.0", port),
                                      std::move(codec), config, error);
    };
    Error error;
    auto transport = try_port(udp_port, &error);
    for (u16 i = 1; !transport && allow_fallback && error == Error::AddrInUse && udp_port != 0 &&
                    i <= P2PPortFallbacks && udp_port + i <= 0xffff;
         ++i) {
        transport = try_port(static_cast<u16>(udp_port + i), &error);
    }
    if (transport) {
        // A distant link for tests on one PC: SHADPS4_P2P_TEST_DELAY_MS, _JITTER_MS, _LOSS (%).
        const auto number = [](const char* name) {
            const char* env = std::getenv(name);
            return env != nullptr ? std::max(0.0, std::atof(env)) : 0.0;
        };
        const double delay = number("SHADPS4_P2P_TEST_DELAY_MS");
        const double jitter = number("SHADPS4_P2P_TEST_JITTER_MS");
        const double loss = std::min(100.0, number("SHADPS4_P2P_TEST_LOSS"));
        if (delay > 0 || jitter > 0 || loss > 0) {
            using Ms = std::chrono::duration<double, std::milli>;
            transport->SetOutgoingDelayForTesting(
                std::chrono::duration_cast<P2P::Clock::duration>(Ms{delay}),
                std::chrono::duration_cast<P2P::Clock::duration>(Ms{jitter}));
            transport->SetOutgoingLossForTesting(loss / 100.0);
            LOG_WARNING(Lib_Net,
                        "P2P test link: every packet sent {} ms late (+ up to {} ms), {}% lost",
                        delay, jitter, loss);
        }
    }
    if (!transport) {
        if (state.last_failure != std::pair{udp_port, error}) {
            state.last_failure = {udp_port, error};
            LOG_ERROR(Lib_Net, "cannot start P2P on UDP port {}: {}", udp_port,
                      ErrnoName(static_cast<int>(error)));
        } else {
            LOG_DEBUG(Lib_Net, "cannot start P2P on UDP port {}: {}", udp_port,
                      ErrnoName(static_cast<int>(error)));
        }
        return 0;
    }
    state.last_failure = {0, Error::Ok};
    const u16 port = transport->BoundPort();
    state.transport = transport;
    ApplyRelay(state, GetSystemHooks());
    Core::Net::SetP2PTransport(AF_INET, std::move(transport));
    if (udp_port != 0 && port != udp_port) {
        LOG_WARNING(Lib_Net,
                    "UDP port {} is in use (another instance?), P2P transport on UDP port {} "
                    "instead. Set p2p_port to choose one.",
                    udp_port, port);
    } else {
        LOG_INFO(Lib_Net, "P2P transport on UDP port {}", port);
    }
    return port;
}

u16 PortToBind(const P2PState& state, const SystemHooks& hooks) {
    return hooks.p2p_port ? hooks.p2p_port() : state.configured_port;
}

std::shared_ptr<P2P::Transport> RunningTransport() {
    auto& state = P2PStateInstance();
    const auto hooks = GetSystemHooks();
    std::shared_ptr<P2P::Transport> transport;
    u16 started = 0;
    {
        std::scoped_lock lock{state.mutex};
        const auto now = std::chrono::steady_clock::now();
        if (!state.transport && now >= state.retry_after) {
            started = StartLocked(state, PortToBind(state, hooks), true);
            if (started == 0) {
                state.retry_after = now + std::chrono::seconds{2};
            }
        }
        transport = state.transport;
    }
    if (started != 0 && hooks.p2p_started) {
        hooks.p2p_started(started);
    }
    return transport;
}

int ChannelSendTo(const void* data, u32 len, u32 dest_addr, u16 dest_port) {
    const auto transport = RunningTransport();
    if (!transport || (data == nullptr && len != 0)) {
        return -1;
    }
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = dest_addr;
    to.sin_port = dest_port;
    const auto endpoint =
        P2P::Endpoint::FromSockaddr(reinterpret_cast<const sockaddr*>(&to), sizeof(to));
    const Error e = transport->SendSignaling(
        {static_cast<const u8*>(data), static_cast<size_t>(len)}, endpoint);
    return e == Error::Ok ? static_cast<int>(len) : -1;
}

int ChannelRecvFrom(size_t channel, void* buf, u32 len, u32* from_addr, u16* from_port) {
    const auto transport = RunningTransport();
    std::vector<u8> packet;
    P2P::Endpoint from;
    if (!transport || !transport->RecvSignaling(channel, &packet, &from)) {
        return -1;
    }
    const u32 n = std::min<u32>(len, static_cast<u32>(packet.size()));
    if (buf != nullptr) {
        std::memcpy(buf, packet.data(), n);
    }
    const auto* in = reinterpret_cast<const sockaddr_in*>(&from.addr);
    if (from_addr != nullptr) {
        *from_addr = in->sin_addr.s_addr;
    }
    if (from_port != nullptr) {
        *from_port = in->sin_port;
    }
    return static_cast<int>(n);
}

constexpr std::array<u8, 4> StunCookie{0x21, 0x12, 0xa4, 0x42};
constexpr size_t StunHeaderSize = 20;
constexpr u16 StunBindingSuccess = 0x0101;
constexpr u16 StunMappedAddress = 0x0001;
constexpr u16 StunXorMappedAddress = 0x0020;
constexpr u16 DefaultStunPort = 3478;
constexpr auto StunRetryInterval = std::chrono::seconds{2};
constexpr auto StunRefreshInterval = std::chrono::seconds{20};
constexpr auto StunResolveInterval = std::chrono::seconds{30};
constexpr int StunUnansweredLimit = 5;

struct StunState {
    std::mutex mutex;
    std::optional<P2P::Endpoint> server;
    std::chrono::steady_clock::time_point next_resolve{};
    std::chrono::steady_clock::time_point next_request{};
    std::array<u8, 12> transaction{};
    int unanswered = 0;
    bool answered = false;
};

std::optional<P2P::Endpoint> ResolveStunServer() {
    const char* env = std::getenv("SHADPS4_STUN_SERVER");
    std::string host = env && env[0] != '\0' ? env : "stun.cloudflare.com";
    u16 port = DefaultStunPort;
    if (const auto colon = host.rfind(':'); colon != std::string::npos) {
        const int value = std::atoi(host.c_str() + colon + 1);
        port = value > 0 && value <= 0xffff ? static_cast<u16>(value) : DefaultStunPort;
        host.erase(colon);
    }
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* found = nullptr;
    if (!Host::Initialize() || getaddrinfo(host.c_str(), nullptr, &hints, &found) != 0 ||
        found == nullptr) {
        LOG_ERROR(Lib_Net, "STUN: cannot resolve '{}'", host);
        return std::nullopt;
    }
    const u32 addr = reinterpret_cast<const sockaddr_in*>(found->ai_addr)->sin_addr.s_addr;
    freeaddrinfo(found);
    LOG_INFO(Lib_Net, "STUN server {}:{}", host, port);
    return MakeEndpoint(addr, sceNetHtons(port));
}

// The mapped address of a binding success response to `transaction`, in network order.
bool ParseStunAnswer(std::span<const u8> packet, const std::array<u8, 12>& transaction, u32* addr,
                     u16* port) {
    if (packet.size() < StunHeaderSize || ((packet[0] << 8) | packet[1]) != StunBindingSuccess ||
        std::memcmp(packet.data() + 4, StunCookie.data(), StunCookie.size()) != 0 ||
        std::memcmp(packet.data() + 8, transaction.data(), transaction.size()) != 0) {
        return false;
    }
    const size_t end =
        std::min(packet.size(), StunHeaderSize + ((size_t{packet[2]} << 8) | packet[3]));
    bool found = false;
    for (size_t pos = StunHeaderSize; pos + 4 <= end;) {
        const u16 type = static_cast<u16>((packet[pos] << 8) | packet[pos + 1]);
        const size_t len = (size_t{packet[pos + 2]} << 8) | packet[pos + 3];
        const u8* value = packet.data() + pos + 4;
        if (pos + 4 + len > end) {
            break;
        }
        // Family 1 is IPv4: one reserved byte, the family, the port, the address.
        const bool is_xor = type == StunXorMappedAddress;
        if ((is_xor || (type == StunMappedAddress && !found)) && len >= 8 && value[1] == 0x01) {
            std::array<u8, 6> raw{};
            std::memcpy(raw.data(), value + 2, raw.size());
            if (is_xor) {
                raw[0] ^= StunCookie[0];
                raw[1] ^= StunCookie[1];
                for (size_t i = 0; i < 4; ++i) {
                    raw[2 + i] ^= StunCookie[i];
                }
            }
            std::memcpy(port, raw.data(), 2);
            std::memcpy(addr, raw.data() + 2, 4);
            found = true;
            if (is_xor) {
                break;
            }
        }
        pos += 4 + ((len + 3) & ~size_t{3});
    }
    return found && *addr != 0 && *port != 0;
}

} // namespace

bool P2PStunStep(u32* mapped_addr, u16* mapped_port) {
    const auto transport = RunningTransport();
    if (!transport) {
        return false;
    }
    static StunState stun;
    std::scoped_lock lock{stun.mutex};
    const auto now = std::chrono::steady_clock::now();
    if (!stun.server) {
        if (now < stun.next_resolve) {
            return false;
        }
        stun.next_resolve = now + StunResolveInterval;
        stun.server = ResolveStunServer();
        stun.unanswered = 0;
        if (!stun.server) {
            return false;
        }
    }

    bool got = false;
    std::vector<u8> packet;
    while (transport->RecvPlain(&packet)) {
        if (ParseStunAnswer(packet, stun.transaction, mapped_addr, mapped_port)) {
            got = true;
            stun.answered = true;
            stun.unanswered = 0;
            stun.next_request = now + StunRefreshInterval;
        }
    }

    if (now >= stun.next_request) {
        if (++stun.unanswered > StunUnansweredLimit) {
            // Its address may have changed, or it is down: look the name up again.
            stun.server.reset();
            stun.answered = false;
            return got;
        }
        static std::mt19937 rng{std::random_device{}()};
        for (u8& b : stun.transaction) {
            b = static_cast<u8>(rng());
        }
        std::array<u8, StunHeaderSize> request{0x00, 0x01, 0x00, 0x00};
        std::memcpy(request.data() + 4, StunCookie.data(), StunCookie.size());
        std::memcpy(request.data() + 8, stun.transaction.data(), stun.transaction.size());
        transport->SendPlain(request, *stun.server);
        stun.next_request = now + StunRetryInterval;
    }
    return got;
}

void ConfigureP2P(u16 udp_port, u32 advertised_addr) {
    auto& state = P2PStateInstance();
    std::scoped_lock lock{state.mutex};
    state.configured_port = udp_port;
    state.advertised_addr = advertised_addr;
    const u32 ip = sceNetNtohl(advertised_addr);
    LOG_INFO(Lib_Net, "P2P configured: UDP port {}, advertised address {}.{}.{}.{}", udp_port,
             ip >> 24, (ip >> 16) & 0xff, (ip >> 8) & 0xff, ip & 0xff);
}

void ConfigureP2PRelay(u32 server_addr, u16 server_udp_port) {
    const char* env = std::getenv("SHADPS4_P2P_RELAY");
    const std::string spec = env ? env : "";
    const char* only = std::getenv("SHADPS4_P2P_RELAY_ONLY");
    const char* block = std::getenv("SHADPS4_P2P_BLOCK_DIRECT");
    std::optional<P2P::RelayConfig> config;
    if (spec == "off" || spec == "0") {
        LOG_INFO(Lib_Net, "P2P relay off (SHADPS4_P2P_RELAY)");
    } else {
        std::vector<P2P::Endpoint> relays;
        std::string names;
        const auto add = [&](u32 addr, u16 port) { // port in host order
            const auto relay = MakeEndpoint(addr, sceNetHtons(port));
            if (std::ranges::find(relays, relay) != relays.end()) {
                return;
            }
            if (relays.size() == P2P::MaxRelays) {
                LOG_WARNING(Lib_Net, "P2P relay: more than {} relays, the rest ignored",
                            P2P::MaxRelays);
                return;
            }
            relays.push_back(relay);
            const u32 ip = sceNetNtohl(addr);
            names += fmt::format("{}{}.{}.{}.{}:{}", names.empty() ? "" : ", ", ip >> 24,
                                 (ip >> 16) & 0xff, (ip >> 8) & 0xff, ip & 0xff, port);
        };
        if (spec.empty() && server_addr != 0) {
            add(server_addr, DefaultRelayPort);
        }
        for (size_t start = 0; start < spec.size();) {
            const size_t end = std::min(spec.find(',', start), spec.size());
            const std::string entry = spec.substr(start, end - start);
            start = end + 1;
            std::string host = entry;
            u16 port = DefaultRelayPort;
            if (const auto colon = entry.rfind(':'); colon != std::string::npos) {
                host = entry.substr(0, colon);
                const int value = std::atoi(entry.c_str() + colon + 1);
                port = value > 0 && value <= 0xffff ? static_cast<u16>(value) : DefaultRelayPort;
            }
            addrinfo hints{};
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_DGRAM;
            addrinfo* found = nullptr;
            if (!host.empty() && Host::Initialize() &&
                getaddrinfo(host.c_str(), nullptr, &hints, &found) == 0 && found != nullptr) {
                add(reinterpret_cast<const sockaddr_in*>(found->ai_addr)->sin_addr.s_addr, port);
                freeaddrinfo(found);
            } else {
                LOG_ERROR(Lib_Net, "P2P relay: cannot resolve '{}', not used", host);
            }
        }
        if (!relays.empty()) {
            config.emplace();
            config->relays = std::move(relays);
            if (server_addr != 0 && server_udp_port != 0) {
                config->direct_only.push_back(MakeEndpoint(server_addr, server_udp_port));
            }
            config->relay_only = only != nullptr && only[0] == '1';
            config->block_direct = block != nullptr && block[0] == '1';
            LOG_INFO(Lib_Net, "P2P relay {}: {}", names,
                     config->relay_only
                         ? "every peer packet goes through it (SHADPS4_P2P_RELAY_ONLY)"
                     : config->block_direct ? "fallback, direct packets from peers dropped "
                                              "(SHADPS4_P2P_BLOCK_DIRECT)"
                                            : "used for peers that do not answer directly");
        } else if (!spec.empty()) {
            LOG_ERROR(Lib_Net, "P2P relay off: no usable relay in SHADPS4_P2P_RELAY");
        }
    }
    const auto hooks = GetSystemHooks();
    auto& state = P2PStateInstance();
    std::scoped_lock lock{state.mutex};
    state.relay = std::move(config);
    ApplyRelay(state, hooks);
}

void SetP2PPlayerRelays(const std::vector<std::pair<u32, u16>>& relays) {
    if (const char* env = std::getenv("SHADPS4_P2P_RELAY"); env != nullptr && env[0] != '\0') {
        return;
    }
    const auto hooks = GetSystemHooks();
    auto& state = P2PStateInstance();
    std::scoped_lock lock{state.mutex};
    std::vector<P2P::Endpoint> list;
    for (const auto& [addr, port] : relays) {
        // A relay at our own address would be ourselves, or a neighbour behind the same router.
        if (addr != 0 && port != 0 && addr != state.observed_addr && list.size() < P2P::MaxRelays) {
            list.push_back(MakeEndpoint(addr, port));
        }
    }
    if (!state.relay) {
        const char* only = std::getenv("SHADPS4_P2P_RELAY_ONLY");
        const char* block = std::getenv("SHADPS4_P2P_BLOCK_DIRECT");
        state.relay.emplace();
        state.relay->relay_only = only != nullptr && only[0] == '1';
        state.relay->block_direct = block != nullptr && block[0] == '1';
        state.relay->relays = std::move(list);
        LOG_INFO(Lib_Net, "P2P relay: {} served by other players", state.relay->relays.size());
        ApplyRelay(state, hooks);
        return;
    }
    if (state.relay->relays != list) {
        LOG_INFO(Lib_Net, "P2P relay: {} served by other players", list.size());
    }
    state.relay->relays = std::move(list);
    if (state.transport) {
        state.transport->UpdateRelays(state.relay->relays);
    }
}

std::vector<std::pair<u32, u16>> GetP2PReachableRelays() {
    auto& state = P2PStateInstance();
    std::scoped_lock lock{state.mutex};
    std::vector<std::pair<u32, u16>> reachable;
    if (state.transport) {
        for (const P2P::Endpoint& relay : state.transport->ReachableRelays()) {
            const auto* in = reinterpret_cast<const sockaddr_in*>(&relay.addr);
            reachable.emplace_back(in->sin_addr.s_addr, in->sin_port);
        }
    }
    return reachable;
}

bool ServeP2PRelay(bool on) {
    const char* env = std::getenv("SHADPS4_P2P_SERVE_RELAY");
    on = on && !(env != nullptr && env[0] == '0');
    auto& state = P2PStateInstance();
    std::scoped_lock lock{state.mutex};
    if (state.serve_relay != on) {
        state.serve_relay = on;
        LOG_INFO(Lib_Net, "P2P relay for other players: {}", on ? "served from the P2P port" : "off");
    }
    if (state.transport) {
        state.transport->ServeRelay(on);
    }
    return on;
}

void SetP2PObservedAddress(u32 addr, u16 port) {
    const auto hooks = GetSystemHooks();
    auto& state = P2PStateInstance();
    std::scoped_lock lock{state.mutex};
    state.observed_addr = addr;
    state.observed_port = port;
    if (state.transport) {
        // No-op in the transport unless something changed.
        state.transport->SetRelayIdentity(RelayIdentity(state, hooks));
    }
}

u16 StartP2P(u16 udp_port) {
    StopP2P();
    auto& state = P2PStateInstance();
    u16 started = 0;
    {
        std::scoped_lock lock{state.mutex};
        started = StartLocked(state, udp_port, false);
        state.retry_after = {};
    }
    const auto hooks = GetSystemHooks();
    if (started != 0 && hooks.p2p_started) {
        hooks.p2p_started(started);
    }
    return started;
}

void StopP2P() {
    auto& state = P2PStateInstance();
    u16 stopped = 0;
    {
        std::scoped_lock lock{state.mutex};
        if (state.transport) {
            stopped = state.transport->BoundPort();
        }
        state.transport.reset();
        state.retry_after = {};
        Core::Net::SetP2PTransport(AF_INET, nullptr);
    }
    if (stopped != 0) {
        LOG_INFO(Lib_Net, "P2P transport on UDP port {} stopped", stopped);
    }
    const auto hooks = GetSystemHooks();
    if (stopped != 0 && hooks.p2p_stopped) {
        hooks.p2p_stopped(stopped);
    }
}

std::shared_ptr<P2P::Keyring> GetP2PKeyring() {
    auto& state = P2PStateInstance();
    std::scoped_lock lock{state.mutex};
    return state.keyring;
}

bool EnsureP2PTransport() {
    return RunningTransport() != nullptr;
}

bool P2PTransportIsReady() {
    auto& state = P2PStateInstance();
    std::scoped_lock lock{state.mutex};
    return state.transport != nullptr;
}

u16 GetP2PConfiguredPort() {
    const auto hooks = GetSystemHooks();
    auto& state = P2PStateInstance();
    std::scoped_lock lock{state.mutex};
    return PortToBind(state, hooks);
}

void NoteP2PSignalingRtt(u32 addr, u16 port, u32 rtt_us) {
    std::shared_ptr<P2P::Transport> transport;
    {
        auto& state = P2PStateInstance();
        std::scoped_lock lock{state.mutex};
        transport = state.transport;
    }
    if (transport) {
        transport->NoteSignalingRtt(MakeEndpoint(addr, port), std::chrono::microseconds{rtt_us});
    }
}

u16 GetP2PBoundPort() {
    auto& state = P2PStateInstance();
    std::scoped_lock lock{state.mutex};
    return state.transport ? state.transport->BoundPort() : 0;
}

u32 GetP2PAdvertisedAddr() {
    u32 configured = 0;
    {
        auto& state = P2PStateInstance();
        std::scoped_lock lock{state.mutex};
        configured = state.advertised_addr;
    }
    if (configured != 0) {
        return configured;
    }
    const auto hooks = GetSystemHooks();
    return hooks.public_addr ? hooks.public_addr() : 0;
}

u16 GetP2PAdvertisedPort() {
    const u16 bound = GetP2PBoundPort();
    return bound != 0 ? bound : GetP2PConfiguredPort();
}

int P2PSignalingSendTo(const void* data, u32 len, u32 dest_addr, u16 dest_port) {
    return ChannelSendTo(data, len, dest_addr, dest_port);
}

int P2PSignalingRecvFrom(void* buf, u32 len, u32* from_addr, u16* from_port) {
    return ChannelRecvFrom(Signaling, buf, len, from_addr, from_port);
}

int P2PControlSendTo(const void* data, u32 len, u32 dest_addr, u16 dest_port) {
    return ChannelSendTo(data, len, dest_addr, dest_port);
}

int P2PControlRecvFrom(void* buf, u32 len, u32* from_addr, u16* from_port) {
    return ChannelRecvFrom(Control, buf, len, from_addr, from_port);
}

int P2PMatching2SendTo(const void* data, u32 len, u32 dest_addr, u16 dest_port) {
    return ChannelSendTo(data, len, dest_addr, dest_port);
}

int P2PMatching2RecvFrom(void* buf, u32 len, u32* from_addr, u16* from_port) {
    return ChannelRecvFrom(Matching2, buf, len, from_addr, from_port);
}

} // namespace Libraries::Net
