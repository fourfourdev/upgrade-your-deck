#include "server.h"
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <thread>
#include "../util.h"
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#define CLOSE closesocket
typedef SOCKET Sock;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
#define CLOSE close
#define INVALID_SOCKET (-1)
typedef int Sock;
#endif

std::string json_field(const std::string& b, const std::string& key)
{
    size_t p = b.find("\"" + key + "\"");
    if (p == std::string::npos || (p = b.find(':', p)) == std::string::npos) return "";
    p = b.find_first_not_of(" \t\r\n", p + 1);
    if (p == std::string::npos) return "";
    if (b[p] == '"') { size_t e = b.find('"', p + 1); return e == std::string::npos ? "" : b.substr(p + 1, e - p - 1); }
    size_t e = b.find_first_of(",} \t\r\n", p);
    return b.substr(p, e == std::string::npos ? e : e - p);
}

std::string url_text(const std::string& s)
{
    auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; };
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        const int a = s[i] == '%' && i + 2 < s.size() ? hex(s[i + 1]) : -1, b = a >= 0 ? hex(s[i + 2]) : -1;
        if (b >= 0) { o += (char)(a << 4 | b); i += 2; } else o += s[i];
    }
    return o;
}

static bool put(Sock s, const std::string& d)
{
    for (size_t o = 0; o < d.size();) {
        int n = (int)send(s, d.data() + o, (int)std::min<size_t>(d.size() - o, 1 << 16), 0);
        if (n <= 0) return false;
        o += n;
    }
    return true;
}

static void answer(Sock s, std::shared_ptr<ServerHooks> h, const std::string& web, int port)
{
    std::string rq;
    char buf[4096];
    size_t he;
    while ((he = rq.find("\r\n\r\n")) == std::string::npos) {
        int n = (int)recv(s, buf, sizeof buf, 0);
        if (n <= 0 || rq.size() > 65536) { CLOSE(s); return; }
        rq.append(buf, n);
    }
    std::string low = rq.substr(0, he);
    for (auto& c : low) c = (char)tolower((unsigned char)c);
    size_t cl = low.find("content-length:"), len = cl == std::string::npos ? 0 : std::min<size_t>(1 << 20, strtoul(low.c_str() + cl + 15, nullptr, 10));
    // Nur Anfragen an diesen Rechner und von der eigenen Seite, damit keine fremde Webseite das Deck bedient
    size_t ho = low.find("\r\nhost:"), og = low.find("\r\norigin:");
    auto val = [&](size_t p, int skip) {
        const size_t e = low.find("\r\n", p + skip);
        std::string v = low.substr(p + skip, e == std::string::npos ? e : e - p - skip);
        while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
        return v.erase(0, std::min(v.size(), v.find_first_not_of(" \t")));      // die Zeile darf auch leer sein
    };
    std::string host = ho == std::string::npos ? "" : val(ho, 7), org = og == std::string::npos ? "" : val(og, 9);
    const std::string at = ":" + std::to_string(port);
    bool ok = host == "127.0.0.1" + at || host == "localhost" + at;       // ganz genau: localhost.example.com gehört jemand anderem
    if (!org.empty() && org != "http://" + host) ok = false;
    while (rq.size() < he + 4 + len) { int n = (int)recv(s, buf, sizeof buf, 0); if (n <= 0) break; rq.append(buf, n); }
    std::string body = rq.substr(he + 4), meth = rq.substr(0, rq.find(' '));
    size_t p0 = rq.find(' ') + 1;
    std::string path = rq.substr(p0, rq.find(' ', p0) - p0);
    path = path.substr(0, path.find('?'));
    HttpReply r;
    if (!ok) r = {403, "text/plain", "local only"};
    else if (path == "/events") {
        if (put(s, "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n"))
            while (put(s, "data: " + h->state() + "\n\n")) std::this_thread::sleep_for(std::chrono::milliseconds(15));
        CLOSE(s);
        return;
    } else if (meth == "POST") { h->post(path, body); r.body = "{}"; }
    else {
        r = h->get(path);
        if (r.code == 404 && path.find("..") == std::string::npos) {
            std::string f = path == "/" ? "/index.html" : path;
            Bytes b = slurp(upath(web + f));
            if (!b.empty()) {
                std::string e = f.substr(f.rfind('.') + 1);
                r = {200, e == "html" ? "text/html; charset=utf-8" : e == "css" ? "text/css; charset=utf-8" : e == "js" ? "text/javascript; charset=utf-8" : "application/octet-stream", std::string(b.begin(), b.end())};
            }
        }
    }
    put(s, "HTTP/1.1 " + std::to_string(r.code) + (r.code == 200 ? " OK" : " Fehler") + "\r\nContent-Type: " + r.type + "\r\nContent-Length: " + std::to_string(r.body.size()) + "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n" + r.body);
#ifdef _WIN32
    shutdown(s, SD_SEND);
#else
    shutdown(s, SHUT_WR);
#endif
    CLOSE(s);
}

static std::atomic<int> g_open{0};
static void serve(Sock s, std::shared_ptr<ServerHooks> h, std::string web, int port)
{
    // Eine kaputte Anfrage darf nie den ganzen Player beenden
    try { answer(s, std::move(h), web, port); } catch (const std::exception& e) { fprintf(stderr, "[server] %s\n", e.what()); CLOSE(s); } catch (...) { CLOSE(s); }
    g_open--;
}

bool server_start(int port, const std::string& web, ServerHooks hooks)
{
#ifdef _WIN32
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
#endif
    Sock l = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int one = 1;
#ifdef _WIN32
    setsockopt(l, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (char*)&one, sizeof one);
#else
    setsockopt(l, SOL_SOCKET, SO_REUSEADDR, (char*)&one, sizeof one);
#endif
    if (bind(l, (sockaddr*)&a, sizeof a) || listen(l, 32)) { CLOSE(l); return false; }
    auto h = std::make_shared<ServerHooks>(std::move(hooks));
    std::thread([l, h, web, port] {
        for (;;) {
            Sock s = accept(l, nullptr, nullptr);
            if (s == INVALID_SOCKET) { std::this_thread::sleep_for(std::chrono::milliseconds(50)); continue; }
            int on = 1;
            setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (char*)&on, sizeof on);
            if (g_open >= 200) { CLOSE(s); continue; }
            g_open++;
            try { std::thread(serve, s, h, web, port).detach(); } catch (...) { g_open--; CLOSE(s); }
        }
    }).detach();
    return true;
}
