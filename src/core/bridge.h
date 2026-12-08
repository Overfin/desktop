// What the server's page says to the app, and the script that lets it: the
// page calls OverfinNative (the app's player, as on Android) and the app's
// full screen; the script passes each call on as one message, which
// Bridge::receive reads and hands to the app.
#pragma once

#include <functional>
#include <string>

namespace overfin {

// The name the page's messages come by (the web view's message handler).
inline constexpr const char *kBridgeName = "overfin";

// The CSS variable that tells a page the app's title bar's height.
inline constexpr const char *kTitlebarVariable = "--overfin-titlebar-height";

// The marker a site puts in its pages when its header makes room for the
// app's title bar: <meta name="overfin-titlebar">.
inline constexpr const char *kTitlebarMarker = "overfin-titlebar";

struct BridgeHooks {
    // The player (OverfinNative): load, play, pause, seek(ms), volume(0–1),
    // audioTrack(index), stop, metadata(json).
    std::function<void(const std::string &url, bool autoplay, long long start_ms)> load;
    std::function<void()> play;
    std::function<void()> pause;
    std::function<void(long long ms)> seek;
    std::function<void(double)> volume;
    std::function<void(int)> audio_track;
    std::function<void()> stop;
    std::function<void(const std::string &)> metadata;
    // The site's player shows or hides its controls (the title bar follows).
    std::function<void(bool shown)> controls;
    // The site asks for full screen, or leaves it.
    std::function<void(bool on)> fullscreen;
    // Back, from the page's keys (Backspace outside a text field).
    std::function<void()> back;
    // Whether the page's site makes room for the title bar (its marker).
    std::function<void(bool opted_in)> titlebar;
};

// receive reads one message ({"fn": name, "args": [...]}) and calls its
// hook; false when it's no message of the bridge's.
bool receive(const std::string &message, const BridgeHooks &hooks);

// page_script is the script put in the server's pages before their own.
std::string page_script();

// fullscreen_script tells the page it is in the app's full screen, or no more.
std::string fullscreen_script(bool on);

// report_script passes the player's report to the page's <overfin-video>.
std::string report_script(const std::string &report_json);

// titlebar_style is the style sheet giving the page the title bar's height.
std::string titlebar_style(int height);

} // namespace overfin
