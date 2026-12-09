#include "bridge.h"

#include <cmath>

#include "json.h"
#include "player.h"

namespace overfin {

namespace {

// The page's side. OverfinNative's calls go to the app as messages; canPlay
// is answered here at once, as the SDK asks it (synchronously): what the
// app's player decodes is known before (can_play's lists, player.cpp).
//
// The site's full screen is the app's (OverfinFullscreen, as on Android): the
// web view's own would draw the element over everything, black, hiding the
// picture under the page. The page sees only the full screen it asked for:
// leaving it (its player closing) keeps the window's own, set by the user.
//
// Backspace outside a text field goes back, as the window's other ways do;
// Esc ends full screen. Both only when the page left the key alone.
// The site's marker says whether its header makes room for the title bar.
//
// OverfinApp.hdr() says which HDR ranges the app shows, as Android's app
// does (the SDK's app-hdr quirk): HDR10 and HLG, as the player maps them
// onto any screen itself. Dolby Vision is never named.
constexpr const char *kScript = R"JS((() => {
  if (window.OverfinNative) return;
  const handler = window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.%NAME%;
  if (!handler) return;
  const post = (fn, ...args) => { try { handler.postMessage(JSON.stringify({ fn, args })); } catch (e) { /* the app is gone */ } };
  const containers = new Set(%CONTAINERS%);
  const playlists = new Set(%PLAYLISTS%);
  const known = new Set(%CODECS%);
  const decodes = (codec) => { const head = codec.split('.')[0] || codec; return known.has(head) || known.has(codec); };
  const canPlay = (type) => {
    const t = String(type);
    const container = t.split(';')[0].trim().toLowerCase();
    const m = /codecs\s*=\s*"?([^";]*)"?/i.exec(t);
    const codecs = m ? m[1].split(',').map((c) => c.trim().toLowerCase()).filter((c) => c) : null;
    const all = !!codecs && codecs.length > 0 && codecs.every(decodes);
    if (playlists.has(container)) return !codecs || all ? 'probably' : '';
    if (!containers.has(container)) return '';
    if (!codecs) return 'maybe';
    return all ? 'probably' : '';
  };
  const native = {
    canPlay,
    load: (url, autoplay, startMs) => post('load', String(url), !!autoplay, Number(startMs) || 0),
    play: () => post('play'),
    pause: () => post('pause'),
    seek: (ms) => post('seek', Number(ms) || 0),
    volume: (v) => post('volume', Number(v) || 0),
    audioTrack: (index) => post('audioTrack', Number(index) | 0),
    stop: () => post('stop'),
    metadata: (json) => post('metadata', String(json)),
    controls: (shown) => post('controls', !!shown),
  };
  Object.defineProperty(window, 'OverfinNative', { value: Object.freeze(native), configurable: false, writable: false });
  Object.defineProperty(window, 'OverfinApp', { value: Object.freeze({ hdr: () => '["hdr10","hlg"]' }), configurable: false, writable: false });
  // on: the window is in full screen. asked: the page asked for it; kept: it already was, the user's own.
  let on = false, asked = false, kept = false;
  const shown = () => asked && on;
  const change = (f) => { const was = shown(); f(); if (shown() !== was) document.dispatchEvent(new Event('fullscreenchange')); };
  Object.defineProperty(Document.prototype, 'fullscreenElement', { configurable: true, get() { return shown() ? document.documentElement : null; } });
  Object.defineProperty(Document.prototype, 'fullscreenEnabled', { configurable: true, get() { return true; } });
  Element.prototype.requestFullscreen = function () {
    change(() => { if (!asked) { asked = true; kept = on; } });
    if (!on) post('fullscreen', true);
    return Promise.resolve();
  };
  Document.prototype.exitFullscreen = function () {
    if (!asked) return Promise.resolve();
    change(() => { asked = false; });
    if (!kept) post('fullscreen', false);
    return Promise.resolve();
  };
  // Only a window leaving full screen ends the page's: the app also says the state as a page loads.
  window.__appFullscreen = (v) => change(() => { if (on && !v) asked = false; on = v; });
  const editable = (el) => {
    for (let e = el; e; e = e.parentElement) {
      if (e.isContentEditable) return true;
      const tag = e.tagName;
      if (tag === 'TEXTAREA' || tag === 'SELECT') return true;
      if (tag === 'INPUT') return !['button', 'checkbox', 'radio', 'range', 'submit', 'reset', 'image', 'color', 'file'].includes((e.type || '').toLowerCase());
    }
    return false;
  };
  window.addEventListener('keydown', (e) => {
    if (e.defaultPrevented || e.altKey || e.ctrlKey || e.metaKey || e.shiftKey) return;
    if (e.key === 'Escape' && on) {
      e.preventDefault();
      post('fullscreen', false);
      return;
    }
    if (e.key !== 'Backspace') return;
    if (editable(e.target) || editable(document.activeElement)) return;
    e.preventDefault();
    post('back');
  });
  const marker = () => post('titlebar', !!document.querySelector('meta[name="%MARKER%"]'));
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', marker, { once: true });
  else marker();
})();)JS";

