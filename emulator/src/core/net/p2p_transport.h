// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// One UDP socket shared by P2P datagrams, P2P TCP streams and signaling.

#pragma once

#include <array>
#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/net/p2p_tcp.h"

namespace Core::Net::P2P {

struct Endpoint {
    sockaddr_storage addr{};

    static Endpoint FromSockaddr(const sockaddr* sa, socklen_t len);
    static Endpoint IPv4(const char* dotted, u16 port);
    int Family() const {
        return addr.ss_family;
    }
    socklen_t Length() const;
    const sockaddr* Sockaddr() const {
        return reinterpret_cast<const sockaddr*>(&addr);
    }
    u16 Port() const; // host byte order
    bool operator<(const Endpoint& other) const;
    bool operator==(const Endpoint& other) const;
};

struct Protection {
    bool crypto = false;
    bool signature = false;
};

class Codec {
public:
    enum class Kind { Invalid, Stream, Datagram, Signaling };
    struct Decoded {
        Kind kind = Kind::Invalid;
        u16 src_vport = 0; // datagrams only
        u16 dst_vport = 0;
        std::vector<u8> payload;
    };

    virtual ~Codec() = default;
    virtual Decoded Decode(std::span<const u8> packet, const Endpoint& from) = 0;
    virtual std::vector<u8> EncodeStream(std::span<const u8> tcp_segment, const Endpoint& to,
                                         Protection protection) = 0;
    virtual std::vector<u8> EncodeDatagram(u16 src_vport, u16 dst_vport,
                                           std::span<const u8> payload, const Endpoint& to,
                                           Protection protection) = 0;
    virtual std::vector<u8> EncodeSignaling(std::span<const u8> data, const Endpoint& to) = 0;
    virtual PseudoHeader StreamPseudoHeader(const Endpoint& peer) = 0;
};

struct TransportConfig {
    TcpConfig tcp;
    size_t datagram_queue_bytes = 40 * 1024; // per vport, PS4's SO_RCVBUF
    size_t signaling_queue_packets = 256;    // per channel
    size_t signaling_channels = 1;
    std::function<size_t(std::span<const u8>)> classify_signaling;
    int max_backlog = 64;
    // TODO: NAT changes the addresses in the pseudo-header, so peer checksums may not
    // match. Off until tested.
    bool verify_stream_checksum = false;
};

constexpr size_t MaxRelays = 8;

// Fallback route through UDP relays for peers that cannot be reached directly (symmetric NAT,
// no forwarded port). Layers above the socket never see it: relayed packets are delivered as if
// they came from the peer's own address. We register with every relay; each peer is reached
// through one of them once both sides agree on it.
struct RelayConfig {
    std::vector<Endpoint> relays;      // IPv4, at most MaxRelays, the operator's preference first
    std::vector<Endpoint> direct_only; // never relayed, e.g. the signaling server
    bool relay_only = false;           // testing: every peer packet goes through the relay
    bool block_direct = false;         // testing: drop what peers send us directly
};

class ReadinessFlag {
public:
    bool Valid() const {
        return wake_.Valid();
    }
    void Set(bool ready);
    Host::NativeSocket PollHandle() const {
        return wake_.PollHandle();
    }

private:
    Host::WakeHandle wake_;
    bool ready_ = false;
};

struct Readiness {
    ReadinessFlag readable; // data, EOF, error or accept
    ReadinessFlag writable; // space or error
};

struct IoResult {
    size_t bytes;
    Error error;
};

struct ConnectionKey {
    Endpoint peer;
    u16 peer_vport;
    u16 local_vport;
    bool operator<(const ConnectionKey& other) const;
};

class Transport;
struct DatagramBinding;
struct Connection;
struct ListenerState;

class DatagramSocket {
public:
    ~DatagramSocket();

