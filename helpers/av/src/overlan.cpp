#include "overlan.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <chrono>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#include "win/win.hpp"
#else
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

#include "json.hpp"
#include "util.hpp"

namespace overlan {

namespace {

#ifdef _WIN32
// Read and write data and attributes, and wait: all that the pipe grants to ordinary users.
// GENERIC_WRITE would ask for more and be refused.
constexpr DWORD kPipeAccess = 0x00100183;
#endif

int64_t test_every_ms()
{
    if (!testing()) return 0;
    const char* v = getenv("KREW_AV_TEST_OVERLAN_EVERY_MS");
    if (!v || !*v) return 0;
    return std::clamp<int64_t>(atoll(v), 50, 30000);
}

// One connection to the service. Reads and writes give up at the deadline.
class Stream {
  public:
    ~Stream() { close(); }
    bool open(const std::string& path);
    void close();
    bool write_all(const std::string& s, int64_t deadline_ms);
    // One line without its newline; false on timeout, end or a line over 1 MiB.
    bool read_line(std::string& line, int64_t deadline_ms);

  private:
#ifdef _WIN32
    HANDLE h_ = INVALID_HANDLE_VALUE;
    HANDLE ev_ = nullptr;
#else
    int fd_ = -1;
#endif
    std::string buf_;
};

#ifdef _WIN32

bool Stream::open(const std::string& path)
{
    close();
    std::wstring w = wide(path);
    for (int attempt = 0; attempt < 4; ++attempt) {
        h_ = CreateFileW(w.c_str(), kPipeAccess, 0, nullptr, OPEN_EXISTING,
                         FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (h_ != INVALID_HANDLE_VALUE) break;
        if (GetLastError() != ERROR_PIPE_BUSY) return false;
        Sleep(50);
    }
    if (h_ == INVALID_HANDLE_VALUE) return false;
    ev_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ev_) {
        close();
        return false;
    }
    return true;
}

void Stream::close()
{
    if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
    if (ev_) CloseHandle(ev_);
    h_ = INVALID_HANDLE_VALUE;
    ev_ = nullptr;
    buf_.clear();
}

bool Stream::write_all(const std::string& s, int64_t deadline_ms)
{
    for (size_t at = 0; at < s.size();) {
        OVERLAPPED ov{};
        ov.hEvent = ev_;
        ResetEvent(ev_);
        DWORD put = 0;
        BOOL ok = WriteFile(h_, s.data() + at, DWORD(std::min<size_t>(s.size() - at, 1 << 20)), &put, &ov);
        if (!ok && GetLastError() != ERROR_IO_PENDING) return false;
        if (!ok) {
            int64_t left = deadline_ms - now_ms();
            if (left <= 0 || WaitForSingleObject(ev_, DWORD(left)) != WAIT_OBJECT_0) {
                CancelIoEx(h_, &ov);
                DWORD ignored = 0;
                GetOverlappedResult(h_, &ov, &ignored, TRUE);
                return false;
            }
            if (!GetOverlappedResult(h_, &ov, &put, FALSE) || !put) return false;
        }
        at += put;
    }
    return true;
}

bool Stream::read_line(std::string& line, int64_t deadline_ms)
{
    for (;;) {
        size_t nl = buf_.find('\n');
        if (nl != std::string::npos) {
            line = buf_.substr(0, nl);
            buf_.erase(0, nl + 1);
            return true;
        }
        if (buf_.size() > (1u << 20)) return false;
        int64_t left = deadline_ms - now_ms();
        if (left <= 0) return false;
        char tmp[4096];
        OVERLAPPED ov{};
        ov.hEvent = ev_;
        ResetEvent(ev_);
        DWORD got = 0;
        BOOL ok = ReadFile(h_, tmp, sizeof tmp, &got, &ov);
        if (!ok && GetLastError() != ERROR_IO_PENDING) return false;
        if (!ok) {
            if (WaitForSingleObject(ev_, DWORD(left)) != WAIT_OBJECT_0) {
                CancelIoEx(h_, &ov);
                DWORD ignored = 0;
                GetOverlappedResult(h_, &ov, &ignored, TRUE);
                return false;
            }
            if (!GetOverlappedResult(h_, &ov, &got, FALSE)) return false;
        }
        if (!got) return false;
        buf_.append(tmp, got);
    }
}

#else

bool Stream::open(const std::string& path)
{
    close();
    if (path.empty() || path.size() >= sizeof(sockaddr_un::sun_path)) return false;
    fd_ = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd_ < 0) return false;
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    memcpy(a.sun_path, path.c_str(), path.size());
    int flags = fcntl(fd_, F_GETFL, 0);
    fcntl(fd_, F_SETFL, flags | O_NONBLOCK);
    if (connect(fd_, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
        if (errno != EINPROGRESS) {
            close();
            return false;
        }
        pollfd p{fd_, POLLOUT, 0};
        int error = 0;
        socklen_t len = sizeof error;
        if (poll(&p, 1, 1000) <= 0 || getsockopt(fd_, SOL_SOCKET, SO_ERROR, &error, &len) != 0 || error) {
            close();
            return false;
        }
    }
    return true;
}

void Stream::close()
{
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
    buf_.clear();
}

bool Stream::write_all(const std::string& s, int64_t deadline_ms)
{
    for (size_t at = 0; at < s.size();) {
        ssize_t n = send(fd_, s.data() + at, s.size() - at, MSG_NOSIGNAL);
        if (n > 0) {
            at += size_t(n);
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            int64_t left = deadline_ms - now_ms();
            if (left <= 0) return false;
            pollfd p{fd_, POLLOUT, 0};
            if (poll(&p, 1, int(std::min<int64_t>(left, 1000))) <= 0) continue;
            continue;
        }
        return false;
    }
    return true;
}

bool Stream::read_line(std::string& line, int64_t deadline_ms)
{
    for (;;) {
        size_t nl = buf_.find('\n');
        if (nl != std::string::npos) {
            line = buf_.substr(0, nl);
            buf_.erase(0, nl + 1);
            return true;
        }
        if (buf_.size() > (1u << 20)) return false;
        int64_t left = deadline_ms - now_ms();
        if (left <= 0) return false;
        pollfd p{fd_, POLLIN, 0};
        int r = poll(&p, 1, int(std::min<int64_t>(left, 1000)));
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) return false;
        if (r == 0) continue;
        char tmp[4096];
        ssize_t got = recv(fd_, tmp, sizeof tmp, 0);
        if (got < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (got <= 0) return false;
        buf_.append(tmp, size_t(got));
    }
}

#endif

bool ipv4(const std::string& s)
{
    if (s.empty() || s.size() > 15) return false;
    int parts = 0;
    for (size_t i = 0; i < s.size();) {
        int v = 0, digits = 0;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9' && digits < 3) {
            v = v * 10 + (s[i++] - '0');
            ++digits;
        }
        if (!digits || v > 255) return false;
        if (++parts > 4) return false;
        if (i == s.size()) break;
        if (s[i++] != '.') return false;
    }
    return parts == 4;
}

// An address inside a private network, written the usual way. What the pipe says decides where our
// socket is bound and where packets go, so nothing of the outside world and no "any" is taken from it.
bool overlay(const std::string& s)
{
    if (!ipv4(s)) return false;
    int a = 0, b = 0;
    if (sscanf(s.c_str(), "%d.%d", &a, &b) != 2) return false;
    if (testing() && a == 127) return true;
    return a == 10 || (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168) || (a == 100 && b >= 64 && b < 128);
}

bool parse_snapshot(const Json& r, Snapshot& out, std::string* why)
{
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return false;
    };
    if (r.kind != Json::Object) return fail("state is not an object");
    Snapshot s;
    s.service_version = r.str("service_version").substr(0, 64);
    s.status = r.str("status").substr(0, 32);
    s.network_name = r.str("network_name").substr(0, 128);
    auto& me = r["me"];
    if (me.kind == Json::Object) {
        s.has_self = true;
        s.self_id = uint32_t(std::clamp<double>(me.num("node_id", 0), 0, 4294967295.0));
        s.self_name = me.str("name").substr(0, 128);
        s.self_address = me.str("address");
        if (!overlay(s.self_address)) return fail("own address");
    }
    auto& ms = r["members"];
    if (ms.kind != Json::List || ms.list.size() > 4096) return fail("members");
    for (auto& m : ms.list) {
        if (m.kind != Json::Object) return fail("member");
        Member x;
        x.node_id = uint32_t(std::clamp<double>(m.num("node_id", 0), 0, 4294967295.0));
        x.name = m.str("name").substr(0, 128);
        x.address = m.str("address");
        if (!overlay(x.address)) return fail("member address");
        x.online = m.flag("online");
        auto& path = m["path"];
        if (path.kind == Json::String) {
            std::string p = path.text();
            if (p == "direct" || p == "relay" || p == "shortcut") x.path = p;
        }
        auto& q = m["quality"];
        if (q.kind == Json::Object) {
            if (q["rtt_ms"].kind == Json::Number) {
                x.has_rtt = true;
                x.rtt_ms = int(std::clamp<double>(q.num("rtt_ms"), 0, 60000));
            }
            if (q["loss_pct"].kind == Json::Number) {
                x.has_loss = true;
                x.loss_pct = int(std::clamp<double>(q.num("loss_pct"), 0, 100));
            }
            if (q["jitter_ms"].kind == Json::Number) {
                x.has_jitter = true;
                x.jitter_ms = int(std::clamp<double>(q.num("jitter_ms"), 0, 60000));
            }
        }
        s.members.push_back(std::move(x));
    }
    out = std::move(s);
    return true;
}

