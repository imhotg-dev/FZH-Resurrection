// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <mutex>
#include <string>
#include <vector>
#include "common/types.h"
#include "shadnet/client.h" // socket platform typedefs

namespace ShadNet {

// A server address written as "ws://host" is reached over WebSocket: the same packets, one per
// binary message. Removes the scheme from `host` and returns true for such an address.
bool StripWebSocketScheme(std::string& host);

// Why the last socket call failed, from WSAGetLastError() or errno: "receive timed out (10060)".
std::string LastSocketError();

// WebSocket client (RFC 6455) over a connected, blocking TCP socket. No TLS.
class WebSocketStream {
public:
    explicit WebSocketStream(ShadSocketHandle sock) : m_sock(sock) {}

    // False unless the server switches protocols.
    bool Handshake(const std::string& host, u16 port, const std::string& path);
    // The next n bytes of binary message payload, message boundaries ignored. Answers pings.
    // False on close or error.
    bool Recv(u8* buf, u32 n);
    bool SendBinary(const u8* data, size_t n);
    bool SendPing();

    // Why the last Recv returned false: the other end closed (and its close code), or the error.
    const std::string& RecvError() const {
        return m_recv_error;
    }
    // Why the last send failed.
    std::string SendError() {
        std::lock_guard lock(m_mutex_send);
        return m_send_error;
    }

private:
    bool RecvRaw(u8* buf, size_t n);
    bool SendFrame(u8 opcode, const u8* data, size_t n);
    bool ReadFrame();

    ShadSocketHandle m_sock;
    std::mutex m_mutex_send;
    std::vector<u8> m_payload; // binary payload received and not yet consumed
    size_t m_payload_pos = 0;
    std::string m_recv_error;
    std::string m_send_error; // written under m_mutex_send
};

} // namespace ShadNet
