#include "direct.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <thread>

#include <sodium.h>

#include "json.hpp"
#include "util.hpp"
#include "video.hpp"

namespace direct {

namespace {

constexpr uint8_t kVersion = 1;
enum Type : uint8_t { kHello = 1 };

constexpr int64_t kHelloEveryMs = 2000;
constexpr int64_t kPeerExpireMs = 10000;
constexpr int64_t kReplyEveryMs = 400;

// Who the user said somebody is, shared by all stream calls in this helper:
// (Overlan member, Discord user id) -> what is known about it.
struct Who {
    bool known = false, ok = false, asked = false;
};
std::mutex g_who_m;
std::map<std::pair<uint32_t, std::string>, Who> g_who;

Who who_of(uint32_t member, const std::string& user)
{
    std::lock_guard lock(g_who_m);
    auto it = g_who.find({member, user});
    return it == g_who.end() ? Who{} : it->second;
}

// True when this pair was not asked before in this helper; marks it asked.
bool take_ask(uint32_t member, const std::string& user)
{
    std::lock_guard lock(g_who_m);
    auto& w = g_who[{member, user}];
    if (w.known || w.asked) return false;
    w.asked = true;
    return true;
}

// The hello key: BLAKE2b of what the call is, keyed with the DAVE epoch authenticator. Only members
// of the stream call's MLS group hold that authenticator; nobody else on the network can read a
// hello or make one. It does not protect against a member of the call itself, nor against Discord.
void hello_key(const std::array<uint8_t, 32>& auth, const std::string& scope, uint8_t out[32])
{
    std::string label = "krew-direct/hello/v1|" + scope;
    crypto_generichash(out, 32, reinterpret_cast<const uint8_t*>(label.data()), label.size(), auth.data(), auth.size());
}

std::array<uint8_t, 16> call_hash(const std::string& scope)
{
    std::array<uint8_t, 16> out{};
    crypto_generichash(out.data(), out.size(), reinterpret_cast<const uint8_t*>(scope.data()), scope.size(), nullptr, 0);
    return out;
}

uint8_t our_codecs()
{
    uint8_t c = 0;
    if (can_decode(Codec::H264)) c |= 1;
    if (can_decode(Codec::H265)) c |= 2;
    if (can_decode(Codec::AV1)) c |= 4;
    return c;
}

struct Hello {
    uint8_t codecs = 0;
    uint16_t max_w = 0, max_h = 0;
    uint8_t max_fps = 0;
    std::array<uint8_t, 16> hash{};
    std::string user;
};

bool decode_hello(const uint8_t* b, size_t n, Hello& h)
{
    // version, codecs, w, h, fps, flags, call hash, user length, user
    if (n < 1 + 1 + 2 + 2 + 1 + 1 + 16 + 2 || n > 256) return false;
    size_t i = 0;
    if (b[i++] != kVersion) return false;
    h.codecs = b[i++];
    h.max_w = uint16_t(b[i] | b[i + 1] << 8);
    i += 2;
    h.max_h = uint16_t(b[i] | b[i + 1] << 8);
    i += 2;
    h.max_fps = b[i++];
    ++i;  // flags
    memcpy(h.hash.data(), b + i, 16);
    i += 16;
    uint16_t ul = uint16_t(b[i] | b[i + 1] << 8);
    i += 2;
    if (ul == 0 || ul > 32 || n - i != ul) return false;
    h.user.assign(reinterpret_cast<const char*>(b + i), ul);
    for (char c : h.user)
        if (c < '0' || c > '9') return false;
    return true;
}

// One UDP socket for the whole helper, bound to our own Overlan address, and the thread that sends
// the hellos and listens for the answers. Only alive while some stream call is.
class Engine {
  public:
    static Engine& get()
    {
        static Engine e;
        return e;
    }
    void add(const std::shared_ptr<Direct>& d)
    {
        std::lock_guard lock(m_);
        all_.push_back(d);
        if (!thread_.joinable()) {
            stop_ = false;
            overlan::watch().start();
            thread_ = std::thread([this] { loop(); });
        }
        cv_.notify_all();
        wake_.ring();
    }
    void erase(Direct* d)
    {
        std::lock_guard lock(m_);
        std::erase_if(all_, [&](auto& p) { return p.get() == d; });
        cv_.notify_all();
        wake_.ring();
    }
    void wake()
    {
        cv_.notify_all();
        wake_.ring();
    }
    void stop()
    {
        {
            std::lock_guard lock(m_);
            stop_ = true;
        }
        cv_.notify_all();
        wake_.ring();
        std::thread t;
        {
            std::lock_guard lock(m_);
            t = std::move(thread_);
        }
        if (t.joinable()) t.join();
        if (sock_ != kNoSocket) close_socket(sock_);
        sock_ = kNoSocket;
        bound_ip_.clear();
    }

