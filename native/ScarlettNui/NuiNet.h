// SPDX-License-Identifier: Apache-2.0
// Where the pages may connect to. The browser has no way out of its own: all that it asks for goes through this small
// proxy, which looks at the address behind each name and connects to that same address, never to the home of the player.
#pragma once

#include "NuiProtocol.h"

#include <iphlpapi.h>
#include <ws2tcpip.h>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

namespace scarlett::nui {

/// An address of 16 bytes. The ones of four go at the end, as IPv6 writes them: ::ffff:a.b.c.d.
using Ip = std::array<uint8_t, 16>;

inline bool IsV4(const Ip& ip) { return std::all_of(ip.begin(), ip.begin() + 10, [](uint8_t b) { return b == 0; }) && ip[10] == 0xFF && ip[11] == 0xFF; }
inline Ip V4(uint8_t a, uint8_t b, uint8_t c, uint8_t d) { return Ip{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, a, b, c, d}; }
inline Ip IpOf(const sockaddr* at) {
    Ip out{};
    if (at->sa_family == AF_INET6) std::memcpy(out.data(), &reinterpret_cast<const sockaddr_in6*>(at)->sin6_addr, 16);
    else { out = V4(0, 0, 0, 0); std::memcpy(out.data() + 12, &reinterpret_cast<const sockaddr_in*>(at)->sin_addr, 4); }
    return out;
}
/// Only numbers. All zeros when it is a name.
inline Ip IpOf(const std::string& text) {
    sockaddr_in v4{AF_INET};
    sockaddr_in6 v6{AF_INET6};
    if (inet_pton(AF_INET, text.c_str(), &v4.sin_addr) == 1) return IpOf(reinterpret_cast<sockaddr*>(&v4));
    return inet_pton(AF_INET6, text.c_str(), &v6.sin6_addr) == 1 ? IpOf(reinterpret_cast<sockaddr*>(&v6)) : Ip{};
}

struct Block { Ip at{}; int bits = 0; };  // the bits count from the beginning of the 16 bytes
inline bool Inside(const Ip& ip, const Block& b) {
    for (int i = 0; i < b.bits; i += 8) {
        const uint8_t mask = b.bits - i >= 8 ? 0xFF : uint8_t(0xFF << (8 - (b.bits - i)));
        if ((ip[size_t(i / 8)] ^ b.at[size_t(i / 8)]) & mask) return false;
    }
    return true;
}
inline bool IsNowhere(const Ip& ip) { return ip == Ip{} || ip == V4(0, 0, 0, 0); }
inline bool IsLoopback(const Ip& ip) { return Inside(ip, {V4(127, 0, 0, 0), 104}) || ip == IpOf("::1"); }

/// Whether it is of the internet, and not of a house, of a company or of no place.
inline bool IsPublic(const Ip& ip) {
    static const std::vector<Block> not4 = {
        {V4(0, 0, 0, 0), 104}, {V4(10, 0, 0, 0), 104}, {V4(100, 64, 0, 0), 106}, {V4(127, 0, 0, 0), 104}, {V4(169, 254, 0, 0), 112}, {V4(172, 16, 0, 0), 108},
        {V4(192, 0, 0, 0), 120}, {V4(192, 0, 2, 0), 120}, {V4(192, 88, 99, 0), 120}, {V4(192, 168, 0, 0), 112}, {V4(198, 18, 0, 0), 111},
        {V4(198, 51, 100, 0), 120}, {V4(203, 0, 113, 0), 120}, {V4(224, 0, 0, 0), 99}};
    // 2001::/23 and 2002::/16 carry another address inside, and nobody serves the web from there any more.
    static const std::vector<Block> not6 = {{IpOf("2001::"), 23}, {IpOf("2001:db8::"), 32}, {IpOf("2002::"), 16}, {IpOf("3fff::"), 20}};
    const auto in = [&](const std::vector<Block>& list) { return std::any_of(list.begin(), list.end(), [&](const Block& b) { return Inside(ip, b); }); };
    if (IsV4(ip)) return !in(not4);
    if (Inside(ip, {IpOf("64:ff9b::"), 96})) return IsPublic(V4(ip[12], ip[13], ip[14], ip[15]));  // how a network with only IPv6 reaches the old one
    return Inside(ip, {IpOf("2000::"), 3}) && !in(not6);
}

/// The networks where this PC is. The house of somebody with IPv6, and the programs that join PCs far away, use addresses of the internet.
struct Home {
    std::vector<Ip> own;
    std::vector<Block> near_;

