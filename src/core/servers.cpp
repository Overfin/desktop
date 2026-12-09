#include "servers.h"

#include <algorithm>
#include <cctype>

#include "json.h"

namespace overfin {

namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) a++;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    return s.substr(a, b - a);
}

bool digits(const std::string &s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c); });
}

// ipv4 reads a dotted address of four numbers, each of up to three digits.
bool ipv4(const std::string &host, int (&b)[4]) {
    size_t start = 0;
    for (int k = 0; k < 4; k++) {
        size_t dot = host.find('.', start);
        if ((k < 3) != (dot != std::string::npos)) return false;
        std::string part = host.substr(start, k < 3 ? dot - start : std::string::npos);
        if (part.empty() || part.size() > 3 || !digits(part)) return false;
        b[k] = std::stoi(part);
        start = dot + 1;
    }
    return true;
}

// A name: labels of letters, digits and inner hyphens, the last not all
// digits (that would be an address).
bool hostname(const std::string &host) {
    if (host.empty() || host.size() > 253) return false;
    size_t start = 0;
    std::string last;
    while (true) {
        size_t dot = host.find('.', start);
        std::string label = host.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
        if (label.empty() || label.size() > 63) {
            // A name may end with a dot.
            if (label.empty() && dot == std::string::npos && start > 0) break;
            return false;
        }
        for (size_t i = 0; i < label.size(); i++) {
            unsigned char c = label[i];
            bool ok = std::isalnum(c) || (c == '-' && i > 0 && i + 1 < label.size());
            if (!ok) return false;
        }
        last = label;
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    return !digits(last);
}

bool ipv6_literal(const std::string &inner) {
    if (inner.empty() || inner.size() > 45) return false;
    int colons = 0;
    for (unsigned char c : inner) {
        if (c == ':') colons++;
        else if (!(std::isxdigit(c) || c == '.')) return false;
    }
    return colons >= 2;
}

int default_port(const std::string &scheme) {
    if (scheme == "https") return 443;
    if (scheme == "http") return 80;
    return -1;
}

} // namespace

bool ServerList::contains(const std::string &origin) const { return find(origin) != nullptr; }

const ServerEntry *ServerList::find(const std::string &origin) const {
    for (const auto &e : entries_) if (e.origin == origin) return &e;
    return nullptr;
}

ServerList ServerList::added(const ServerEntry &entry) const {
    std::vector<ServerEntry> next = entries_;
    auto it = std::find_if(next.begin(), next.end(), [&](const ServerEntry &e) { return e.origin == entry.origin; });
    if (it != next.end()) *it = entry;
    else next.push_back(entry);
    return ServerList(std::move(next));
}

ServerList ServerList::removed(const std::string &origin) const {
    std::vector<ServerEntry> next;
    for (const auto &e : entries_) if (e.origin != origin) next.push_back(e);
    return ServerList(std::move(next));
}

std::string ServerList::encode() const {
    json::Value servers = json::Value::array();
    for (const auto &e : entries_) {
        json::Value s = json::Value::object();
        s.set("origin", e.origin);
        s.set("name", e.name);
        servers.push(std::move(s));
    }
    json::Value root = json::Value::object();
    root.set("servers", std::move(servers));
    return root.dump();
}

ServerList ServerList::decode(const std::string *text) {
    if (text == nullptr) return {};
    auto root = json::parse(*text);
    if (!root || !root->get("servers").is_array()) return {};
    std::vector<ServerEntry> entries;
    for (const auto &s : root->get("servers").items()) {
        const auto &origin = s.get("origin");
        const auto &name = s.get("name");
        if (!origin.is_string() || !name.is_string()) return {};
        entries.push_back({origin.as_string(), name.as_string()});
    }
    return ServerList(std::move(entries));
}