  private:
    void loop()
    {
        name_thread("av-direct");
        int64_t next_bind = 0;
        for (;;) {
            std::vector<std::shared_ptr<Direct>> all;
            {
                std::lock_guard lock(m_);
                if (stop_) break;
                all = all_;
            }
            if (all.empty()) {
                if (sock_ != kNoSocket) {
                    close_socket(sock_);
                    sock_ = kNoSocket;
                    bound_ip_.clear();
                }
                std::unique_lock lock(m_);
                cv_.wait(lock, [&] { return stop_ || !all_.empty(); });
                continue;
            }
            overlan::Snapshot snap = overlan::watch().latest();
            int64_t now = now_ms();
            if (!snap.usable()) {
                if (sock_ != kNoSocket) {
                    close_socket(sock_);
                    sock_ = kNoSocket;
                    bound_ip_.clear();
                }
            }
            else if (sock_ == kNoSocket || bound_ip_ != snap.self_address) {
                if (now >= next_bind) {
                    if (sock_ != kNoSocket) close_socket(sock_);
                    sock_ = open_udp_bound(snap.self_address, kPort);
                    bound_ip_ = sock_ != kNoSocket ? snap.self_address : "";
                    next_bind = now + 2000;
                    say("direct: listen on %s:%d: %s", snap.self_address.c_str(), kPort, sock_ != kNoSocket ? "ok" : "failed");
                }
            }
            auto send = [this](const std::string& ip, int port, const void* data, size_t size) {
                return sock_ != kNoSocket && send_to(sock_, ip, port, data, size);
            };
            if (sock_ != kNoSocket) {
                uint8_t b[2048];
                for (int i = 0; i < 256; ++i) {
                    std::string ip;
                    int port = 0;
                    long n = recv_from(sock_, b, sizeof b, ip, port);
                    if (n < 0) break;
                    if (n < 4 || b[0] != 'K' || b[1] != 'D' || b[3] != kVersion) continue;
                    for (auto& d : all) {
                        if (b[2] == kHello) d->on_hello(b, size_t(n), ip, port, snap, now_ms(), send);
                        else d->on_packet(b, size_t(n), ip, port, snap, now_ms(), send);
                    }
                }
            }
            for (auto& d : all) d->tick(now_ms(), snap, send);
            Poll p[2] = {{sock_, kPollIn, 0}, {wake_.fd(), kPollIn, 0}};
            int n = poll_sockets(p, 2, 10);
            if (n > 0 && p[1].revents) wake_.clear();
        }
    }

