#include "http.h"

#include <libsoup/soup.h>

namespace overfin::http {

namespace {

SoupSession *session() {
    static SoupSession *s = [] {
        SoupSession *made = soup_session_new();
        soup_session_set_timeout(made, 10);
        soup_session_set_idle_timeout(made, 30);
        soup_session_set_user_agent(made, "Overfin for desktop");
        return made;
    }();
    return s;
}

struct Request {
    SoupMessage *message;
    GInputStream *stream = nullptr;
    size_t most;
    std::string body;
    std::function<void(Answer)> done;
    char buffer[16 * 1024];
};

void finish(Request *r, bool ok) {
    Answer a;
    if (ok) {
        a.status = static_cast<int>(soup_message_get_status(r->message));
        a.body = std::move(r->body);
    }
    auto done = std::move(r->done);
    if (r->stream) {
        g_input_stream_close(r->stream, nullptr, nullptr);
        g_object_unref(r->stream);
    }
    g_object_unref(r->message);
    delete r;
    if (done) done(std::move(a));
}

void read_more(Request *r);

void got(GObject *source, GAsyncResult *result, gpointer data) {
    auto *r = static_cast<Request *>(data);
    gssize n = g_input_stream_read_finish(G_INPUT_STREAM(source), result, nullptr);
    if (n < 0) return finish(r, false);
    if (n == 0) return finish(r, true);
    r->body.append(r->buffer, static_cast<size_t>(n));
    if (r->body.size() > r->most) return finish(r, false);
    read_more(r);
}

void read_more(Request *r) {
    g_input_stream_read_async(r->stream, r->buffer, sizeof r->buffer, G_PRIORITY_DEFAULT, nullptr, got, r);
}

void sent(GObject *source, GAsyncResult *result, gpointer data) {
    auto *r = static_cast<Request *>(data);
    r->stream = soup_session_send_finish(SOUP_SESSION(source), result, nullptr);
    if (r->stream == nullptr) return finish(r, false);
    read_more(r);
}

} // namespace

void get(const std::string &url, size_t most, std::function<void(Answer)> done) {
    SoupMessage *message = soup_message_new("GET", url.c_str());
    if (message == nullptr) {
        if (done) done({});
        return;
    }
    soup_message_headers_replace(soup_message_get_request_headers(message), "Accept", "application/json, image/*;q=0.9, */*;q=0.5");
    auto *r = new Request{message, nullptr, most, {}, std::move(done), {}};
    soup_session_send_async(session(), message, G_PRIORITY_DEFAULT, nullptr, sent, r);
}

} // namespace overfin::http