    Error Bind(u16 vport); // 0 = any free vport
    Error SetPeer(const Endpoint& peer, u16 vport);
    void SetProtection(Protection protection);
    // to == nullptr sends to the SetPeer peer. extra is per-message protection.
    IoResult SendTo(std::span<const u8> data, const Endpoint* to, u16 to_vport,
                    Protection extra = {});
    IoResult RecvFrom(std::span<u8> out, bool peek, Endpoint* from, u16* from_vport);
    u32 Events() const; // Host::EventBits
    const Readiness& Handles() const {
        return *readiness_;
    }
    u16 BoundVport() const;
    u16 TransportPort() const;
    bool GetPeer(Endpoint* peer, u16* peer_vport) const;
    Protection GetProtection() const;
    void Close();

private:
    friend class Transport;
    explicit DatagramSocket(std::shared_ptr<Transport> transport);
    Error BindLocked(u16 vport);

    std::shared_ptr<Transport> transport_;
    std::shared_ptr<Readiness> readiness_;
    std::shared_ptr<DatagramBinding> binding_;
    Protection protection_;
    std::optional<std::pair<Endpoint, u16>> peer_;
};

class StreamSocket {
public:
    ~StreamSocket();

    void SetProtection(Protection protection);
    Error Bind(u16 vport);
    Error Listen(int backlog);
    Error Connect(const Endpoint& peer, u16 peer_vport);
    Error ConnectResult() const;
    std::shared_ptr<StreamSocket> Accept(Endpoint* peer, u16* peer_vport, Error* error);
    IoResult Send(std::span<const u8> data);
    IoResult Recv(std::span<u8> out, bool peek);
    Error Shutdown(int how); // 0 = read, 1 = write, 2 = both
    void Close();
    void Abort();

    u32 Events() const;
    const Readiness& Handles() const {
        return *readiness_;
    }
    std::optional<TcpState> State() const;
    bool GetPeer(Endpoint* peer, u16* peer_vport) const;
    u16 BoundVport() const;
    u16 TransportPort() const;
    Protection GetProtection() const;

private:
    friend class Transport;
    StreamSocket(std::shared_ptr<Transport> transport, std::shared_ptr<Readiness> readiness);
    Error BindLocked(u16 vport); // transport mutex held

    std::shared_ptr<Transport> transport_;
    std::shared_ptr<Readiness> readiness_;
    Protection protection_;
    u16 bound_vport_ = 0;
    bool owns_vport_ = false;
    bool read_shutdown_ = false;
    bool closed_ = false;
    std::shared_ptr<ListenerState> listener_;
    std::shared_ptr<Connection> connection_;
};

class Transport : public std::enable_shared_from_this<Transport> {
public:
    static std::shared_ptr<Transport> Create(int family, const Endpoint& bind_address,
                                             std::unique_ptr<Codec> codec,
                                             const TransportConfig& config, Error* error);
    ~Transport();

    u16 BoundPort() const {
        return bound_port_;
    }
    int Family() const {
        return family_;
    }

    std::shared_ptr<DatagramSocket> CreateDatagram();
    std::shared_ptr<StreamSocket> CreateStream();

    Error SendSignaling(std::span<const u8> data, const Endpoint& to);
    bool RecvSignaling(size_t channel, std::vector<u8>* data, Endpoint* from);

    // Packets of a service that does not speak our framing (a public STUN server): sent as
    // they are, and what that address sends back is kept apart from peer traffic.
    Error SendPlain(std::span<const u8> data, const Endpoint& to);
    bool RecvPlain(std::vector<u8>* data);

    void SetOutgoingLossForTesting(double probability);
    // Every outgoing packet leaves `delay` plus up to `jitter` later, as over a distant link.
    void SetOutgoingDelayForTesting(Clock::duration delay, Clock::duration jitter);

