// The shared core's tests: the address rules and the server list with the
// same cases as Overfin for Android's ServerTest and ServerListTest (and
// webOS's), and what the desktop adds. Run by ./nob test.
#include <cstdio>
#include <string>

#include "../src/core/bridge.h"
#include "../src/core/json.h"
#include "../src/core/player.h"
#include "../src/core/servers.h"
#include "../src/core/window_state.h"

using namespace overfin;

static int failures = 0;
static int checks = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        checks++;                                                                \
        if (!(cond)) {                                                           \
            failures++;                                                          \
            std::fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                        \
    } while (0)

static std::string origin(const std::string &typed) { return origin_of(typed).value_or("null"); }

static void what_people_type_becomes_an_origin() {
    CHECK(origin(" Example.org ") == "https://example.org");
    CHECK(origin("https://example.org/title/m1") == "https://example.org");
    CHECK(origin("example.org:8443") == "https://example.org:8443");
    CHECK(origin("https://someone@example.org/") == "https://example.org");
    CHECK(origin("https://example.org:443") == "https://example.org");
}

static void plain_http_only_for_a_private_address() {
    CHECK(origin("192.168.1.10") == "http://192.168.1.10");
    CHECK(origin("http://10.1.2.3:8090/films") == "http://10.1.2.3:8090");
    CHECK(origin("http://172.20.1.1") == "http://172.20.1.1");
    CHECK(origin("100.100.1.2") == "http://100.100.1.2");
    CHECK(origin("http://[fd12::1]:8080") == "http://[fd12::1]:8080");
    CHECK(origin("[fd12::1]") == "http://[fd12::1]");
    CHECK(origin("[2001:db8::1]") == "https://[2001:db8::1]");
    CHECK(origin("https://192.168.1.10") == "https://192.168.1.10");
    CHECK(origin("127.0.0.1:8080") == "http://127.0.0.1:8080");
    CHECK(origin("http://127.1.2.3") == "http://127.1.2.3");
    CHECK(origin("http://[::1]:8080") == "http://[::1]:8080");
    CHECK(origin("[0:0:0:0:0:0:0:1]") == "http://[0:0:0:0:0:0:0:1]");
    CHECK(origin("8.8.8.8") == "https://8.8.8.8");
    for (const char *no : {"http://8.8.8.8", "http://172.32.0.1", "http://100.128.0.1", "http://192.168.1.300", "http://localhost",
                           "http://[::2]", "http://[1::]", "http://[2001:db8::1]", "http://media.home.arpa", "http://10.0.0.1.example.org"}) {
        if (origin_of(no)) std::fprintf(stderr, "  accepted: %s\n", no);
        CHECK(!origin_of(no));
    }
}

static void only_https_addresses_are_accepted() {
    for (const char *no : {"", "http://example.org", "ftp://example.org", "exa mple.org", "example.org:99999", "example.org:0"}) {
        if (origin_of(no)) std::fprintf(stderr, "  accepted: %s\n", no);
        CHECK(!origin_of(no));
    }
}

static void same_origin_is_scheme_host_and_port() {
    CHECK(same_origin("https://example.org/play/1", "https://example.org"));
    CHECK(same_origin("https://example.org:443/x", "https://example.org"));
    CHECK(same_origin("http://192.168.1.10:8090/x", "http://192.168.1.10:8090"));
    CHECK(!same_origin("https://example.org.evil.test/", "https://example.org"));
    CHECK(!same_origin("http://example.org/", "https://example.org"));
    CHECK(!same_origin("https://example.org:8443/", "https://example.org"));
    CHECK(!same_origin("about:blank", "https://example.org"));
}

static void logos_only_by_path() {
    CHECK(logo_address("https://a.test", "/api/v1/branding/logo?v=1").value_or("") == "https://a.test/api/v1/branding/logo?v=1");
    CHECK(!logo_address("https://a.test", "https://elsewhere.test/logo.png"));
    CHECK(!logo_address("https://a.test", "//elsewhere.test/logo.png"));
    CHECK(!logo_address("https://a.test", ""));
}

static const ServerEntry a{"https://a.test", "A"};
static const ServerEntry b{"https://b.test", "B"};

static void adding_keeps_the_others() {
    CHECK(ServerList().added(a).added(b) == ServerList({a, b}));
}

static void adding_again_only_updates_the_name() {
    ServerList list = ServerList().added(a).added(b).added({a.origin, "New"});
    CHECK(list == ServerList({{a.origin, "New"}, b}));
}

static void removing_keeps_the_others() {
    CHECK(ServerList().added(a).added(b).removed(b.origin) == ServerList({a}));
}

static void the_list_survives_being_stored() {
    ServerList list = ServerList().added(a).added(b);
    std::string stored = list.encode();
    CHECK(ServerList::decode(&stored) == list);
    std::string empty = ServerList().encode();
    CHECK(ServerList::decode(&empty).empty());
}

static void what_cant_be_read_is_an_empty_list() {
    CHECK(ServerList::decode(nullptr).empty());
    std::string bad = "not json";
    CHECK(ServerList::decode(&bad).empty());
    std::string wrong = R"({"servers":[{"origin":1}]})";
    CHECK(ServerList::decode(&wrong).empty());
}

static void an_older_apps_last_used_is_ignored() {
    std::string old = R"({"servers":[{"origin":"https://a.test","name":"A"}],"last":"https://a.test"})";
    CHECK(ServerList::decode(&old) == ServerList({a}));
}