bool same(const Snapshot& a, const Snapshot& b)
{
    auto member = [](const Member& x, const Member& y) {
        return x.node_id == y.node_id && x.name == y.name && x.address == y.address && x.online == y.online && x.path == y.path
            && x.has_rtt == y.has_rtt && x.rtt_ms == y.rtt_ms && x.has_loss == y.has_loss && x.loss_pct == y.loss_pct
            && x.has_jitter == y.has_jitter && x.jitter_ms == y.jitter_ms;
    };
    if (a.status != b.status || a.service_version != b.service_version || a.network_name != b.network_name || a.has_self != b.has_self
        || a.self_id != b.self_id || a.self_name != b.self_name || a.self_address != b.self_address || a.members.size() != b.members.size())
        return false;
    for (size_t i = 0; i < a.members.size(); ++i)
        if (!member(a.members[i], b.members[i])) return false;
    return true;
}

} // namespace

const Member* Snapshot::at(const std::string& address) const
{
    for (auto& m : members)
        if (m.address == address) return &m;
    return nullptr;
}

const Member* Snapshot::by_id(uint32_t node_id) const
{
    for (auto& m : members)
        if (m.node_id == node_id) return &m;
    return nullptr;
}

std::string endpoint()
{
    if (testing()) {
        // Never the installed one: a test has no business with somebody's own network.
        const char* t = getenv("KREW_AV_TEST_OVERLAN");
        return t ? t : "";
    }
#ifdef _WIN32
    return "\\\\.\\pipe\\overlan-service";
#else
    return "/run/overlan/service.sock";
#endif
}

