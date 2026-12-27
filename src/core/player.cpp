#include "player.h"

#include <mpv/client.h>
#include <mpv/render_gl.h>

#include <algorithm>
#include <cctype>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <set>
#include <vector>

#include "json.h"

namespace overfin {

namespace {

using Clock = std::chrono::steady_clock;

// How often the page hears the time while playing, as a video's timeupdate.
constexpr auto kTick = std::chrono::milliseconds(250);
// How often the desktop's controls hear the place.
constexpr auto kToldEvery = std::chrono::milliseconds(2000);

enum Observed : uint64_t {
    kTimePos = 1,
    kDuration,
    kPause,
    kEofReached,
    kPausedForCache,
    kCacheTime,
    kWidth,
    kHeight,
    kTrackList,
    kAudioCodec,
};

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

// The page's codecs parameter as a list; nothing without one.
bool codecs_of(const std::string &type, std::vector<std::string> &out) {
    std::string t = lower(type);
    size_t at = t.find("codecs");
    if (at == std::string::npos) return false;
    size_t eq = t.find('=', at);
    if (eq == std::string::npos) return false;
    std::string value = t.substr(eq + 1);
    size_t semi = value.find(';');
    if (value.size() && trim(value)[0] == '"') {
        value = trim(value).substr(1);
        semi = value.find('"');
    }
    value = value.substr(0, semi);
    size_t start = 0;
    while (start <= value.size()) {
        size_t comma = value.find(',', start);
        std::string codec = trim(value.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
        if (!codec.empty()) out.push_back(codec);
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return true;
}

// What FFmpeg decodes, by the codecs strings' first part: every picture and
// sound Overfin's servers send as they are.
bool decodes(const std::string &codec) {
    static const std::set<std::string> known(decoded_codecs().begin(), decoded_codecs().end());
    std::string head = codec.substr(0, codec.find('.'));
    if (head.empty() && codec.size() > 1) head = codec; // ".mp3"
    return known.count(head) > 0 || known.count(codec) > 0;
}

std::string clip(std::string s, size_t most) {
    if (s.size() <= most) return s;
    s.resize(most);
    // Not half a UTF-8 character.
    while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80) s.pop_back();
    if (!s.empty() && (static_cast<unsigned char>(s.back()) & 0x80)) s.pop_back();
    return s;
}

// A media element's error codes: 2 network, 3 decoding, 4 not supported.
int error_code(int mpv_error) {
    switch (mpv_error) {
    case MPV_ERROR_UNKNOWN_FORMAT:
    case MPV_ERROR_NOTHING_TO_PLAY: return 4;
    case MPV_ERROR_VO_INIT_FAILED:
    case MPV_ERROR_AO_INIT_FAILED: return 3;
    default: return 2;
    }
}

} // namespace

Metadata Metadata::parse(const std::string &text) {
    auto v = json::parse(text);
    if (!v || !v->is_object()) return {};
    return {clip(v->get("title").string_or(""), 300), clip(v->get("artist").string_or(""), 300),
            clip(v->get("album").string_or(""), 300), clip(v->get("artwork").string_or(""), 2000)};
}

const std::vector<std::string> &playable_containers() {
    static const std::vector<std::string> list = {
        "video/mp4", "audio/mp4", "video/x-matroska", "video/matroska", "audio/x-matroska", "audio/matroska",
        "video/webm", "audio/webm", "video/mp2t", "audio/mpeg", "audio/flac", "audio/ogg", "video/ogg",
    };
    return list;
}

const std::vector<std::string> &playlist_types() {
    static const std::vector<std::string> list = {"application/vnd.apple.mpegurl", "application/x-mpegurl", "audio/mpegurl"};
    return list;
}

const std::vector<std::string> &decoded_codecs() {
    static const std::vector<std::string> list = {
        "avc1", "avc3", "hev1", "hvc1", "dvh1", "dvhe", "dva1", "dvav", "av01", "vp09", "vp9", "vp8", "vp08", "mp4v",
        "mp4a", "ac-3", "ec-3", "dtsc", "dtsh", "dtsl", "dtse", "dtsx", "mlpa", "opus", "flac", "mp3", ".mp3", "mp2",
        "vorbis", "alac", "theora",
    };
    return list;
}

std::string can_play(const std::string &type) {
    static const std::set<std::string> containers(playable_containers().begin(), playable_containers().end());
    static const std::set<std::string> playlists(playlist_types().begin(), playlist_types().end());
    std::string container = lower(trim(type.substr(0, type.find(';'))));
    std::vector<std::string> codecs;
    bool named = codecs_of(type, codecs);
    bool all = !codecs.empty() && std::all_of(codecs.begin(), codecs.end(), decodes);
    if (playlists.count(container)) return !named || all ? "probably" : "";
    if (!containers.count(container)) return "";
    if (!named) return "maybe";
    return all ? "probably" : "";
}

Player::Player(Hooks hooks) : hooks_(std::move(hooks)) {}

Player::~Player() {
    free_render();
    if (mpv_ != nullptr) mpv_terminate_destroy(mpv_);
}

bool Player::start() {
    // libmpv reads numbers the C way only (GTK sets the person's locale).
    std::setlocale(LC_NUMERIC, "C");
    mpv_ = mpv_create();
    if (mpv_ == nullptr) return false;
    // A player for the page, nothing of mpv's own: no window, keys, scripts,
    // subtitles (the page shows them) or settings files.
    const char *options[][2] = {
        {"vo", "libmpv"},
        {"hwdec", "auto-safe"},
        {"config", "no"},
        {"load-scripts", "no"},
        {"ytdl", "no"},
        {"input-default-bindings", "no"},
        {"input-vo-keyboard", "no"},
        {"osc", "no"},
        {"osd-level", "0"},
        {"sid", "no"},
        {"sub-auto", "no"},
        {"idle", "yes"},
        {"keep-open", "yes"},
        {"audio-client-name", "Overfin"},
        // A conversion just started takes a few seconds to make its next
        // segment: the server's answer is waited for.
        {"network-timeout", "30"},
        // What's read ahead, kept small: the computer's memory is the person's.
        {"demuxer-max-bytes", "64MiB"},
        {"demuxer-max-back-bytes", "16MiB"},
        {"cache", "yes"},
        // No waiting for a frame's time in the drawing: it's done on the
        // window's thread, and a wait there holds up the window (the page,
        // its controls' fades) and the next frames; the desktop shows each
        // frame at its next refresh.
        {"video-timing-offset", "0"},
    };
    for (auto &o : options) mpv_set_option_string(mpv_, o[0], o[1]);
    if (mpv_initialize(mpv_) < 0) {
        mpv_terminate_destroy(mpv_);
        mpv_ = nullptr;
        return false;
    }
    // libmpv's warnings and errors, on the app's error output.
    mpv_request_log_messages(mpv_, "warn");
    mpv_observe_property(mpv_, kTimePos, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, kDuration, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, kPause, "pause", MPV_FORMAT_FLAG);
    mpv_observe_property(mpv_, kEofReached, "eof-reached", MPV_FORMAT_FLAG);
    mpv_observe_property(mpv_, kPausedForCache, "paused-for-cache", MPV_FORMAT_FLAG);
    mpv_observe_property(mpv_, kCacheTime, "demuxer-cache-time", MPV_FORMAT_DOUBLE);
    mpv_observe_property(mpv_, kWidth, "dwidth", MPV_FORMAT_INT64);
    mpv_observe_property(mpv_, kHeight, "dheight", MPV_FORMAT_INT64);
    mpv_observe_property(mpv_, kTrackList, "track-list", MPV_FORMAT_NODE);
    mpv_observe_property(mpv_, kAudioCodec, "audio-codec-name", MPV_FORMAT_STRING);
    mpv_set_wakeup_callback(mpv_, [](void *self) {
        auto *p = static_cast<Player *>(self);
        if (p->hooks_.wakeup) p->hooks_.wakeup();
    }, this);
    return true;
}

bool Player::init_render(void *(*get_proc_address)(void *ctx, const char *name), void *ctx, int display_type, void *display) {
    if (mpv_ == nullptr || render_ != nullptr) return render_ != nullptr;
    mpv_opengl_init_params gl{get_proc_address, ctx};
    std::vector<mpv_render_param> params = {
        {MPV_RENDER_PARAM_API_TYPE, const_cast<char *>(MPV_RENDER_API_TYPE_OPENGL)},
        {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl},
    };
    if (display_type != 0 && display != nullptr) params.push_back({static_cast<mpv_render_param_type>(display_type), display});
    params.push_back({MPV_RENDER_PARAM_INVALID, nullptr});
    if (mpv_render_context_create(&render_, mpv_, params.data()) < 0) {
        render_ = nullptr;
        return false;
    }
    mpv_render_context_set_update_callback(render_, [](void *self) {
        auto *p = static_cast<Player *>(self);
        if (p->hooks_.redraw) p->hooks_.redraw();
    }, this);
    return true;
}

void Player::render(int fbo, int width, int height, int internal_format) {
    if (render_ == nullptr) return;
    mpv_render_context_update(render_);
    mpv_opengl_fbo target{fbo, width, height, internal_format};
    int flip = 1;
    int block = 0; // as video-timing-offset: no wait on the window's thread
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_OPENGL_FBO, &target},
        {MPV_RENDER_PARAM_FLIP_Y, &flip},
        {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };
    mpv_render_context_render(render_, params);
}

void Player::output_sdr() {
    if (mpv_ == nullptr) return;
    for (const char *name : {"target-trc", "target-prim", "target-peak"}) mpv_set_property_string(mpv_, name, "auto");
}

void Player::output_hdr(double peak_nits) {
    if (mpv_ == nullptr) return;
    char peak[32];
    std::snprintf(peak, sizeof peak, "%.0f", std::clamp(peak_nits, 10.0, 10000.0));
    mpv_set_property_string(mpv_, "target-trc", "pq");
    mpv_set_property_string(mpv_, "target-prim", "bt.2020");
    mpv_set_property_string(mpv_, "target-peak", peak);
}

void Player::free_render() {
    if (render_ == nullptr) return;
    mpv_render_context_free(render_);
    render_ = nullptr;
}

void Player::reset_state() {
    loaded_metadata_ = false;
    seeking_ = false;
    ended_ = false;
    buffering_ = false;
    ready_ = false;
    error_ = 0;
    time_ms_ = 0;
    duration_ms_ = 0;
    buffered_ms_ = 0;
    width_ = 0;
    height_ = 0;
    audio_count_ = 0;
    audio_on_ = -1;
    audio_codec_ = false;
    time_told_ = {};
    controls_told_ = {};
}

void Player::load(const std::string &url, bool autoplay, long long start_ms, const std::string &cookie) {
    if (mpv_ == nullptr) return;
    reset_state();
    loaded_ = true;
    paused_ = !autoplay;
    time_ms_ = std::max(0LL, start_ms);
    // The person's sign-in, for the server's own streams only (the caller checks).
    mpv_node header{};
    mpv_node_list list{};
    mpv_node item{};
    std::string field = "Cookie: " + cookie;
    item.format = MPV_FORMAT_STRING;
    item.u.string = const_cast<char *>(field.c_str());
    list.num = cookie.empty() ? 0 : 1;
    list.values = &item;
    header.format = MPV_FORMAT_NODE_ARRAY;
    header.u.list = &list;
    mpv_set_property(mpv_, "http-header-fields", MPV_FORMAT_NODE, &header);
    // Where it starts (a resumed film): loaded from there, not from 0 (a
    // conversion asked at 0, then at the place, restarts the server's twice).
    std::string start = start_ms > 0 ? "+" + std::to_string(start_ms / 1000.0) : "none";
    mpv_set_property_string(mpv_, "start", start.c_str());
    mpv_set_property_string(mpv_, "pause", autoplay ? "no" : "yes");
    const char *cmd[] = {"loadfile", url.c_str(), "replace", nullptr};
    mpv_command(mpv_, cmd);
    if (hooks_.shown) hooks_.shown(true);
    // A video that plays by itself says "play" first.
    if (autoplay) report({"play"});
}

void Player::play() {
    if (mpv_ == nullptr || !loaded_) return;
    // Played again after its end: from the start, as a video.
    if (ended_) {
        const char *cmd[] = {"seek", "0", "absolute", nullptr};
        mpv_command(mpv_, cmd);
        ended_ = false;
        seeking_ = true;
    }
    mpv_set_property_string(mpv_, "pause", "no");
}

void Player::pause() {
    if (mpv_ == nullptr || !loaded_) return;
    mpv_set_property_string(mpv_, "pause", "yes");
}

void Player::seek(long long ms) {
    if (mpv_ == nullptr || !loaded_) return;
    seeking_ = true;
    ended_ = false;
    std::string at = std::to_string(std::max(0LL, ms) / 1000.0);
    const char *cmd[] = {"seek", at.c_str(), "absolute", nullptr};
    mpv_command(mpv_, cmd);
}

void Player::volume(double v) {
    if (mpv_ == nullptr) return;
    double percent = std::clamp(v, 0.0, 1.0) * 100.0;
    mpv_set_property(mpv_, "volume", MPV_FORMAT_DOUBLE, &percent);
}

void Player::audio_track(int index) {
    if (mpv_ == nullptr || !loaded_) return;
    mpv_node tracks{};
    if (mpv_get_property(mpv_, "track-list", MPV_FORMAT_NODE, &tracks) < 0) return;
    int n = 0;
    long long id = -1;
    if (tracks.format == MPV_FORMAT_NODE_ARRAY) {
        for (int i = 0; i < tracks.u.list->num; i++) {
            const mpv_node &t = tracks.u.list->values[i];
            if (t.format != MPV_FORMAT_NODE_MAP) continue;
            std::string type;
            long long tid = -1;
            for (int k = 0; k < t.u.list->num; k++) {
                const char *key = t.u.list->keys[k];
                const mpv_node &v = t.u.list->values[k];
                if (std::string(key) == "type" && v.format == MPV_FORMAT_STRING) type = v.u.string;
                if (std::string(key) == "id" && v.format == MPV_FORMAT_INT64) tid = v.u.int64;
            }
            if (type != "audio") continue;
            if (n++ == index) id = tid;
        }
    }
    mpv_free_node_contents(&tracks);
    if (id < 0) return;
    mpv_set_property(mpv_, "aid", MPV_FORMAT_INT64, &id);
}

void Player::stop() {
    if (mpv_ == nullptr) return;
    bool was = loaded_;
    loaded_ = false;
    // How the picture went, on the app's error output: its colours, frames
    // dropped, shown late, shown at the wrong time.
    if (was) {
        auto prop = [this](const char *name) {
            char *v = mpv_get_property_string(mpv_, name);
            std::string out = v ? v : "-";
            mpv_free(v);
            return out;
        };
        std::fprintf(stderr, "overfin: colours %s %s (peak %s nits)\n", prop("video-params/gamma").c_str(),
                     prop("video-params/primaries").c_str(), prop("video-params/max-luma").c_str());
        int64_t dropped = 0, delayed = 0, mistimed = 0, decoder = 0;
        mpv_get_property(mpv_, "decoder-frame-drop-count", MPV_FORMAT_INT64, &decoder);
        mpv_get_property(mpv_, "frame-drop-count", MPV_FORMAT_INT64, &dropped);
        mpv_get_property(mpv_, "vo-delayed-frame-count", MPV_FORMAT_INT64, &delayed);
        mpv_get_property(mpv_, "mistimed-frame-count", MPV_FORMAT_INT64, &mistimed);
        std::fprintf(stderr, "overfin: frames dropped by the decoder %lld, by the output %lld, late %lld, mistimed %lld\n", static_cast<long long>(decoder), static_cast<long long>(dropped),
                     static_cast<long long>(delayed), static_cast<long long>(mistimed));
    }
    const char *cmd[] = {"stop", nullptr};
    mpv_command(mpv_, cmd);
    reset_state();
    paused_ = true;
    metadata_ = {};
    if (was) {
        if (hooks_.shown) hooks_.shown(false);
        if (hooks_.playing) hooks_.playing(nullptr);
    }
}

void Player::metadata(const std::string &json) {
    metadata_ = Metadata::parse(json);
    controls_told_ = {};
    report();
}

void Player::command(const std::string &what, long long ms) {
    if (!loaded_) return;
    if (what == "play") play();
    else if (what == "pause") pause();
    else if (what == "toggle") paused_ ? play() : pause();
    else if (what == "seek") seek(ms);
    else if (what == "jump") seek(std::max(0LL, time_ms_ + ms));
}

void Player::process_events() {
    if (mpv_ == nullptr) return;
    while (true) {
        mpv_event *event = mpv_wait_event(mpv_, 0);
        if (event == nullptr || event->event_id == MPV_EVENT_NONE) break;
        handle(*event);
    }
}

void Player::handle(const mpv_event &event) {
    switch (event.event_id) {
    case MPV_EVENT_LOG_MESSAGE: {
        auto *m = static_cast<mpv_event_log_message *>(event.data);
        std::fprintf(stderr, "mpv %s: [%s] %s", m->level, m->prefix, m->text);
        return;
    }
    case MPV_EVENT_FILE_LOADED:
        if (!loaded_) return;
        if (!loaded_metadata_) {
            loaded_metadata_ = true;
            report({"loadedmetadata", "durationchange", "loadeddata"});
        }
        return;
    case MPV_EVENT_PLAYBACK_RESTART: {
        if (!loaded_) return;
        // What plays and how, on the app's error output.
        {
            auto prop = [this](const char *name) {
                char *v = mpv_get_property_string(mpv_, name);
                std::string out = v ? v : "-";
                mpv_free(v);
                return out;
            };
            std::fprintf(stderr, "overfin: video %s %sx%s %s fps, decoding %s, screen %s Hz, audio %s\n", prop("current-tracks/video/codec").c_str(),
                         prop("video-params/w").c_str(), prop("video-params/h").c_str(), prop("container-fps").c_str(),
                         prop("hwdec-current").c_str(), prop("display-fps").c_str(), prop("current-tracks/audio/codec").c_str());
        }
        // The picture's size, read again: mpv tells it only when it changes, so a film loaded
        // over another of the same size would keep the zero that load() set.
        if (width_ == 0 || height_ == 0) {
            int64_t w = 0, h = 0;
            if (mpv_get_property(mpv_, "dwidth", MPV_FORMAT_INT64, &w) >= 0 && mpv_get_property(mpv_, "dheight", MPV_FORMAT_INT64, &h) >= 0 && w > 0 && h > 0) {
                width_ = static_cast<int>(w);
                height_ = static_cast<int>(h);
                report({"resize"});
            }
        }
        bool was_seeking = seeking_;
        seeking_ = false;
        ready_ = true;
        if (was_seeking) report({"seeked", "timeupdate", "canplay", "canplaythrough"});
        else report({"canplay", "canplaythrough"});
        if (!paused_ && !buffering_) report({"playing"});
        return;
    }
    case MPV_EVENT_END_FILE: {
        auto *end = static_cast<mpv_event_end_file *>(event.data);
        if (!loaded_ || end == nullptr) return;
        if (end->reason == MPV_END_FILE_REASON_ERROR) {
            error_ = error_code(end->error);
            report({"error"});
        }
        return;
    }
    case MPV_EVENT_PROPERTY_CHANGE: {
        auto *prop = static_cast<mpv_event_property *>(event.data);
        if (prop == nullptr) return;
        bool none = prop->format == MPV_FORMAT_NONE || prop->data == nullptr;
        switch (event.reply_userdata) {
        case kTimePos: {
            if (none || !loaded_) return;
            time_ms_ = static_cast<long long>(*static_cast<double *>(prop->data) * 1000.0);
            auto now = Clock::now();
            if (now - time_told_ >= kTick) {
                time_told_ = now;
                report({"timeupdate"});
            }
            return;
        }
        case kDuration: {
            if (!loaded_) return;
            long long d = none ? 0 : static_cast<long long>(*static_cast<double *>(prop->data) * 1000.0);
            if (d == duration_ms_) return;
            duration_ms_ = d;
            if (loaded_metadata_) report({"durationchange"});
            return;
        }
        case kPause: {
            if (none) return;
            bool p = *static_cast<int *>(prop->data) != 0;
            if (p == paused_ || !loaded_) {
                paused_ = p;
                return;
            }
            paused_ = p;
            if (p) report({"pause"});
            else if (ready_ && !buffering_ && !seeking_) report({"play", "playing"});
            else report({"play"});
            return;
        }
        case kEofReached: {
            if (none || !loaded_) return;
            bool eof = *static_cast<int *>(prop->data) != 0;
            if (!eof || ended_) return;
            ended_ = true;
            time_ms_ = std::max(time_ms_, duration_ms_);
            if (!paused_) {
                paused_ = true;
                report({"timeupdate", "pause", "ended"});
            } else {
                report({"timeupdate", "ended"});
            }
            return;
        }
        case kPausedForCache: {
            if (none || !loaded_) return;
            bool waiting = *static_cast<int *>(prop->data) != 0;
            if (waiting == buffering_) return;
            buffering_ = waiting;
            if (waiting) report({"waiting"});
            else if (!paused_) report({"canplay", "playing"});
            else report({"canplay"});
            return;
        }
        case kCacheTime:
            if (!none) buffered_ms_ = static_cast<long long>(*static_cast<double *>(prop->data) * 1000.0);
            return;
        case kWidth:
        case kHeight: {
            int v = none ? 0 : static_cast<int>(*static_cast<int64_t *>(prop->data));
            int &field = event.reply_userdata == kWidth ? width_ : height_;
            if (v == field) return;
            field = v;
            if (loaded_ && width_ > 0 && height_ > 0) report({"resize"});
            return;
        }
        case kTrackList: {
            if (none || prop->format != MPV_FORMAT_NODE) return;
            auto *node = static_cast<mpv_node *>(prop->data);
            int count = 0, on = -1;
            if (node->format == MPV_FORMAT_NODE_ARRAY) {
                for (int i = 0; i < node->u.list->num; i++) {
                    const mpv_node &t = node->u.list->values[i];
                    if (t.format != MPV_FORMAT_NODE_MAP) continue;
                    bool audio = false, selected = false;
                    for (int k = 0; k < t.u.list->num; k++) {
                        std::string key = t.u.list->keys[k];
                        const mpv_node &v = t.u.list->values[k];
                        if (key == "type" && v.format == MPV_FORMAT_STRING) audio = std::string(v.u.string) == "audio";
                        if (key == "selected" && v.format == MPV_FORMAT_FLAG) selected = v.u.flag != 0;
                    }
                    if (!audio) continue;
                    if (selected) on = count;
                    count++;
                }
            }
            if (count == audio_count_ && on == audio_on_) return;
            audio_count_ = count;
            audio_on_ = on;
            if (loaded_) report();
            return;
        }
        case kAudioCodec:
            audio_codec_ = !none && prop->format == MPV_FORMAT_STRING && *static_cast<char **>(prop->data) != nullptr &&
                           **static_cast<char **>(prop->data) != '\0';
            return;
        }
        return;
    }
    default: return;
    }
}

void Player::report(std::initializer_list<const char *> events) {
    if (!loaded_) return;
    json::Value state = json::Value::object();
    state.set("time", time_ms_);
    state.set("duration", duration_ms_);
    state.set("paused", paused_ || ended_);
    state.set("ended", ended_);
    state.set("ready", ready_ && !buffering_ ? 4 : (loaded_metadata_ ? 1 : 0));
    state.set("seeking", seeking_);
    state.set("width", width_);
    state.set("height", height_);
    state.set("buffered", std::max(buffered_ms_, 0LL));
    state.set("audio", audio_count_);
    state.set("audioOn", audio_on_);
    // The sound played so far, the page's check that there is sound
    // (webkitAudioDecodedByteCount): it grows while a sound track plays.
    state.set("decodedAudio", audio_codec_ && audio_on_ >= 0 ? time_ms_ + 1 : 0);
    state.set("error", error_);
    json::Value names = json::Value::array();
    bool only_time = true;
    for (const char *e : events) {
        names.push(e);
        if (std::string(e) != "timeupdate") only_time = false;
    }
    json::Value report = json::Value::object();
    report.set("state", std::move(state));
    report.set("events", std::move(names));
    if (hooks_.report) hooks_.report(report.dump());
    // The desktop's controls: on what changes, and the place every 2 s.
    auto now = Clock::now();
    if ((!only_time || now - controls_told_ >= kToldEvery) && hooks_.playing) {
        controls_told_ = now;
        NowPlaying np;
        np.playing = !paused_ && !ended_;
        np.position_ms = time_ms_;
        np.duration_ms = duration_ms_;
        np.title = metadata_.title;
        np.artist = metadata_.artist;
        np.album = metadata_.album;
        np.artwork = metadata_.artwork;
        hooks_.playing(&np);
    }
}

} // namespace overfin