static void the_window_survives_being_stored() {
    WindowState s;
    s.width = 1000;
    s.height = 700;
    s.x = 20;
    s.y = 30;
    s.maximized = true;
    s.fullscreen = true;
    std::string stored = s.encode();
    CHECK(WindowState::decode(&stored) == s);
    std::string tiny = R"({"width":10,"height":20})";
    WindowState t = WindowState::decode(&tiny);
    CHECK(t.width == WindowState::kMinWidth && t.height == WindowState::kMinHeight);
    std::string bad = "[1,2]";
    CHECK(WindowState::decode(&bad) == WindowState());
}

static void json_reads_and_writes() {
    auto v = json::parse(R"({"a":[1,2.5,"xé\n"],"b":true,"c":null})");
    CHECK(v.has_value());
    CHECK(v->get("a").items().size() == 3);
    CHECK(v->get("a").items()[2].as_string() == "x\xc3\xa9\n");
    CHECK(v->get("b").as_bool());
    CHECK(v->get("c").is_null());
    CHECK(v->dump() == R"({"a":[1,2.5,"x)" "\xc3\xa9" R"(\n"],"b":true,"c":null})");
    CHECK(!json::parse("{\"a\":1,}"));
    CHECK(!json::parse("[1] 2"));
    CHECK(json::quote("</script>\xe2\x80\xa8") == "\"</script>\\u2028\"");
}

static void the_player_says_what_it_plays() {
    CHECK(can_play("video/mp4; codecs=\"avc1.640028, mp4a.40.2\"") == "probably");
    CHECK(can_play("video/x-matroska; codecs=\"hvc1.2.4.L153.B0,ec-3\"") == "probably");
    CHECK(can_play("video/mp4; codecs=\"xyz1\"").empty());
    CHECK(can_play("video/mp4") == "maybe");
    CHECK(can_play("application/vnd.apple.mpegurl") == "probably");
    CHECK(can_play("application/x-shockwave-flash").empty());
    Metadata m = Metadata::parse(R"({"title":"T","artist":"A","album":"B","artwork":"https://a.test/p.jpg"})");
    CHECK(m.title == "T" && m.artist == "A" && m.album == "B" && m.artwork == "https://a.test/p.jpg");
    CHECK(Metadata::parse("nope").title.empty());
}

static void the_bridge_reads_the_pages_messages() {
    std::string loaded;
    bool autoplay = false;
    long long start = -1, sought = -1;
    double vol = -1;
    int track = -1;
    bool controls = false, full = false, backed = false, marked = false, stopped = false;
    BridgeHooks hooks;
    hooks.load = [&](const std::string &url, bool ap, long long s) { loaded = url; autoplay = ap; start = s; };
    hooks.seek = [&](long long ms) { sought = ms; };
    hooks.volume = [&](double v) { vol = v; };
    hooks.audio_track = [&](int i) { track = i; };
    hooks.controls = [&](bool s) { controls = s; };
    hooks.fullscreen = [&](bool on) { full = on; };
    hooks.back = [&] { backed = true; };
    hooks.titlebar = [&](bool m) { marked = m; };
    hooks.stop = [&] { stopped = true; };
    CHECK(receive(R"({"fn":"load","args":["https://a.test/s.m3u8",true,1500.4]})", hooks));
    CHECK(loaded == "https://a.test/s.m3u8" && autoplay && start == 1500);
    CHECK(receive(R"({"fn":"seek","args":[-5]})", hooks) && sought == 0);
    CHECK(receive(R"({"fn":"volume","args":[0.5]})", hooks) && vol == 0.5);
    CHECK(receive(R"({"fn":"audioTrack","args":[2]})", hooks) && track == 2);
    CHECK(receive(R"({"fn":"controls","args":[true]})", hooks) && controls);
    CHECK(receive(R"({"fn":"fullscreen","args":[true]})", hooks) && full);
    CHECK(receive(R"({"fn":"back","args":[]})", hooks) && backed);
    CHECK(receive(R"({"fn":"titlebar","args":[true]})", hooks) && marked);
    CHECK(receive(R"({"fn":"stop"})", hooks) && stopped);
    CHECK(!receive(R"({"fn":"load","args":[1]})", hooks));
    CHECK(!receive(R"({"fn":"nothing"})", hooks));
    CHECK(!receive("not json", hooks));
    std::string script = page_script();
    CHECK(script.find("%") == std::string::npos || script.find("%NAME%") == std::string::npos);
    CHECK(script.find("messageHandlers.overfin") != std::string::npos);
    CHECK(script.find("\"avc1\"") != std::string::npos);
    CHECK(titlebar_style(40) == ":root { --overfin-titlebar-height: 40px; }");
}

int main() {
    what_people_type_becomes_an_origin();
    plain_http_only_for_a_private_address();
    only_https_addresses_are_accepted();
    same_origin_is_scheme_host_and_port();
    logos_only_by_path();
    adding_keeps_the_others();
    adding_again_only_updates_the_name();
    removing_keeps_the_others();
    the_list_survives_being_stored();
    what_cant_be_read_is_an_empty_list();
    an_older_apps_last_used_is_ignored();
    the_window_survives_being_stored();
    json_reads_and_writes();
    the_player_says_what_it_plays();
    the_bridge_reads_the_pages_messages();
    if (failures) {
        std::fprintf(stderr, "%d of %d checks failed\n", failures, checks);
        return 1;
    }
    std::printf("core: %d checks passed\n", checks);
    return 0;
}
