// A web server's answer, read as it comes (kz3_http.cpp): with a length, in chunks or up to the end of the connection.
#pragma once
#include "runtime.h"
#include <string>
#include <utility>
#include <vector>
struct HttpAnswer {
    enum State { head, counted, chunk, chunk_end, size_line, trailer, to_the_end, done, bad } state = head;
    int status = 0; s64 length = -1; std::vector<std::pair<std::string, std::string>> headers; std::string body; // length: as the server said, -1: it did not
    bool none = false;                                    // asked with HEAD: no body follows
    bool put(const char* d, size_t n);                    // false: this is no web server's answer
    bool end();                                           // the connection has ended. False: too early
    const std::string* header(const char* name) const;    // name in small letters
private:
    std::string raw; u64 left = 0;
};
