#include "util.hpp"

#include <algorithm>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

#include <poll.h>
#include <pthread.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include "json.hpp"

int64_t now_us()
{
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

static bool env(const char* name)
{
    const char* v = getenv(name);
    return v && *v && strcmp(v, "0") != 0;
}

bool logging()
{
    static const bool on = env("BLUDCORD_AV_LOG");
    return on;
}

bool testing()
{
    static const bool on = env("BLUDCORD_AV_TEST");
    return on;
}

void say(const char* format, ...)
{
    if (!logging()) return;
    char line[600];
    int64_t t = now_ms();
    int n = snprintf(line, sizeof line, "[%lld.%03lld] ", (long long)(t / 1000 % 100000), (long long)(t % 1000));
    va_list args;
    va_start(args, format);
    n += vsnprintf(line + n, sizeof line - size_t(n) - 1, format, args);
    va_end(args);
    n = std::min(n, int(sizeof line) - 2);
    line[n] = '\n';
    if (write(2, line, size_t(n) + 1) < 0) {}
}

namespace {
std::mutex out_mutex;
std::condition_variable out_signal;
std::deque<std::string> out_lines;
size_t out_size = 0;
bool out_done = false, out_idle = true;
std::thread out_thread;

void out_loop()
{
    name_thread("av-out");
    std::unique_lock lock(out_mutex);
    for (;;) {
        out_idle = out_lines.empty();
        if (out_idle) out_signal.notify_all();
        out_signal.wait(lock, [] { return !out_lines.empty() || out_done; });
        if (out_lines.empty()) return;
        std::string all;
        while (!out_lines.empty() && all.size() < 60000) {
            all += out_lines.front();
            out_lines.pop_front();
        }
        out_size -= all.size();
        out_idle = false;
        lock.unlock();
        for (size_t at = 0; at < all.size();) {
            ssize_t n = write(1, all.data() + at, all.size() - at);
            if (n > 0) at += size_t(n);
            else if (errno == EAGAIN) {
                pollfd p{1, POLLOUT, 0};
                poll(&p, 1, 1000);
            }
            else if (errno != EINTR) break;  // the parent is gone; stdin tells the main thread the same
        }
        lock.lock();
    }
}
} // namespace

void emit_start() { out_thread = std::thread(out_loop); }

void emit(const std::string& line)
{
    std::lock_guard lock(out_mutex);
    if (out_size > 4 << 20) return;  // a parent that stopped reading must not cost us memory
    out_lines.push_back(line + "\n");
    out_size += line.size() + 1;
    out_signal.notify_all();
}

void emit_finish()
{
    std::unique_lock lock(out_mutex);
    out_done = true;
    out_signal.notify_all();
    out_signal.wait_for(lock, std::chrono::milliseconds(500), [] { return out_idle && out_lines.empty(); });
    if (out_thread.joinable()) out_thread.detach();
}

void trouble(const std::string& text)
{
    say("trouble: %s", text.c_str());
    emit(Obj().s("on", "trouble").s("text", text).done());
}

std::string base64(const uint8_t* d, size_t n)
{
    static const char* abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = uint32_t(d[i]) << 16 | (i + 1 < n ? uint32_t(d[i + 1]) << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
        out += abc[v >> 18];
        out += abc[v >> 12 & 63];
        out += i + 1 < n ? abc[v >> 6 & 63] : '=';
        out += i + 2 < n ? abc[v & 63] : '=';
    }
    return out;
}

void name_thread(const char* name) { pthread_setname_np(pthread_self(), name); }

float slider(double percent)
{
    if (percent <= 0) return 0;
    if (percent <= 100) return float(percent * percent / 10000);
    return float(percent / 100);
}

Wake::Wake() : fd_(eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)) {}
Wake::~Wake() { close(fd_); }
void Wake::ring() const
{
    uint64_t one = 1;
    if (write(fd_, &one, sizeof one) < 0) {}
}
void Wake::clear() const
{
    uint64_t n;
    if (read(fd_, &n, sizeof n) < 0) {}
}

Wake& main_wake()
{
    static Wake w;
    return w;
}
