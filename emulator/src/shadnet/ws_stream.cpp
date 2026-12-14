// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <array>
#include <cerrno>
#include <cstring>
#include <random>
#include <string_view>
#include <fmt/format.h>

#include "common/logging/log.h"
#include "shadnet/ws_stream.h"

namespace ShadNet {

namespace {

constexpr std::string_view Scheme = "ws://";
constexpr size_t MaxHandshakeReply = 8192;

constexpr u8 OpContinuation = 0x0;
constexpr u8 OpText = 0x1;
constexpr u8 OpBinary = 0x2;
constexpr u8 OpClose = 0x8;
constexpr u8 OpPing = 0x9;
constexpr u8 OpPong = 0xA;

std::array<u8, 4> RandomBytes4() {
    static thread_local std::mt19937 rng{std::random_device{}()};
    const u32 v = rng();
    return {static_cast<u8>(v), static_cast<u8>(v >> 8), static_cast<u8>(v >> 16),
            static_cast<u8>(v >> 24)};
}

std::string Base64(const u8* data, size_t n) {
    static constexpr char Alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < n; i += 3) {
        const u32 b0 = data[i];
        const u32 b1 = i + 1 < n ? data[i + 1] : 0;
        const u32 b2 = i + 2 < n ? data[i + 2] : 0;
        const u32 v = (b0 << 16) | (b1 << 8) | b2;
        out += Alphabet[v >> 18];
        out += Alphabet[(v >> 12) & 63];
        out += i + 1 < n ? Alphabet[(v >> 6) & 63] : '=';
        out += i + 2 < n ? Alphabet[v & 63] : '=';
    }
    return out;
}

} // namespace

bool StripWebSocketScheme(std::string& host) {
    if (!host.starts_with(Scheme)) {
        return false;
    }
    host.erase(0, Scheme.size());
    return true;
}

std::string LastSocketError() {
#ifdef _WIN32
    const int error = WSAGetLastError();
    switch (error) {
    case WSAETIMEDOUT:
        return fmt::format("receive timed out ({})", error);
    case WSAECONNRESET:
        return fmt::format("connection reset by the other end ({})", error);
    case WSAECONNABORTED:
        return fmt::format("connection aborted on this side ({})", error);
    case WSAENETRESET:
    case WSAENETDOWN:
    case WSAENETUNREACH:
        return fmt::format("network failure ({})", error);
    case WSAENOTSOCK:
    case WSAESHUTDOWN:
        return fmt::format("socket closed on this side ({})", error);
    default:
        return fmt::format("socket error {}", error);
    }
#else
    const int error = errno;
    if (error == EAGAIN || error == EWOULDBLOCK) {
        return fmt::format("receive timed out ({})", error);
    }
    if (error == ECONNRESET) {
        return fmt::format("connection reset by the other end ({})", error);
    }
    return fmt::format("socket error {} ({})", error, std::strerror(error));
#endif
}

bool WebSocketStream::RecvRaw(u8* buf, size_t n) {
    size_t got = 0;
    while (got < n) {
        const int r = static_cast<int>(
            ::recv(m_sock, reinterpret_cast<char*>(buf + got), static_cast<int>(n - got), 0));
        if (r == 0) {
            m_recv_error = "the other end closed the connection without a close frame";
            return false;
        }
        if (r < 0) {
            m_recv_error = LastSocketError();
            return false;
        }
        got += static_cast<size_t>(r);
    }
    return true;
}

bool WebSocketStream::Handshake(const std::string& host, u16 port, const std::string& path) {
    std::array<u8, 16> key{};
    for (size_t i = 0; i < key.size(); i += 4) {
        const auto part = RandomBytes4();
        std::memcpy(key.data() + i, part.data(), part.size());
    }
    const std::string host_header = port == 80 ? host : fmt::format("{}:{}", host, port);
    const std::string request = fmt::format("GET {} HTTP/1.1\r\n"
                                            "Host: {}\r\n"
                                            "Upgrade: websocket\r\n"
                                            "Connection: Upgrade\r\n"
                                            "Sec-WebSocket-Key: {}\r\n"
                                            "Sec-WebSocket-Version: 13\r\n"
                                            "\r\n",
                                            path, host_header, Base64(key.data(), key.size()));
    size_t sent = 0;
    while (sent < request.size()) {
        const int r = static_cast<int>(
            ::send(m_sock, request.data() + sent, static_cast<int>(request.size() - sent), 0));
        if (r <= 0) {
            return false;
        }
        sent += static_cast<size_t>(r);
    }

    // One byte at a time: the server's first frame may follow the headers in the same segment.
    std::string reply;
    while (!reply.ends_with("\r\n\r\n")) {
        u8 c = 0;
        if (reply.size() >= MaxHandshakeReply) {
            LOG_ERROR(ShadNet, "WebSocket: handshake reply from {} too long", host_header);
            return false;
        }
        if (!RecvRaw(&c, 1)) {
            LOG_ERROR(ShadNet, "WebSocket: no handshake reply from {}: {}", host_header,
                      m_recv_error);
            return false;
        }
        reply += static_cast<char>(c);
    }
    const std::string_view status{reply.data(), reply.find("\r\n")};
    if (!status.starts_with("HTTP/1.1 101")) {
        LOG_ERROR(ShadNet, "WebSocket: {} refused the upgrade: {}", host_header, status);
        return false;
    }
    return true;
}

