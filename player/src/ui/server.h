// Kleiner Webserver für die beiden Monitore. Hört nur auf diesen Rechner (127.0.0.1).
#pragma once
#include <functional>
#include <string>

struct HttpReply { int code = 200; std::string type = "application/json", body; };
struct ServerHooks {
    std::function<HttpReply(const std::string& path)> get;
    std::function<void(const std::string& path, const std::string& body)> post;
    std::function<std::string()> state;         // für /events, rund 60-mal je Sekunde
};
bool server_start(int port, const std::string& web_dir, ServerHooks h);
std::string json_field(const std::string& body, const std::string& key);       // Wert eines flachen JSON-Objekts als Text
std::string url_text(const std::string& s);                                       // %C3%BC = ü, wie encodeURIComponent es schreibt