    // nullopt turns the relay off.
    void SetRelay(const std::optional<RelayConfig>& config);
    // Addresses peers know us by (what the signaling server hands out), primary first. The
    // relay forwards packets sent to any of them.
    void SetRelayIdentity(std::vector<Endpoint> addresses);
    // Replaces the relay list while peers are routed: relays that stay keep their state. Does
    // nothing while the relay is off.
    void UpdateRelays(const std::vector<Endpoint>& relays);
    // The relays that answer our registrations.
    std::vector<Endpoint> ReachableRelays() const;
    // Makes this socket a relay for other players: it answers their registrations and forwards
    // packets between registered addresses.
    void ServeRelay(bool on);

    // A signaling round trip to a peer, shown in the periodic traffic report.
    void NoteSignalingRtt(const Endpoint& peer, Clock::duration rtt);

private:
    friend class DatagramSocket;
    friend class StreamSocket;

    Transport(int family, std::unique_ptr<Codec> codec, const TransportConfig& config);

    // A slot whose address has no family is vacant: relay sets index relays_, so a relay that
    // leaves the list frees its slot instead of shifting the others.
    struct RelayServer {
        Endpoint address;
        Clock::time_point next_register{};
        Clock::time_point last_register{};
        Clock::time_point last_forward{}; // a peer packet went through it
        std::optional<Clock::time_point> unanswered_since; // oldest register without an answer
        std::optional<Clock::time_point> last_ack;
        std::optional<Clock::duration> rtt;
        bool usable = false;   // as last logged
        bool announced = false; // logged the current registration
    };

    // Relay sets are bit masks over relays_.
    struct PeerPath {
        std::optional<Clock::time_point> unanswered_since; // sending, nothing direct came back
        std::optional<Clock::time_point> last_direct_rx;
        std::array<std::optional<Clock::time_point>, MaxRelays> relay_rx;
        Clock::time_point last_probe{};
        Clock::time_point last_used{};
        std::optional<size_t> relay; // the relay agreed on with the peer
        u32 route = 0;               // relays in use as last logged, 0 = direct
        const char* route_reason = nullptr;
    };

    void ThreadMain();
    void OnReceive(std::span<const u8> packet, const Endpoint& from, Clock::time_point now);
    void HandleRelayPacket(size_t relay, std::span<const u8> packet, Clock::time_point now);
    std::optional<size_t> RelayIndex(const Endpoint& endpoint) const;
    bool IsRelayablePeer(const Endpoint& endpoint) const;
    bool RelayUsable(const RelayServer& relay, Clock::time_point now) const;
    u32 UsableRelays(Clock::time_point now) const;
    u32 ListedRelays() const;
    void ServeRelayPacket(std::span<const u8> packet, const Endpoint& from, Clock::time_point now);
    void SweepRelayClients(Clock::time_point now);
    u32 FastestRelays(u32 candidates, size_t count) const;
    // Picks the route for a packet to a peer. Direct and relays can both be set while no relay
    // is confirmed.
    void ChooseRoute(const Endpoint& to, Clock::time_point now, bool* direct, u32* relays);
    u32 ChooseRelays(PeerPath& path, const Endpoint& peer, Clock::time_point now, u32 usable);
    void SetRoute(PeerPath& path, const Endpoint& peer, u32 relays, const char* reason);
    Error SendDirect(std::span<const u8> packet, const Endpoint& to);
    Error SendNow(std::span<const u8> packet, const Endpoint& to);
    void SendDelayed(Clock::time_point now);
    Error SendViaRelay(std::span<const u8> packet, const Endpoint& to, const Endpoint& relay);
    void RelayTimer(Clock::time_point now);
    void HandlePacket(std::span<const u8> packet, const Endpoint& from, Clock::time_point now);
    void HandleStreamSegment(std::span<const u8> bytes, const Endpoint& from,
                             Clock::time_point now);
    void HandleDatagram(Codec::Decoded& decoded, const Endpoint& from);
    void RunTimers(Clock::time_point now);
    std::optional<Clock::time_point> EarliestDeadline() const;

