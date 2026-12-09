// The servers the app knows, kept on this computer only, and what's said of
// their addresses: the same rules as Overfin for Android and for webOS.
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace overfin {

struct ServerEntry {
    std::string origin;
    std::string name;
    bool operator==(const ServerEntry &) const = default;
};

// The servers someone added, in the order added. (An older app stored the
// one last used too: decode ignores it.)
class ServerList {
public:
    ServerList() = default;
    explicit ServerList(std::vector<ServerEntry> entries) : entries_(std::move(entries)) {}

    const std::vector<ServerEntry> &entries() const { return entries_; }
    bool empty() const { return entries_.empty(); }
    bool contains(const std::string &origin) const;
    const ServerEntry *find(const std::string &origin) const;

    // added puts a server in the list, or updates its name.
    ServerList added(const ServerEntry &entry) const;
    ServerList removed(const std::string &origin) const;

    std::string encode() const;
    // decode reads what encode wrote; anything else is an empty list.
    static ServerList decode(const std::string *text);

    bool operator==(const ServerList &) const = default;

private:
    std::vector<ServerEntry> entries_;
};

// A URL's parts, as far as the app needs them.
struct Url {
    std::string scheme; // lowercase
    std::string host;   // lowercase; an IPv6 literal in brackets
    int port = -1;      // -1: none written
    std::string path;   // with its query, from the first '/'
};

// parse_url reads an absolute URL; nothing when it can't be one.
std::optional<Url> parse_url(const std::string &text);

// origin_of turns what someone typed into an origin, nothing when it can't
// be one: https, or plain http for a private address written as such (a
// server's gateway on the LAN, which has no HTTPS). Typed without a scheme, a
// private address is taken as http, anything else as https.
std::optional<std::string> origin_of(const std::string &typed);

// private_address tells whether host is an IP address of a private network,
// written as such: 10/8, 172.16/12, 192.168/16, 100.64/10 (the shared range
// VPNs use), unique-local IPv6 (fc00::/7), and the machine's own (127/8,
// ::1). A name is never one: what it
// stands for can't be checked here, nor stays the same.
bool private_address(const std::string &host);

// same_origin tells whether url is on the server at origin: the same scheme,
// host and port.
bool same_origin(const std::string &url, const std::string &origin);

// logo_address is the address of a logo the server names by its path,
// nothing for anything else.
std::optional<std::string> logo_address(const std::string &origin, const std::string &path);

// shown_address is an origin as the server list shows it: https left out.
std::string shown_address(const std::string &origin);

} // namespace overfin
