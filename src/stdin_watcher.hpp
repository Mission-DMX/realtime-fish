#pragma once

#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>

#include "lib/evpp.hpp"

class stdin_watcher : std::enable_shared_from_this<stdin_watcher>
{
public:
    typedef std::function<void(const std::string&)> input_callback;
private:
    ::ev::io e_stdin;
    input_callback icb;
    std::string line_buffer;

public:
    stdin_watcher(input_callback cb) : e_stdin{}, icb(cb), line_buffer{} {
        fcntl(0, F_SETFL, fcntl(0, F_GETFL) | O_NONBLOCK);
        e_stdin.set<stdin_watcher, &stdin_watcher::cb>(this);
        e_stdin.set(0, ::ev::READ);
        e_stdin.start();
    }
    ~stdin_watcher() {
        e_stdin.stop();
    }

private:
    void cb(::ev::io &w, int events) {
        (void)w;
        (void)events;
        char buf[256];
        bool got_eof = false;
        while (true) {
            const auto n = ::read(0, buf, sizeof(buf));
            if (n > 0) {
                this->line_buffer.append(buf, static_cast<size_t>(n));
                continue;
            }
            if (n == 0) {
                got_eof = true;
                break;
            }
            // n < 0
            if (errno == EINTR) {
                continue;
            }
            break;
        }

        size_t start = 0;
        while (true) {
            const auto nl = this->line_buffer.find('\n', start);
            if (nl == std::string::npos) {
                break;
            }
            std::string line = this->line_buffer.substr(start, nl - start);
            start = nl + 1;
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            const auto first = line.find_first_not_of(" \t");
            if (first == std::string::npos) {
                continue;
            }
            const auto last = line.find_last_not_of(" \t");
            line = line.substr(first, last - first + 1);
            this->icb(line);
        }
        if (start > 0) {
            this->line_buffer.erase(0, start);
        }

        if (got_eof) {
            this->icb(std::string{"stop"});
            this->e_stdin.stop();
        }
    }
};