    std::mutex m_;
    std::condition_variable cv_;
    std::vector<std::shared_ptr<Direct>> all_;
    std::thread thread_;
    Wake wake_;
    bool stop_ = false;
    SocketId sock_ = kNoSocket;
    std::string bound_ip_;
};

} // namespace

Direct::Direct(std::string call, bool own, std::string channel, std::string user, std::string server, Sink sink)
  : call_(std::move(call)), scope_(channel + "/" + server), own_(own), channel_(std::move(channel)), user_(std::move(user)),
    server_(std::move(server)), sink_(std::move(sink))
{
}

Direct::~Direct() { Engine::get().erase(this); }

void Direct::start() { Engine::get().add(shared_from_this()); }

void Direct::set(View v)
{
    std::lock_guard lock(m_);
    if (!v.keys.empty()) {
        auto k = v.keys.front();
        if (keys_.empty() || keys_.front() != k) {
            keys_.insert(keys_.begin(), k);
            if (keys_.size() > 2) keys_.resize(2);
        }
    }
    view_ = std::move(v);
}

Bytes Direct::make_hello_locked() const
{
    if (keys_.empty() || user_.size() > 32) return {};
    uint8_t key[32];
    hello_key(keys_.front(), scope_, key);
    auto h = call_hash(scope_);
    // version, codecs, w, h, fps, flags, call hash, user length, user
    uint8_t body[64];
    size_t n = 0;
    auto put16le = [&](uint16_t v) {
        body[n++] = uint8_t(v);
        body[n++] = uint8_t(v >> 8);
    };
    body[n++] = kVersion;
    body[n++] = our_codecs();
    put16le(3840);
    put16le(2160);
    body[n++] = 60;
    body[n++] = 0;
    memcpy(body + n, h.data(), 16);
    n += 16;
    put16le(uint16_t(user_.size()));
    memcpy(body + n, user_.data(), user_.size());
    n += user_.size();
    Bytes out(28 + n + 16);
    out[0] = 'K';
    out[1] = 'D';
    out[2] = kHello;
    out[3] = kVersion;
    randombytes_buf(out.data() + 4, 24);
    unsigned long long clen = 0;
    crypto_aead_xchacha20poly1305_ietf_encrypt(out.data() + 28, &clen, body, n, out.data(), 4, nullptr, out.data() + 4, key);
    out.resize(28 + size_t(clen));
    sodium_memzero(key, sizeof key);
    return out;
}

void Direct::on_hello(const uint8_t* p, size_t n, const std::string& ip, int, const overlan::Snapshot& snap, int64_t now, const Send& send)
{
    // version, codecs, w, h, fps, flags, call hash, user length, user
    constexpr size_t kLeastBody = 1 + 1 + 2 + 2 + 1 + 1 + 16 + 2 + 1;
    if (n < 28 + kLeastBody + 16 || n > 28 + 256 + 16) return;
    const overlan::Member* member = snap.at(ip);
    if (!member || member->node_id == snap.self_id || !member->online) return;
    Hello h;
    bool opened = false;
    {
        std::lock_guard lock(m_);
        if (!view_.up || keys_.empty()) return;
        auto want = call_hash(scope_);
        for (auto& auth : keys_) {
            uint8_t key[32];
            hello_key(auth, scope_, key);
            Bytes body(n - 28);
            unsigned long long mlen = 0;
            int r = crypto_aead_xchacha20poly1305_ietf_decrypt(body.data(), &mlen, nullptr, p + 28, n - 28, p, 4, p + 4, key);
            sodium_memzero(key, sizeof key);
            if (r != 0) continue;
            if (!decode_hello(body.data(), size_t(mlen), h)) continue;
            if (h.hash != want || h.user == user_) continue;
            opened = true;
            break;
        }
    }
    if (!opened) return;
    bool fresh = false, reply = false;
    {
        std::lock_guard lock(m_);
        auto& peer = peers_[member->node_id];
        if (peer.member == 0 || peer.user != h.user) {
            peer = Peer{};
            peer.member = member->node_id;
            peer.user = h.user;
            peer.first_at = now;
            fresh = true;
        }
        peer.name = member->name;
        peer.address = member->address;
        peer.codecs = h.codecs;
        peer.max_w = h.max_w;
        peer.max_h = h.max_h;
        peer.max_fps = h.max_fps;
        peer.heard_at = now;
        reply = fresh || now - peer.sent_at >= kReplyEveryMs;
    }
    if (fresh) say("direct: %s hears %s as user %s", call_.c_str(), member->name.c_str(), h.user.c_str());
    if (reply) {
        // Answer so the other side hears us too, at most a few times a second.
        Bytes b;
        {
            std::lock_guard lock(m_);
            if (view_.up && !keys_.empty()) b = make_hello_locked();
            if (auto it = peers_.find(member->node_id); it != peers_.end()) it->second.sent_at = now;
        }
        if (!b.empty()) send(ip, kPort, b.data(), b.size());
    }
}

void Direct::on_packet(const uint8_t*, size_t, const std::string&, int, const overlan::Snapshot&, int64_t, const Send&) {}

void Direct::emit_ask(const Peer& p)
{
    emit(Obj().s("on", "direct_ask").s("id", call_).i("member", p.member).s("overlan", p.name).s("user", p.user).done());
}

void Direct::emit_status_locked(const overlan::Snapshot& snap)
{
    std::string peers = "[";
    bool first = true;
    for (auto& [id, p] : peers_) {
        if (!first) peers += ",";
        first = false;
        const overlan::Member* m = snap.at(p.address);
        peers += Obj().i("member", p.member).s("name", p.name).s("user", p.user).b("ok", p.ok)
                     .s("path", m ? m->path : "").i("rtt", m && m->has_rtt ? m->rtt_ms : -1).i("loss", m && m->has_loss ? m->loss_pct : -1)
                     .done();
    }
    peers += "]";
    std::string line = Obj().s("on", "direct").s("id", call_).b("overlan", snap.usable()).b("secure", view_.up).b("sharing", view_.sharing)
                           .raw("peers", peers).done();
    if (line != last_status_) {
        last_status_ = line;
        emit(line);
    }
}

void Direct::tick(int64_t now, const overlan::Snapshot& snap, const Send& send)
{
    std::vector<Peer> asks;
    Bytes hello;
    std::vector<std::string> targets;
    {
        std::lock_guard lock(m_);
        // Peers that have been silent for too long are gone.
        for (auto it = peers_.begin(); it != peers_.end();) {
            if (now - it->second.heard_at > kPeerExpireMs) it = peers_.erase(it);
            else ++it;
        }
        for (auto& [id, p] : peers_) {
            Who w = who_of(p.member, p.user);
            if (w.known) p.ok = w.ok;
            else if (!p.asked && take_ask(p.member, p.user)) {
                p.asked = true;
                asks.push_back(p);
            }
        }
        if (view_.up && !keys_.empty() && snap.usable()) {
            if (now >= next_hello_) {
                hello = make_hello_locked();
                next_hello_ = now + kHelloEveryMs;
                for (auto& m : snap.members) {
                    if (!m.online || m.address == snap.self_address || m.node_id == snap.self_id) continue;
                    targets.push_back(m.address);
                    if (auto it = peers_.find(m.node_id); it != peers_.end()) it->second.sent_at = now;
                }
            }
        }
        emit_status_locked(snap);
    }
    for (auto& p : asks) emit_ask(p);
    if (!hello.empty())
        for (auto& a : targets) send(a, kPort, hello.data(), hello.size());
}

void seed_known(const Json& list)
{
    if (list.kind != Json::List) return;
    std::lock_guard lock(g_who_m);
    for (auto& e : list.list) {
        if (e.kind != Json::Object) continue;
        uint32_t member = uint32_t(std::clamp<double>(e.num("member", 0), 0, 4294967295.0));
        std::string user = e.str("user");
        if (!member || user.empty()) continue;
        g_who[{member, user}] = {true, e.flag("ok"), true};
    }
}

void confirm(const std::string&, uint32_t member, const std::string& user, bool ok)
{
    {
        std::lock_guard lock(g_who_m);
        g_who[{member, user}] = {true, ok, true};
    }
    Engine::get().wake();
}

void shutdown() { Engine::get().stop(); }

} // namespace direct
