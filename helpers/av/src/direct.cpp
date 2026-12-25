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
constexpr int64_t kOldKeyMs = 10000;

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

// The hello key: BLAKE2b of which call it is, keyed with the DAVE epoch authenticator. Only members of
// the stream call's MLS group hold that authenticator, and it changes whenever somebody joins or
// leaves. So a member of the network who is not in the call can neither read a hello nor make one,
// and Discord's servers, which never see the authenticator, cannot either. It does not protect
// against somebody who is in the call and claims to be another who is: that is what the question
// "says to be NAME, is that right?" is for.
void hello_key(const std::array<uint8_t, 32>& auth, const std::string& scope, uint8_t out[32])
{
    std::string label = "krew-direct/hello/v1|" + scope;
    crypto_generichash(out, 32, reinterpret_cast<const uint8_t*>(label.data()), label.size(), auth.data(), auth.size());
}

uint8_t our_codecs()
{
    uint8_t c = 0;
    if (can_decode(Codec::H264)) c |= 1;
    if (can_decode(Codec::H265)) c |= 2;
    if (can_decode(Codec::AV1)) c |= 4;
    return c;
}

// What is inside a hello, always of one size so that its length says nothing:
// codecs, w, h, fps, flags, from, to, length of the user id, the user id filled up.
// `from` and `to` are Overlan member numbers. Without them, a member who is not in the call could
// send on a hello they were sent, and be taken for the one who made it.
constexpr size_t kUserRoom = 20;
constexpr size_t kHelloBody = 1 + 2 + 2 + 1 + 1 + 4 + 4 + 1 + kUserRoom;
constexpr size_t kHelloSize = 4 + 24 + kHelloBody + 16;  // head, nonce, body, tag

struct Hello {
    uint8_t codecs = 0, max_fps = 0, flags = 0;
    int max_w = 0, max_h = 0;
    uint32_t from = 0, to = 0;
    std::string user;
};

bool write_hello(const Hello& h, uint8_t b[kHelloBody])
{
    if (h.user.empty() || h.user.size() > kUserRoom) return false;
    memset(b, 0, kHelloBody);
    b[0] = h.codecs;
    put16(b + 1, uint16_t(h.max_w));
    put16(b + 3, uint16_t(h.max_h));
    b[5] = h.max_fps;
    b[6] = h.flags;
    put32(b + 7, h.from);
    put32(b + 11, h.to);
    b[15] = uint8_t(h.user.size());
    memcpy(b + 16, h.user.data(), h.user.size());
    return true;
}

bool read_hello(const uint8_t b[kHelloBody], Hello& h)
{
    h.codecs = b[0];
    h.max_w = be16(b + 1);
    h.max_h = be16(b + 3);
    h.max_fps = b[5];
    h.flags = b[6];
    h.from = be32(b + 7);
    h.to = be32(b + 11);
    if (!b[15] || b[15] > kUserRoom) return false;
    h.user.assign(reinterpret_cast<const char*>(b + 16), b[15]);
    return std::all_of(h.user.begin(), h.user.end(), [](char c) { return c >= '0' && c <= '9'; });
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
                // Out of the call: Overlan is not asked either.
                overlan::watch().stop();
                std::unique_lock lock(m_);
                cv_.wait(lock, [&] { return stop_ || !all_.empty(); });
                continue;
            }
            overlan::watch().start();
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
                    if (sock_ != kNoSocket) say("direct: listening on our Overlan address");
                    else say("direct: our Overlan address cannot be listened on");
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
                    if (b[2] == kHello && port == kPort)
                        for (auto& d : all) d->on_hello(b, size_t(n), ip, snap, now_ms(), send);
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

Direct::Direct(std::string call, bool own, std::string user, Sink sink)
  : call_(std::move(call)), own_(own), user_(std::move(user)), sink_(std::move(sink))
{
}

void Direct::start() { Engine::get().add(shared_from_this()); }

void Direct::stop() { Engine::get().erase(this); }

void Direct::set(View v)
{
    std::lock_guard lock(m_);
    if (!v.keys.empty() && (keys_.empty() || keys_.front().auth != v.keys.front())) {
        // Not everybody hears of a new epoch in the same moment. Yet who has left must not be able
        // to go on with the old one, so it holds for a few seconds only.
        if (keys_.size() > 1) keys_.pop_back();
        if (!keys_.empty()) keys_.front().until = now_ms() + kOldKeyMs;
        keys_.insert(keys_.begin(), {v.keys.front(), 0});
        next_hello_ = 0;
    }
    view_ = std::move(v);
}

