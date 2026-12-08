// Asking a server, outside its pages: whether it's an Overfin one (its
// info), its branding and its logo. libsoup, one session for the app.
#pragma once

#include <functional>
#include <string>

namespace overfin::http {

struct Answer {
    // 0: no answer (unreachable, too slow, too large).
    int status = 0;
    std::string body;
};

// get asks for url, reading at most `most` bytes; done is called on the main
// thread. Answers beyond `most` bytes, or slower than 10 s, are none.
void get(const std::string &url, size_t most, std::function<void(Answer)> done);

} // namespace overfin::http