std::string replace_all(std::string s, const std::string &from, const std::string &to) {
    size_t at = 0;
    while ((at = s.find(from, at)) != std::string::npos) {
        s.replace(at, from.size(), to);
        at += to.size();
    }
    return s;
}

std::string js_list(const std::vector<std::string> &items) {
    json::Value list = json::Value::array();
    for (const auto &i : items) list.push(i);
    return list.dump();
}

const json::Value &arg(const json::Value &args, size_t i) {
    static const json::Value none;
    return i < args.items().size() ? args.items()[i] : none;
}

long long whole(const json::Value &v) {
    double d = v.as_number();
    if (!std::isfinite(d)) return 0;
    return static_cast<long long>(std::llround(d));
}

} // namespace

bool receive(const std::string &message, const BridgeHooks &hooks) {
    auto v = json::parse(message);
    if (!v || !v->is_object() || !v->get("fn").is_string()) return false;
    const std::string &fn = v->get("fn").as_string();
    const json::Value &args = v->get("args");
    auto call = [](const auto &hook, auto &&...a) {
        if (hook) hook(a...);
        return true;
    };
    if (fn == "load") {
        if (!arg(args, 0).is_string()) return false;
        return call(hooks.load, arg(args, 0).as_string(), arg(args, 1).as_bool(), std::max(0LL, whole(arg(args, 2))));
    }
    if (fn == "play") return call(hooks.play);
    if (fn == "pause") return call(hooks.pause);
    if (fn == "seek") return call(hooks.seek, std::max(0LL, whole(arg(args, 0))));
    if (fn == "volume") return call(hooks.volume, arg(args, 0).as_number());
    if (fn == "audioTrack") return call(hooks.audio_track, static_cast<int>(whole(arg(args, 0))));
    if (fn == "stop") return call(hooks.stop);
    if (fn == "metadata") return call(hooks.metadata, arg(args, 0).string_or("{}"));
    if (fn == "controls") return call(hooks.controls, arg(args, 0).as_bool());
    if (fn == "fullscreen") return call(hooks.fullscreen, arg(args, 0).as_bool());
    if (fn == "back") return call(hooks.back);
    if (fn == "titlebar") return call(hooks.titlebar, arg(args, 0).as_bool());
    return false;
}

std::string page_script() {
    std::string s = kScript;
    s = replace_all(s, "%NAME%", kBridgeName);
    s = replace_all(s, "%MARKER%", kTitlebarMarker);
    s = replace_all(s, "%CONTAINERS%", js_list(playable_containers()));
    s = replace_all(s, "%PLAYLISTS%", js_list(playlist_types()));
    s = replace_all(s, "%CODECS%", js_list(decoded_codecs()));
    return s;
}

std::string fullscreen_script(bool on) {
    return std::string("window.__appFullscreen && window.__appFullscreen(") + (on ? "true" : "false") + ");";
}

std::string report_script(const std::string &report_json) {
    return "window.__overfinNative && window.__overfinNative(" + report_json + ");";
}

std::string titlebar_style(int height) {
    return std::string(":root { ") + kTitlebarVariable + ": " + std::to_string(height) + "px; }";
}

} // namespace overfin