    bool IsOwn(const Ip& ip) const { return IsLoopback(ip) || std::find(own.begin(), own.end(), ip) != own.end(); }
    bool Has(const Ip& ip) const { return IsOwn(ip) || std::any_of(near_.begin(), near_.end(), [&](const Block& b) { return Inside(ip, b); }); }

    void Add(const Ip& ip, int bits) {
        if (IsLoopback(ip)) return;
        own.push_back(ip);
        // A tunnel that says that the whole internet is beside it does not make it so.
        if (IsV4(ip)) { if (bits >= 8) near_.push_back({ip, 96 + bits}); }
        else if (bits >= 32) near_.push_back({ip, (std::min)(bits, 64)});
    }
    static Home Read() {
        Home out;
        std::vector<uint8_t> room(32 << 10);
        ULONG size = ULONG(room.size()), rc = ERROR_BUFFER_OVERFLOW;
        const ULONG what = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_FRIENDLY_NAME;
        for (int i = 0; i < 3 && rc == ERROR_BUFFER_OVERFLOW; ++i) {
            room.resize(size);
            rc = GetAdaptersAddresses(AF_UNSPEC, what, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(room.data()), &size);
        }
        if (rc != NO_ERROR) return out;
        for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(room.data()); a; a = a->Next)
            for (auto* u = a->FirstUnicastAddress; u; u = u->Next) out.Add(IpOf(u->Address.lpSockaddr), u->OnLinkPrefixLength);
        return out;
    }
};

/// What the player and the session allow.
struct Permit {
    bool guard = true;              // false: the player wants the pages to see the home too
    Ip server{};                    // the server where the player is, when it is known
    uint16_t port = 0;              // where it answers the web
    bool away = false;              // it is reached by the launcher: its address is of this PC, and the server is not here
    std::set<uint16_t> developing;  // pages that the resources have in this PC while somebody writes them: only if the server is here too

    bool May(const Ip& ip, uint16_t to, const Home& home) const {
        if (IsNowhere(ip)) return false;
        if (!guard || (IsPublic(ip) && !home.Has(ip))) return true;
        if (IsNowhere(server)) return false;
        const bool here = home.IsOwn(server) && home.IsOwn(ip);
        return ((here || ip == server) && port != 0 && to == port) || (here && !away && developing.count(to) != 0);
    }
};

/// A name that only means something at home. Not even asked for: asking is already shouting it in the network.
inline bool IsHomeName(const std::string& host) {
    const auto ends = [&](const char* with) { const size_t n = std::strlen(with); return host.size() >= n && host.compare(host.size() - n, n, with) == 0; };
    return host.find_first_of(".:") == std::string::npos || ends(".local") || ends(".localhost") || ends(".lan") || ends(".internal") || ends(".home.arpa");
}

class Proxy {
public:
    /// From its threads: where a page wanted to go, and whether it went.
    using Tell = std::function<void(const std::string& host, uint16_t port, bool let)>;
    static constexpr int kMost = 256;
    static constexpr DWORD kHeadMs = 15000, kDialMs = 8000, kLeaveMs = 30000;

    Proxy() = default;
    Proxy(const Proxy&) = delete;
    Proxy& operator=(const Proxy&) = delete;
    ~Proxy() { Stop(); }

