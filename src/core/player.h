// The app's own player, libmpv. The site's player page stays the site's (its
// controls, subtitles and menus, drawn by the web view); the video plays
// here, drawn under the page. The page reaches it as OverfinNative, through
// the SDK's <overfin-video>, which stands in for <video>; the player tells
// the page what happens as a video element's events, in the same reports as
// Overfin for Android's (window.__overfinNative({ state, events })).
//
// All calls are made on one thread, the app's main one. libmpv's own threads
// only ask for it: wakeup (events to read: call process_events) and redraw
// (a new picture: call render).
#pragma once

#include <chrono>
#include <functional>
#include <string>
#include <vector>

struct mpv_handle;
struct mpv_render_context;
struct mpv_event;

namespace overfin {

// What plays, for the desktop's own media controls.
struct NowPlaying {
    bool playing = false;
    long long position_ms = 0;
    long long duration_ms = 0;
    std::string title;
    std::string artist;
    std::string album;
    std::string artwork;
};

// Metadata is the page's Media Session as the SDK passes it on.
struct Metadata {
    std::string title, artist, album, artwork;
    static Metadata parse(const std::string &json);
};

// canPlay's answer, as a browser's canPlayType: "probably" when every codec
// of the type is one libmpv's FFmpeg decodes, "maybe" for a container named
// without codecs, "" otherwise.
std::string can_play(const std::string &type);

// What can_play knows: the containers and playlists the player opens, and
// the codecs (a codecs string's first part) FFmpeg decodes. The page's
// script answers canPlay from the same lists.
const std::vector<std::string> &playable_containers();
const std::vector<std::string> &playlist_types();
const std::vector<std::string> &decoded_codecs();

class Player {
public:
    struct Hooks {
        // A report for the page: the JSON to pass to window.__overfinNative.
        std::function<void(const std::string &)> report;
        // What plays changed (nullptr: nothing plays any more).
        std::function<void(const NowPlaying *)> playing;
        // From libmpv's threads: events wait (call process_events on the main thread).
        std::function<void()> wakeup;
        // From libmpv's threads: a new picture waits (draw it on the main thread).
        std::function<void()> redraw;
        // A video started or stopped: the picture is shown or hidden.
        std::function<void(bool)> shown;
    };

    explicit Player(Hooks hooks);
    ~Player();
    Player(const Player &) = delete;
    Player &operator=(const Player &) = delete;

    // start makes libmpv's player; false when it can't.
    bool start();

    // The picture, through OpenGL: init_render once the layer's GL context
    // is current; display_type/display: the window system's display for
    // hardware decoding (MPV_RENDER_PARAM_WL_DISPLAY, …X11_DISPLAY, or 0).
    bool init_render(void *(*get_proc_address)(void *ctx, const char *name), void *ctx, int display_type, void *display);
    // render draws the current picture into the framebuffer, width × height
    // pixels; internal_format: the framebuffer's (GL_RGB10_A2…), 0 unknown.
    void render(int fbo, int width, int height, int internal_format = 0);
    void free_render();

    // What the screen shows, as the picture's own surface learns it: SDR
    // (libmpv maps HDR videos onto it, as without that surface), or HDR up to
    // peak_nits for a video's white at 203 nits (BT.2100 PQ: libmpv maps a
    // brighter video down to that peak, and an SDR one's white to 203).
    void output_sdr();
    void output_hdr(double peak_nits);

    // What the page asks (the bridge).
    void load(const std::string &url, bool autoplay, long long start_ms, const std::string &cookie);
    void play();
    void pause();
    void seek(long long ms);
    void volume(double v);
    void audio_track(int index);
    void stop();
    void metadata(const std::string &json);

    // command has the player do what the desktop's controls ask: play, pause,
    // toggle, seek (to ms), jump (ms ahead, or back when negative).
    void command(const std::string &what, long long ms);

    // process_events reads what libmpv says, and reports.
    void process_events();

    bool active() const { return loaded_; }
    long long position_ms() const { return time_ms_; }

private:
    void handle(const mpv_event &event);
    void report(std::initializer_list<const char *> events = {});
    void reset_state();

    Hooks hooks_;
    mpv_handle *mpv_ = nullptr;
    mpv_render_context *render_ = nullptr;

    // What the page was last told, and what it waits for.
    bool loaded_ = false;
    bool loaded_metadata_ = false;
    bool seeking_ = false;
    bool paused_ = true;
    bool ended_ = false;
    bool buffering_ = false;
    bool ready_ = false;
    int error_ = 0;
    long long time_ms_ = 0;
    long long duration_ms_ = 0;
    long long buffered_ms_ = 0;
    int width_ = 0;
    int height_ = 0;
    int audio_count_ = 0;
    int audio_on_ = -1;
    bool audio_codec_ = false;

    Metadata metadata_;
    std::chrono::steady_clock::time_point time_told_{};
    std::chrono::steady_clock::time_point controls_told_{};
};

} // namespace overfin