Bytes Direct::make_hello_locked(uint32_t from, uint32_t to) const
{
    if (!view_.up || keys_.empty()) return {};
    Hello h;
    h.codecs = our_codecs();
    h.max_w = 3840;
    h.max_h = 2160;
    h.max_fps = 60;
    h.from = from;
    h.to = to;
    h.user = user_;
    uint8_t body[kHelloBody], key[32];
    if (!write_hello(h, body)) return {};
    hello_key(keys_.front().auth, view_.scope, key);
    Bytes out(kHelloSize);
    out[0] = 'K';
    out[1] = 'D';
    out[2] = kHello;
    out[3] = kVersion;
    randombytes_buf(out.data() + 4, 24);
    crypto_aead_xchacha20poly1305_ietf_encrypt(out.data() + 28, nullptr, body, sizeof body, out.data(), 4, nullptr, out.data() + 4, key);
    sodium_memzero(key, sizeof key);
    return out;
}

void Direct::on_hello(const uint8_t* p, size_t n, const std::string& ip, const overlan::Snapshot& snap, int64_t now, const Send& send)
{
    const overlan::Member* member = snap.at(ip);
    if (n != kHelloSize || !member || member->node_id == snap.self_id || !member->online) return;
    std::lock_guard lock(m_);
    if (!view_.up) return;
    Hello h;
    bool opened = false;
    for (auto& k : keys_) {
        if (k.until && now > k.until) continue;
        uint8_t key[32], body[kHelloBody];
        hello_key(k.auth, view_.scope, key);
        opened = crypto_aead_xchacha20poly1305_ietf_decrypt(body, nullptr, nullptr, p + 28, n - 28, p, 4, p + 4, key) == 0
            && read_hello(body, h);
        sodium_memzero(key, sizeof key);
        if (opened) break;
    }
    if (!opened || h.from != member->node_id || h.to != snap.self_id) return;
    // Discord's own list of who is in the call has the last word on who can be in it.
    if (h.user == user_ || !view_.users.contains(h.user)) return;
    auto& peer = peers_[member->node_id];
    bool fresh = peer.user != h.user;
    if (fresh) {
        peer = Peer{};
        peer.member = member->node_id;
        peer.user = h.user;
        say("direct: %s hears member %u", call_.c_str(), unsigned(member->node_id));
    }
    peer.name = member->name;
    peer.address = member->address;
    peer.codecs = h.codecs;
    peer.max_w = h.max_w;
    peer.max_h = h.max_h;
    peer.max_fps = h.max_fps;
    peer.heard_at = now;
    if (!fresh) return;
    // Heard for the first time: answer at once, so that they need not wait for our next hello.
    Bytes b = make_hello_locked(snap.self_id, member->node_id);
    if (!b.empty()) send(ip, kPort, b.data(), b.size());
}

void Direct::emit_status_locked(const overlan::Snapshot& snap)
{
    std::string peers = "[";
    for (auto& [id, p] : peers_) {
        const overlan::Member* m = snap.at(p.address);
        if (peers.size() > 1) peers += ",";
        peers += Obj().i("member", p.member).s("name", p.name).s("user", p.user).b("ok", p.ok)
                     .s("path", m ? m->path : "").i("rtt", m && m->has_rtt ? m->rtt_ms : -1).i("loss", m && m->has_loss ? m->loss_pct : -1)
                     .done();
    }
    peers += "]";
    std::string line = Obj().s("on", "direct").s("id", call_).b("overlan", snap.usable()).b("secure", view_.up).b("sharing", view_.sharing)
                           .raw("peers", peers).done();
    if (line != last_status_) emit(last_status_ = line);
}

void Direct::tick(int64_t now, const overlan::Snapshot& snap, const Send& send)
{
    std::lock_guard lock(m_);
    std::erase_if(peers_, [&](auto& p) {
        auto* m = snap.by_id(p.first);
        return now - p.second.heard_at > kPeerExpireMs || !m || !m->online || m->address != p.second.address;
    });
    for (auto& [id, p] : peers_) {
        Who w = who_of(p.member, p.user);
        p.ok = w.known && w.ok;
        if (!w.known && take_ask(p.member, p.user))
            emit(Obj().s("on", "direct_ask").s("id", call_).i("member", p.member).s("overlan", p.name).s("user", p.user).done());
    }
    if (snap.usable() && view_.up && now >= next_hello_) {
        next_hello_ = now + kHelloEveryMs;
        for (auto& m : snap.members) {
            if (!m.online || m.address == snap.self_address || m.node_id == snap.self_id) continue;
            Bytes b = make_hello_locked(snap.self_id, m.node_id);
            if (!b.empty()) send(m.address, kPort, b.data(), b.size());
        }
    }
    emit_status_locked(snap);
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