    // Game traffic (streams and datagrams) per peer since the last report.
    struct PeerTraffic {
        u64 sent_packets = 0;
        u64 sent_bytes = 0;
        u64 received_packets = 0;
        u64 received_bytes = 0;
        u64 dropped = 0; // datagrams dropped because the game did not read them in time
        u64 retransmissions = 0;
        std::optional<Clock::time_point> last_received; // kept across reports
        Clock::duration longest_gap{};
        Clock::duration rtt_total{};
        Clock::duration rtt_max{};
        u32 rtt_samples = 0;
    };
    PeerTraffic& Traffic(const Endpoint& peer, Clock::time_point now);
    void CountReceived(const Endpoint& from, size_t bytes, Clock::time_point now);
    void CountSent(const Endpoint& to, size_t bytes);
    void ReportTraffic(Clock::time_point now);
    std::string RouteName(const Endpoint& peer) const;

    std::shared_ptr<Connection> NewConnection(const ConnectionKey& key, Protection protection,
                                              std::shared_ptr<Readiness> readiness);
    void Update(const std::shared_ptr<Connection>& connection);
    void Reschedule(const Connection& connection);
    Error SendPacket(std::span<const u8> packet, const Endpoint& to);
    u16 AllocateVport(bool stream);
    u32 NewIss();

    const int family_;
    std::unique_ptr<Codec> codec_;
    const TransportConfig config_;
    Host::NativeSocket socket_ = Host::InvalidSocket;
    u16 bound_port_ = 0;

    mutable std::mutex mutex_;
    std::map<u16, std::shared_ptr<DatagramBinding>> datagram_bindings_;
    std::map<u16, std::shared_ptr<ListenerState>> listeners_;
    std::map<ConnectionKey, std::shared_ptr<Connection>> connections_;
    std::map<u16, int> stream_vports_in_use_;
    std::vector<std::deque<std::pair<std::vector<u8>, Endpoint>>> signaling_;
    std::optional<Endpoint> plain_peer_;
    std::deque<std::vector<u8>> plain_;
    u16 next_stream_port_ = 49152;    // 49152-65535
    u16 next_datagram_vport_ = 32768; // 32768-49999
    u64 iss_state_;
    double loss_for_testing_ = 0.0;
    u64 loss_rng_ = 0x9e3779b97f4a7c15ull;
    struct DelayedPacket {
        Clock::time_point due;
        std::vector<u8> packet;
        Endpoint to;
    };
    Clock::duration delay_for_testing_{};
    Clock::duration jitter_for_testing_{};
    std::deque<DelayedPacket> delayed_; // by due time

    std::optional<RelayConfig> relay_;
    std::vector<RelayServer> relays_;
    std::vector<Endpoint> relay_identity_;
    std::map<Endpoint, PeerPath> relay_paths_;

    // Relay served to other players. A client registers the addresses peers know it by; the
    // address its packets come from is where theirs are forwarded.
    struct RelayClient {
        Endpoint real;
        Clock::time_point until;
    };
    bool serve_relay_ = false;
    std::map<Endpoint, RelayClient> relay_clients_;                    // by registered address
    std::map<Endpoint, std::vector<Endpoint>> relay_client_addresses_; // by real address
    // (sender's real, destination's real) -> the destination's address the sender used.
    std::map<std::pair<Endpoint, Endpoint>, Endpoint> relay_client_names_;
    Clock::time_point relay_clients_swept_{};

    std::map<Endpoint, PeerTraffic> traffic_; // empty while no game traffic flows
    Clock::time_point traffic_since_{};
    Clock::time_point traffic_report_{};

    std::thread thread_;
    std::atomic<bool> stop_{false};
    Host::WakeHandle kick_;
    Clock::time_point sleeping_until_ = Clock::time_point::min();
    std::vector<u8> receive_buffer_;
};

} // namespace Core::Net::P2P