std::optional<Url> parse_url(const std::string &text) {
    size_t sep = text.find("://");
    if (sep == std::string::npos || sep == 0) return std::nullopt;
    Url url;
    url.scheme = lower(text.substr(0, sep));
    for (unsigned char c : url.scheme) {
        if (!(std::isalnum(c) || c == '+' || c == '-' || c == '.')) return std::nullopt;
    }
    if (!std::isalpha(static_cast<unsigned char>(url.scheme[0]))) return std::nullopt;
    size_t start = sep + 3;
    size_t end = text.find_first_of("/?#", start);
    std::string authority = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
    url.path = end == std::string::npos ? "/" : text.substr(end);
    if (!url.path.empty() && url.path[0] != '/') url.path = "/" + url.path;
    for (unsigned char c : text) {
        if (c <= 0x20 || c == 0x7f) return std::nullopt;
    }
    // Who signs in is no part of the server's address.
    size_t at = authority.rfind('@');
    if (at != std::string::npos) authority = authority.substr(at + 1);
    std::string host, port;
    if (!authority.empty() && authority[0] == '[') {
        size_t close = authority.find(']');
        if (close == std::string::npos) return std::nullopt;
        host = lower(authority.substr(0, close + 1));
        std::string rest = authority.substr(close + 1);
        if (!rest.empty()) {
            if (rest[0] != ':') return std::nullopt;
            port = rest.substr(1);
        }
        if (!ipv6_literal(host.substr(1, host.size() - 2))) return std::nullopt;
    } else {
        size_t colon = authority.rfind(':');
        host = lower(authority.substr(0, colon));
        if (colon != std::string::npos) port = authority.substr(colon + 1);
        int b[4];
        if (!ipv4(host, b) && !hostname(host)) return std::nullopt;
        if (ipv4(host, b) && std::any_of(std::begin(b), std::end(b), [](int n) { return n > 255; })) {
            // Not an address, and a name can't be all numbers.
            return std::nullopt;
        }
        if (!host.empty() && host.back() == '.') host.pop_back();
    }
    if (host.empty()) return std::nullopt;
    if (!port.empty()) {
        if (!digits(port) || port.size() > 5) return std::nullopt;
        int p = std::stoi(port);
        if (p < 1 || p > 65535) return std::nullopt;
        url.port = p;
    } else if (authority.size() > 0 && authority.back() == ':') {
        // A colon with no port after it: as none.
        url.port = -1;
    }
    url.host = host;
    return url;
}

bool private_address(const std::string &host) {
    int b[4];
    if (ipv4(host, b)) {
        if (std::any_of(std::begin(b), std::end(b), [](int n) { return n > 255; })) return false;
        return b[0] == 10 || (b[0] == 172 && b[1] >= 16 && b[1] <= 31) || (b[0] == 192 && b[1] == 168) ||
               (b[0] == 100 && b[1] >= 64 && b[1] <= 127) || b[0] == 127;
    }
    // An IPv6 literal, as an origin writes it: [fd00::1].
    if (host.size() < 4 || host.front() != '[' || host.back() != ']') return false;
    std::string inner = host.substr(1, host.size() - 2);
    if (!ipv6_literal(inner)) return false;
    // ::1 however written: nothing but zeros before its last 1.
    std::size_t last = inner.rfind(':');
    std::string tail = inner.substr(last + 1);
    tail.erase(0, tail.find_first_not_of('0'));
    if (inner.find_first_not_of("0:") >= last && tail == "1") return true;
    std::string first = inner.substr(0, inner.find(':'));
    if (first.empty() || first.size() > 4) return false;
    int word = std::stoi(first, nullptr, 16);
    return (word & 0xfe00) == 0xfc00;
}

std::optional<std::string> origin_of(const std::string &typed) {
    std::string text = trim(typed);
    if (text.empty()) return std::nullopt;
    bool has_scheme = text.find("://") != std::string::npos;
    auto url = parse_url(has_scheme ? text : "https://" + text);
    if (!url) return std::nullopt;
    std::string scheme;
    if (url->scheme == "https") scheme = has_scheme || !private_address(url->host) ? "https" : "http";
    else if (url->scheme == "http" && private_address(url->host)) scheme = "http";
    else return std::nullopt;
    int port = url->port;
    // The scheme's own port is no port to write.
    if (port == default_port(url->scheme)) port = -1;
    std::string origin = scheme + "://" + url->host;
    if (port != -1) origin += ":" + std::to_string(port);
    return origin;
}

bool same_origin(const std::string &url_text, const std::string &origin) {
    auto url = parse_url(url_text);
    auto server = parse_url(origin);
    if (!url || !server) return false;
    int d = default_port(url->scheme);
    if (d == -1) return false;
    int port = url->port == -1 ? d : url->port;
    int server_port = server->port == -1 ? default_port(server->scheme) : server->port;
    return url->scheme == server->scheme && url->host == server->host && port == server_port;
}

std::optional<std::string> logo_address(const std::string &origin, const std::string &path) {
    if (path.size() >= 1 && path[0] == '/' && !(path.size() >= 2 && path[1] == '/')) return origin + path;
    return std::nullopt;
}

std::string shown_address(const std::string &origin) {
    const std::string https = "https://";
    return origin.rfind(https, 0) == 0 ? origin.substr(https.size()) : origin;
}

} // namespace overfin