bool WebSocketStream::SendFrame(u8 opcode, const u8* data, size_t n) {
    std::vector<u8> frame;
    frame.reserve(n + 14);
    frame.push_back(static_cast<u8>(0x80 | opcode));
    if (n < 126) {
        frame.push_back(static_cast<u8>(0x80 | n));
    } else if (n <= 0xffff) {
        frame.push_back(0x80 | 126);
        frame.push_back(static_cast<u8>(n >> 8));
        frame.push_back(static_cast<u8>(n));
    } else {
        frame.push_back(0x80 | 127);
        for (int shift = 56; shift >= 0; shift -= 8) {
            frame.push_back(static_cast<u8>(static_cast<u64>(n) >> shift));
        }
    }
    const auto mask = RandomBytes4();
    frame.insert(frame.end(), mask.begin(), mask.end());
    for (size_t i = 0; i < n; ++i) {
        frame.push_back(data[i] ^ mask[i & 3]);
    }

    std::lock_guard lock(m_mutex_send);
    size_t sent = 0;
    while (sent < frame.size()) {
        const int r =
            static_cast<int>(::send(m_sock, reinterpret_cast<const char*>(frame.data() + sent),
                                    static_cast<int>(frame.size() - sent), 0));
        if (r <= 0) {
            m_send_error = LastSocketError();
            return false;
        }
        sent += static_cast<size_t>(r);
    }
    return true;
}

bool WebSocketStream::SendBinary(const u8* data, size_t n) {
    return SendFrame(OpBinary, data, n);
}

bool WebSocketStream::SendPing() {
    return SendFrame(OpPing, nullptr, 0);
}

bool WebSocketStream::ReadFrame() {
    u8 head[2];
    if (!RecvRaw(head, sizeof(head))) {
        return false;
    }
    const u8 opcode = head[0] & 0x0f;
    const bool masked = (head[1] & 0x80) != 0;
    u64 len = head[1] & 0x7f;
    if (len == 126) {
        u8 ext[2];
        if (!RecvRaw(ext, sizeof(ext))) {
            return false;
        }
        len = (static_cast<u64>(ext[0]) << 8) | ext[1];
    } else if (len == 127) {
        u8 ext[8];
        if (!RecvRaw(ext, sizeof(ext))) {
            return false;
        }
        len = 0;
        for (const u8 b : ext) {
            len = (len << 8) | b;
        }
    }
    if (len > SHAD_MAX_PACKET_SIZE) {
        LOG_ERROR(ShadNet, "WebSocket: frame of {} bytes refused", len);
        m_recv_error = fmt::format("frame of {} bytes refused", len);
        return false;
    }
    u8 mask[4]{};
    if (masked && !RecvRaw(mask, sizeof(mask))) {
        return false;
    }
    std::vector<u8> body(static_cast<size_t>(len));
    if (!body.empty() && !RecvRaw(body.data(), body.size())) {
        return false;
    }
    if (masked) {
        for (size_t i = 0; i < body.size(); ++i) {
            body[i] ^= mask[i & 3];
        }
    }

    switch (opcode) {
    case OpContinuation:
    case OpBinary:
        if (m_payload_pos == m_payload.size()) {
            m_payload.clear();
            m_payload_pos = 0;
        }
        m_payload.insert(m_payload.end(), body.begin(), body.end());
        return true;
    case OpPing:
        if (!SendFrame(OpPong, body.data(), body.size())) {
            m_recv_error = fmt::format("pong not sent: {}", SendError());
            return false;
        }
        return true;
    case OpPong:
        return true;
    case OpClose:
        if (body.size() >= 2) {
            m_recv_error = fmt::format(
                "close frame from the server, code {} reason '{}'",
                (static_cast<u32>(body[0]) << 8) | body[1],
                std::string_view{reinterpret_cast<const char*>(body.data()) + 2, body.size() - 2});
        } else {
            m_recv_error = "close frame from the server without a code";
        }
        LOG_INFO(ShadNet, "WebSocket: {}", m_recv_error);
        return false;
    case OpText:
    default:
        LOG_ERROR(ShadNet, "WebSocket: unexpected frame type {:#x}", opcode);
        m_recv_error = fmt::format("unexpected frame type {:#x}", opcode);
        return false;
    }
}

bool WebSocketStream::Recv(u8* buf, u32 n) {
    u32 got = 0;
    while (got < n) {
        if (m_payload_pos == m_payload.size()) {
            if (!ReadFrame()) {
                return false;
            }
            continue;
        }
        const size_t take = std::min<size_t>(n - got, m_payload.size() - m_payload_pos);
        std::memcpy(buf + got, m_payload.data() + m_payload_pos, take);
        m_payload_pos += take;
        got += static_cast<u32>(take);
    }
    return true;
}

} // namespace ShadNet