    /// The browser has to be asked for with the same options while one of its processes is alive, and the port is one of them. So it is
    /// kept beside what the pages keep, and if another game of this PC has it open, that one answers for both.
    bool Start(const std::wstring& folder, Tell tell) {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return false;
        in_->tell = std::move(tell);
        CreateDirectoryW(folder.c_str(), nullptr);
        file_ = folder + L"\\network.port";
        return Keep();
    }
    /// Now and then: whoever had it may have ended.
    bool Keep() {
        if (listener_ != INVALID_SOCKET || file_.empty()) return port_ != 0;
        const HANDLE file = CreateFileW(file_.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            const HANDLE other = CreateFileW(file_.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (other == INVALID_HANDLE_VALUE) return port_ != 0;
            for (int i = 0; i < 10 && port_ == 0; ++i) { if ((port_ = Written(other)) == 0) Sleep(50); }
            CloseHandle(other);
            return port_ != 0;
        }
        const uint16_t before = port_ != 0 ? port_ : Written(file);
        for (int i = 0; i < 10 && before != 0 && !Listen(before); ++i) Sleep(50);  // its last connections may still be closing
        if (listener_ == INVALID_SOCKET && port_ == 0) Listen(0);
        if (listener_ == INVALID_SOCKET) { CloseHandle(file); return port_ != 0; }
        const std::string text = std::to_string(port_);
        DWORD done = 0;
        SetFilePointer(file, 0, nullptr, FILE_BEGIN);
        WriteFile(file, text.data(), DWORD(text.size()), &done, nullptr);
        SetEndOfFile(file);
        held_ = file;
        std::thread([in = in_, listener = listener_] {
            for (SOCKET c; (c = accept(listener, nullptr, nullptr)) != INVALID_SOCKET;) {
                SetHandleInformation(reinterpret_cast<HANDLE>(c), HANDLE_FLAG_INHERIT, 0);
                if (++in->live > kMost) { --in->live; closesocket(c); continue; }
                std::thread([in, c] { Serve(*in, c); closesocket(c); --in->live; }).detach();
            }
        }).detach();
        return true;
    }
    void Stop() {
        if (listener_ != INVALID_SOCKET) closesocket(listener_);
        if (held_) CloseHandle(held_);
        listener_ = INVALID_SOCKET;
        held_ = nullptr;
        std::lock_guard<std::mutex> lock(in_->mu);
        in_->tell = nullptr;
    }

    void Allow(Permit p) { std::lock_guard<std::mutex> lock(in_->mu); in_->permit = std::move(p); }
    uint16_t Port() const { return port_; }

    /// What the browser is told, so that there is no other way out: no name is looked for outside of here, and the calls between browsers,
    /// which go by UDP, may not either. Without a proxy the port is one where nobody answers: the pages are seen, and they have no internet.
    std::wstring Arguments() const {
        return L" --proxy-server=http://127.0.0.1:" + std::to_wstring(port_ != 0 ? port_ : 9) + L" --proxy-bypass-list=<-loopback>"
            L" --host-resolver-rules=\"MAP * ~NOTFOUND , EXCLUDE 127.0.0.1\" --webrtc-ip-handling-policy=disable_non_proxied_udp --disable-quic";
    }

private:
    struct Inner {
        std::mutex mu;
        Permit permit;
        Home home;
        uint64_t homeAt = 0;
        Tell tell;
        std::atomic<int> live{0};

        std::pair<Permit, Home> Now() {
            std::lock_guard<std::mutex> lock(mu);
            const uint64_t now = GetTickCount64();
            if (homeAt == 0 || now - homeAt > 10000) { home = Home::Read(); homeAt = now; }  // somebody may join another network while playing
            return {permit, home};
        }
        void Said(const std::string& host, uint16_t port, bool let) { std::lock_guard<std::mutex> lock(mu); if (tell) tell(host, port, let); }
    };

    static uint16_t Written(HANDLE file) {
        char text[8]{};
        DWORD done = 0;
        SetFilePointer(file, 0, nullptr, FILE_BEGIN);
        if (!ReadFile(file, text, sizeof(text) - 1, &done, nullptr)) return 0;
        const int port = std::atoi(text);
        return port > 1023 && port < 65536 ? uint16_t(port) : uint16_t(0);
    }
    bool Listen(uint16_t port) {
        const SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in at{};
        at.sin_family = AF_INET;
        at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        at.sin_port = htons(port);
        int size = sizeof(at);
        if (s == INVALID_SOCKET || bind(s, reinterpret_cast<sockaddr*>(&at), sizeof(at)) != 0 || listen(s, SOMAXCONN) != 0
            || getsockname(s, reinterpret_cast<sockaddr*>(&at), &size) != 0) { closesocket(s); return false; }
        SetHandleInformation(reinterpret_cast<HANDLE>(s), HANDLE_FLAG_INHERIT, 0);  // or the browser would keep the port after this process
        listener_ = s;
        port_ = ntohs(at.sin_port);
        return true;
    }

    static bool SendAll(SOCKET s, const std::string& data) {
        for (size_t at = 0; at < data.size();) {
            const int n = send(s, data.data() + at, int(data.size() - at), 0);
            if (n <= 0) return false;
            at += size_t(n);
        }
        return true;
    }
    static void Refuse(SOCKET c, const char* status) {
        SendAll(c, std::string("HTTP/1.1 ") + status + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        shutdown(c, SD_SEND);
    }

    /// "host:port", "[::1]:80" or only the host.
    static bool Split(const std::string& place, std::string& host, uint16_t& port) {
        std::string number;
        const size_t end = place.find(']'), colon = place.find(':', end == std::string::npos ? 0 : end);
        if (!place.empty() && place[0] == '[') { if (end == std::string::npos) return false; host = place.substr(1, end - 1); }
        else host = place.substr(0, colon);
        if (colon != std::string::npos) number = place.substr(colon + 1);
        for (char& c : host) if (c >= 'A' && c <= 'Z') c = char(c + 32);
        while (!host.empty() && host.back() == '.') host.pop_back();
        if (host.empty() || host.size() > 253 || number.size() > 5 || number.find_first_not_of("0123456789") != std::string::npos) return false;
        if (!number.empty()) { const int n = std::atoi(number.c_str()); if (n < 1 || n > 65535) return false; port = uint16_t(n); }
        return port != 0;
    }

    /// Goes to the first address of the name that is allowed. The name is looked for once: who changes its address in between gains nothing.
    static SOCKET Dial(Inner& in, const std::string& host, uint16_t port, const char*& why) {
        const auto [permit, home] = in.Now();
        const bool local = host == "localhost" || (host.size() > 10 && host.compare(host.size() - 10, 10, ".localhost") == 0);
        const bool may = !permit.guard || (!IsNowhere(permit.server) && (!IsPublic(permit.server) || home.Has(permit.server)));
        why = "403 Forbidden";
        if (host.compare(0, 8, "cfx-nui-") == 0 || (host.size() > 8 && host.compare(host.size() - 8, 8, ".invalid") == 0)) return INVALID_SOCKET;  // Chromium gets ready for the places of the pages, that only exist in this process
        if (IsHomeName(host) && !may) { in.Said(host, port, false); return INVALID_SOCKET; }
        addrinfo ask{};
        ask.ai_family = AF_UNSPEC;
        ask.ai_socktype = SOCK_STREAM;
        addrinfo* found = nullptr;
        if (getaddrinfo(local ? "localhost" : host.c_str(), std::to_string(port).c_str(), &ask, &found) != 0 || !found) { why = "502 Bad Gateway"; return INVALID_SOCKET; }
        const std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> hold(found, &freeaddrinfo);
        bool let = false, somewhere = false;
        SOCKET out = INVALID_SOCKET;
        for (const addrinfo* a = found; a && out == INVALID_SOCKET; a = a->ai_next) {
            if (a->ai_family != AF_INET && a->ai_family != AF_INET6) continue;
            const Ip ip = IpOf(a->ai_addr);
            somewhere = somewhere || !IsNowhere(ip);
            if (!permit.May(ip, port, home)) continue;
            let = true;
            out = Connect(a);
        }
        if (somewhere) in.Said(host, port, let);
        if (let || !somewhere) why = "502 Bad Gateway";
        return out;
    }
    static SOCKET Connect(const addrinfo* a) {
        const SOCKET s = socket(a->ai_family, SOCK_STREAM, 0);
        if (s == INVALID_SOCKET) return s;
        SetHandleInformation(reinterpret_cast<HANDLE>(s), HANDLE_FLAG_INHERIT, 0);
        u_long quick = 1;
        ioctlsocket(s, FIONBIO, &quick);
        if (connect(s, a->ai_addr, int(a->ai_addrlen)) != 0) {
            fd_set done, failed;
            FD_ZERO(&done);
            FD_ZERO(&failed);
            FD_SET(s, &done);
            FD_SET(s, &failed);
            const timeval wait{kDialMs / 1000, 0};
            if (WSAGetLastError() != WSAEWOULDBLOCK || select(0, nullptr, &done, &failed, &wait) <= 0 || !FD_ISSET(s, &done)) { closesocket(s); return INVALID_SOCKET; }
        }
        quick = 0;
        ioctlsocket(s, FIONBIO, &quick);
        return s;
    }

    static void Serve(Inner& in, SOCKET c) {
        const DWORD wait = kHeadMs;
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&wait), sizeof(wait));
        std::string head;
        size_t end = std::string::npos;
        while ((end = head.find("\r\n\r\n")) == std::string::npos) {
            char part[8192];
            const int n = recv(c, part, sizeof(part), 0);
            if (n <= 0 || head.size() > (64u << 10)) return;
            head.append(part, size_t(n));
        }
        const size_t line = head.find("\r\n"), a = head.find(' '), b = a == std::string::npos ? a : head.find(' ', a + 1);
        if (b == std::string::npos || b > line) { Refuse(c, "400 Bad Request"); return; }
        const std::string method = head.substr(0, a), target = head.substr(a + 1, b - a - 1);
        std::string host, place = target, path;
        uint16_t port = 0;
        const bool tunnel = method == "CONNECT";
        if (!tunnel) {
            if (target.compare(0, 7, "http://") != 0) { Refuse(c, "400 Bad Request"); return; }
            const size_t slash = target.find_first_of("/?", 7);
            place = target.substr(7, slash == std::string::npos ? slash : slash - 7);
            path = slash == std::string::npos ? "/" : target.substr(slash);
            if (path[0] == '?') path.insert(0, "/");
            port = 80;
        }
        if (!Split(place, host, port)) { Refuse(c, "400 Bad Request"); return; }
        const char* why = "";
        const SOCKET s = Dial(in, host, port, why);
        if (s == INVALID_SOCKET) { Refuse(c, why); return; }
        bool ok = true;
        if (tunnel) ok = SendAll(c, "HTTP/1.1 200 Connection established\r\n\r\n") && SendAll(s, head.substr(end + 4));
        else {
            // One question for each connection: the next one may be for another place, and each place is looked at.
            std::string out = method + " " + path + " HTTP/1.1\r\n";
            for (size_t at = line + 2; at < end + 2;) {
                const size_t stop = head.find("\r\n", at);
                std::string one = head.substr(at, stop - at), name = one.substr(0, one.find(':'));
                for (char& x : name) if (x >= 'A' && x <= 'Z') x = char(x + 32);
                if (name.compare(0, 6, "proxy-") != 0 && name != "connection" && name != "keep-alive") out += one + "\r\n";
                at = stop + 2;
            }
            ok = SendAll(s, out + "Connection: close\r\n\r\n" + head.substr(end + 4));
        }
        if (ok) Carry(c, s);
        closesocket(s);
    }

