// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>
#include <utility>
#include <vector>

#include "common/types.h"

namespace Core::Net::P2P {
class Keyring;
}

namespace Libraries::Net {
void ConfigureP2P(u16 udp_port, u32 advertised_addr);
u16 StartP2P(u16 udp_port);
void StopP2P();
std::shared_ptr<Core::Net::P2P::Keyring> GetP2PKeyring();

// Relay fallback for peers that cannot be reached directly. The relay runs next to the
// signaling server (same host, UDP 31316) unless SHADPS4_P2P_RELAY=host[:port] says otherwise;
// SHADPS4_P2P_RELAY=off disables it, SHADPS4_P2P_RELAY_ONLY=1 sends every peer packet through
// it, SHADPS4_P2P_BLOCK_DIRECT=1 drops direct packets from peers to exercise the fallback on
// one machine. Addresses and ports in network order.
void ConfigureP2PRelay(u32 server_addr, u16 server_udp_port);
// Our address as the signaling server sees it (STUN echo): what peers are told to send to.
void SetP2PObservedAddress(u32 addr, u16 port);

// Relays the players serve from their own P2P ports, for a server that only keeps their list.
// The list replaces the previous one; SHADPS4_P2P_RELAY, when set, wins over it. Network order.
void SetP2PPlayerRelays(const std::vector<std::pair<u32, u16>>& relays);
// The relays that answer our registrations, network order.
std::vector<std::pair<u32, u16>> GetP2PReachableRelays();
// Serves the relay to other players from the P2P port. Returns whether it is served:
// SHADPS4_P2P_SERVE_RELAY=0 keeps it off.
bool ServeP2PRelay(bool on);

// Public STUN, for a signaling server that cannot see our UDP address itself. Call it often: it
// sends a binding request from the P2P port when one is due and returns true when an answer has
// come in, with the address the internet sees us at (network order). The server is
// stun.cloudflare.com:3478 unless SHADPS4_STUN_SERVER=host[:port] names another.
bool P2PStunStep(u32* mapped_addr, u16* mapped_port);

// Used by NP signaling/matching.
bool EnsureP2PTransport();
bool P2PTransportIsReady();
u16 GetP2PConfiguredPort(); // host order
u16 GetP2PBoundPort();      // host order, 0 when not running
// A signaling round trip to a peer, for the periodic P2P traffic report. Network order.
void NoteP2PSignalingRtt(u32 addr, u16 port, u32 rtt_us);
u32 GetP2PAdvertisedAddr(); // Network order, 0 if unknown.
u16 GetP2PAdvertisedPort();
int P2PSignalingSendTo(const void* data, u32 len, u32 dest_addr, u16 dest_port);
int P2PSignalingRecvFrom(void* buf, u32 len, u32* from_addr, u16* from_port);
int P2PControlSendTo(const void* data, u32 len, u32 dest_addr, u16 dest_port);
int P2PControlRecvFrom(void* buf, u32 len, u32* from_addr, u16* from_port);
int P2PMatching2SendTo(const void* data, u32 len, u32 dest_addr, u16 dest_port);
int P2PMatching2RecvFrom(void* buf, u32 len, u32* from_addr, u16* from_port);

} // namespace Libraries::Net
