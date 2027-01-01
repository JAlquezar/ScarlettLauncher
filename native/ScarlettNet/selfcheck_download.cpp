// SPDX-License-Identifier: Apache-2.0
// The files of the resources, brought from a server of this same program that cuts, lies or is from before.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "HttpDownload.h"

#include <atomic>
#include <cstdio>
#include <functional>
#include <thread>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winhttp.lib")

using Bytes = std::vector<uint8_t>;

/// One answer for each connection: which piece was asked for, and what is sent before closing.
class TinyServer {
public:
    using Answer = std::function<std::string(int ask, size_t from, bool ranged)>;

    explicit TinyServer(Answer answer) : answer_(std::move(answer)) {
        listen_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in me{};
        me.sin_family = AF_INET;
        me.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int size = sizeof(me);
        ready_ = bind(listen_, reinterpret_cast<sockaddr*>(&me), size) == 0 && listen(listen_, 8) == 0 && getsockname(listen_, reinterpret_cast<sockaddr*>(&me), &size) == 0;
        port_ = ntohs(me.sin_port);
        thread_ = std::thread([this] { Serve(); });
    }
    ~TinyServer() {
        closesocket(listen_);
        thread_.join();
    }

    bool Ready() const { return ready_; }
    std::string Url() const { return "http://127.0.0.1:" + std::to_string(port_) + "/blob"; }
    int Asks() const { return asks_; }

private:
    void Serve() {
        for (;;) {
            const SOCKET s = accept(listen_, nullptr, nullptr);
            if (s == INVALID_SOCKET) return;
            std::string ask;
            char buffer[2048];
            while (ask.find("\r\n\r\n") == std::string::npos) {
                const int n = recv(s, buffer, sizeof(buffer), 0);
                if (n <= 0) break;
                ask.append(buffer, size_t(n));
            }
            const size_t at = ask.find("Range: bytes=");
            const std::string said = answer_(asks_++, at == std::string::npos ? 0 : strtoul(ask.c_str() + at + 13, nullptr, 10), at != std::string::npos);
            for (size_t sent = 0; sent < said.size();) {
                const int n = send(s, said.data() + sent, int(said.size() - sent), 0);
                if (n <= 0) break;
                sent += size_t(n);
            }
            shutdown(s, SD_SEND);
            while (recv(s, buffer, sizeof(buffer), 0) > 0) {}
            closesocket(s);
        }
    }

    Answer answer_;
    SOCKET listen_ = INVALID_SOCKET;
    bool ready_ = false;
    uint16_t port_ = 0;
    std::atomic<int> asks_{0};
    std::thread thread_;
};

static std::string Head(const char* status, size_t length, const std::string& more = {}) {
    return std::string("HTTP/1.1 ") + status + "\r\nContent-Length: " + std::to_string(length) + "\r\nConnection: close\r\n" + more + "\r\n";
}

static int g_failed = 0;
static void Check(const char* what, bool ok) {
    std::printf("%s %s\n", ok ? "OK  " : "FAIL", what);
    if (!ok) ++g_failed;
}

int main() {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 1;
    std::string file(300000, '\0');
    for (size_t i = 0; i < file.size(); ++i) file[i] = static_cast<char>((i * 7919) >> 5);
    const Bytes whole(file.begin(), file.end());

    const auto piece = [&](size_t from, size_t send) {
        const std::string range = "Content-Range: bytes " + std::to_string(from) + "-" + std::to_string(file.size() - 1) + "/" + std::to_string(file.size()) + "\r\n";
        return (from ? Head("206 Partial Content", file.size() - from, range) : Head("200 OK", file.size())) + file.substr(from, send);
    };
    const auto bring = [](const TinyServer& server, uint64_t max, Bytes& out) { return server.Ready() && scarlett::transport::HttpDownload(server.Url(), max, out); };
    Bytes out;
    {
        TinyServer server([&](int, size_t from, bool) { return piece(from, 80000); });
        Check("a download that is cut three times goes on from where it was", bring(server, 1 << 20, out) && out == whole && server.Asks() == 4);
    }
    {
        TinyServer server([&](int ask, size_t, bool) { return Head("200 OK", file.size()) + file.substr(0, ask == 0 ? 80000 : file.size()); });
        Check("a server from before, without pieces, gives it again", bring(server, 1 << 20, out) && out == whole && server.Asks() == 2);
    }
    {
        TinyServer server([&](int ask, size_t from, bool) { return ask == 0 ? piece(0, 80000) : piece(from + 1, file.size()); });
        Check("another piece than the one asked for is not glued", !bring(server, 1 << 20, out) && server.Asks() == 2);
    }
    {
        TinyServer server([&](int, size_t from, bool ranged) { return piece(from, ranged ? 0 : 80000); });
        Check("a server that gives nothing more is left", !bring(server, 1 << 20, out) && server.Asks() == 4);
    }
    {
        TinyServer server([&](int, size_t from, bool) { return piece(from, file.size()); });
        Check("a file over the limit is not brought", !bring(server, 1000, out) && server.Asks() == 1);
    }
    {
        TinyServer server([&](int, size_t, bool) { return Head("404 Not Found", 0); });
        Check("what is not there is asked for once", !bring(server, 1 << 20, out) && server.Asks() == 1);
    }
    WSACleanup();
    return g_failed;
}