    /// Both ways at once, until both end.
    static void Carry(SOCKET c, SOCKET s) {
        struct Way { std::vector<char> room = std::vector<char>(32 << 10); int have = 0, sent = 0; bool ended = false; } ways[2];  // 0: from the page
        const SOCKET ends[2] = {c, s};
        for (const SOCKET e : ends) {
            u_long quick = 1;
            BOOL now = TRUE;
            ioctlsocket(e, FIONBIO, &quick);
            setsockopt(e, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&now), sizeof(now));
        }
        while (!ways[0].ended || !ways[1].ended) {
            WSAPOLLFD ask[2]{};
            for (int i = 0; i < 2; ++i) {
                if (ways[i].have > 0) ask[1 - i].events |= POLLWRNORM;
                else if (!ways[i].ended) ask[i].events |= POLLRDNORM;
            }
            for (int i = 0; i < 2; ++i) ask[i].fd = ask[i].events != 0 ? ends[i] : INVALID_SOCKET;  // or the one that already closed would wake it for ever
            if (WSAPoll(ask, 2, ways[0].ended || ways[1].ended ? int(kLeaveMs) : -1) <= 0) return;
            for (int i = 0; i < 2; ++i) {
                Way& w = ways[i];
                if (w.have == 0 && !w.ended && (ask[i].revents & (POLLRDNORM | POLLHUP | POLLERR))) {
                    const int n = recv(ends[i], w.room.data(), int(w.room.size()), 0);
                    if (n < 0 && WSAGetLastError() != WSAEWOULDBLOCK) return;
                    if (n == 0) { w.ended = true; shutdown(ends[1 - i], SD_SEND); }
                    if (n > 0) { w.have = n; w.sent = 0; }
                }
                if (w.have > 0) {
                    const int n = send(ends[1 - i], w.room.data() + w.sent, w.have - w.sent, 0);
                    if (n < 0 && WSAGetLastError() != WSAEWOULDBLOCK) return;
                    if (n > 0 && (w.sent += n) == w.have) w.have = 0;
                }
            }
        }
    }

    std::shared_ptr<Inner> in_ = std::make_shared<Inner>();
    std::wstring file_;
    HANDLE held_ = nullptr;
    SOCKET listener_ = INVALID_SOCKET;
    uint16_t port_ = 0;
};

}  // namespace scarlett::nui