int64_t refresh_ms()
{
    int64_t t = test_every_ms();
    return t ? t : 5000;
}

int64_t retry_ms()
{
    int64_t t = test_every_ms();
    return t ? t : 30000;
}

bool read(Snapshot& out, std::string* why)
{
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return false;
    };
    Stream s;
    std::string where = endpoint();
    if (where.empty()) return fail("none in this test");
    if (!s.open(where)) return fail("no service");
    int64_t deadline = now_ms() + 1500;
    if (!s.write_all("{\"id\":1,\"command\":{\"type\":\"get_state\"}}\n", deadline)) return fail("could not ask");
    std::string line;
    if (!s.read_line(line, deadline)) return fail("no greeting");
    Json j;
    if (!Json::parse(line, j) || j.kind != Json::Object) return fail("greeting is not JSON");
    if (j.str("kind") != "hello") return fail("not a greeting");
    if (j.integer("version", -1, -1000, 1000) != 1) return fail("another version");
    for (int i = 0; i < 8; ++i) {
        if (!s.read_line(line, deadline)) return fail("no answer");
        Json m;
        if (!Json::parse(line, m) || m.kind != Json::Object) return fail("answer is not JSON");
        std::string kind = m.str("kind");
        if (kind == "event") continue;  // pushed state or chat: not kept, not shown
        if (kind != "response" || m.num("id", -1) != 1) return fail("unexpected message");
        auto& r = m["response"];
        if (r.kind != Json::Object || r.str("type") != "state") return fail("not the state");
        return parse_snapshot(r, out, why);
    }
    return fail("no state");
}

void Watch::start()
{
    std::lock_guard lock(m_);
    if (running_) return;
    stop_ = false;
    running_ = true;
    thread_ = std::thread([this] { loop(); });
}

void Watch::stop()
{
    {
        std::lock_guard lock(m_);
        if (!running_) return;
        stop_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
    std::lock_guard lock(m_);
    running_ = false;
}

void Watch::latest(Snapshot& out, uint64_t& generation) const
{
    std::lock_guard lock(m_);
    out = snap_;
    generation = generation_;
}

void Watch::renew(Snapshot& out, uint64_t& generation) const
{
    std::lock_guard lock(m_);
    if (generation == generation_) return;
    out = snap_;
    generation = generation_;
}

void Watch::loop()
{
    name_thread("av-overlan");
    std::unique_lock lock(m_);
    while (!stop_) {
        lock.unlock();
        Snapshot s;
        bool ok = read(s);
        lock.lock();
        Snapshot next = ok ? std::move(s) : Snapshot();
        if (!same(snap_, next)) {
            snap_ = std::move(next);
            ++generation_;
        }
        bool waiting_on_answer = ok && snap_.usable();
        cv_.wait_for(lock, std::chrono::milliseconds(waiting_on_answer ? refresh_ms() : retry_ms()), [&] { return stop_; });
    }
}

Watch& watch()
{
    static Watch w;
    return w;
}

} // namespace overlan
