// A screen shared straight from Krew to Krew over Overlan, beside Discord's stream. One of these
// belongs to a stream call: the one who shares sends, the ones who watch receive. Discord's stream
// is always there; this one is an extra for each viewer by themselves, and gives way as soon as it
// is not the better of the two.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "direct_line.hpp"
#include "overlan.hpp"
#include "util.hpp"

struct Json;
class Feed;
class Share;

namespace direct {

constexpr int kPort = 47800;  // the UDP port on our Overlan address

// What the call tells its direct side, a few times a second.
struct View {
    bool up = false;                            // the call is up and its end-to-end key stands
    std::string scope;                          // which call it is: channel and stream server
    std::vector<std::array<uint8_t, 32>> keys;  // the DAVE epoch authenticator, once there is one
    std::set<std::string> users;                // who else Discord says is in the call
    std::shared_ptr<Feed> feed;                 // the pictures of our own screen while we share it
    std::set<std::string> looks;                // whose screen is on ours
};

// How somebody's pictures reach us. Both: directly, but it has gone quiet, so Discord's are asked for too.
enum class Way { Discord, Both, Direct };

// What the direct side tells the call, on the direct side's thread.
struct Sink {
    std::function<void(const std::string& user, Way way)> way;
    std::function<void(const std::string& user, Codec codec, Frame frame)> frame;
};

class Direct : public std::enable_shared_from_this<Direct> {
  public:
    using Send = std::function<bool(const std::string&, int, const void*, size_t)>;

    Direct(std::string call, bool own, std::string user, Sink sink);
    ~Direct();
    // Between these two it says hello to the members of the network, and hears theirs.
    void start();
    void stop();
    void set(View v);
    // Discord's pictures of this user are there again while ours are silent.
    void overtaken(const std::string& user);
    void voice_spike(double excess_ms);

    // On the engine's thread. tick() says how long it can wait in microseconds, or -1 once it is over.
    void packet(const uint8_t* p, size_t n, const std::string& ip, const overlan::Snapshot& snap, int64_t now_us, const Send& send);
    int64_t tick(int64_t now_us, const overlan::Snapshot& snap, const Send& send);

  private:
    struct Key {
        std::array<uint8_t, 32> auth;
        int64_t until;  // milliseconds; 0 while it is the newest
    };
    struct Peer {
        uint32_t member = 0;
        std::string name, address, user;
        uint8_t codecs = 0;
        bool sharing = false, ok = false, refused = false;
        int64_t heard_at = 0;
    };
    struct Viewer {
        explicit Viewer(int ceiling) : out(ceiling) {}
        uint32_t member = 0;
        std::string address, user;
        std::array<uint8_t, 32> theirs{}, ours{};  // the public halves of the handshake
        std::unique_ptr<Session> session;
        Outlet out;
        bool wants = false;
        int64_t heard_at = 0, wants_at = 0, thin_at = 0;
    };
    enum class Step { Resting, Joining, Trying, On };
    struct Watching {
        Step step = Step::Resting;
        Way way = Way::Discord;
        uint32_t member = 0, tag = 0;
        std::string address;
        std::array<uint8_t, 32> secret{}, ours{};
        std::unique_ptr<Session> session;
        std::unique_ptr<Inlet> in;
        Gauge gauge;
        Arrivals arrivals;
        bool wants = false, ready = false, fallen = false, overtaken = false;
        int rtt = 80;
        double loss = 0;
        int w = 0, h = 0, fps = 0, kbit = 0;
        int64_t since = 0, joined_at = 0, heard_at = 0, rest_until = 0, wants_at = 0;
        int64_t ping_at = 0, arrivals_at = 0, ask_at = 0, calm_at = 0;
        int freezes = 0;
        std::deque<std::pair<int64_t, int64_t>> frozen;  // when, and the sum of it by then
        std::deque<int64_t> changes;
        std::string why;
    };

    Bytes greet(uint8_t type, const uint8_t* body, size_t size) const;
    bool ungreet(const uint8_t* p, size_t n, uint8_t* body, size_t size) const;
    Bytes hello(uint32_t from, uint32_t to) const;
    Bytes handshake(uint8_t type, uint32_t from, uint32_t to, uint32_t tag, const std::array<uint8_t, 32>& half) const;
    void on_hello(const uint8_t* p, size_t n, const overlan::Member& from, const overlan::Snapshot& snap, const Send& send);
    void on_join(const uint8_t* p, size_t n, const overlan::Member& from, const overlan::Snapshot& snap, const Send& send);
    void on_accept(const uint8_t* p, size_t n, const overlan::Member& from, const overlan::Snapshot& snap);
    void from_viewer(Viewer& v, const Bytes& b, const Send& send);
    void from_sharer(const std::string& user, Watching& w, const Bytes& b, uint64_t number);
    size_t say_to(Viewer& v, const Bytes& plain, const Send& send);
    void say_to(Watching& w, const Bytes& plain, const Send& send);

    void encoded(const uint8_t* data, size_t size, bool key, int64_t at_us);
    int64_t serve(const overlan::Snapshot& snap, const Send& send);
    void size_up(int bps);
    int64_t watch(const std::string& user, Watching& w, const overlan::Snapshot& snap, const Send& send);
    void fall(const std::string& user, Watching& w, const char* why, int64_t rest_ms, const Send& send);
    void go(const std::string& user, Watching& w, Way way);
    void tell(const overlan::Snapshot& snap);

    const std::string call_;
    const bool own_;
    const std::string user_;
    Sink sink_;

    std::mutex m_;
    View view_;
    int64_t now_ = 0;        // of this turn, microseconds
    std::vector<Key> keys_;  // newest first; the one before for a few seconds more
    std::map<uint32_t, Peer> peers_;
    int64_t next_hello_ = 0, told_at_ = 0;
    std::string told_;
    bool closing_ = false;

    // Sending: one encoder for all viewers, one paced line for each.
    std::unique_ptr<Share> share_;  // only the engine's thread touches it
    std::atomic<int> share_rate_{0};
    std::map<uint32_t, std::unique_ptr<Viewer>> viewers_;
    int64_t share_at_ = 0, unwatched_at_ = 0, low_at_ = 0, high_at_ = 0;
    int size_ = 0;  // which of the sizes
    std::mutex inbox_m_;
    std::deque<std::shared_ptr<const Picture>> inbox_;
    uint32_t number_ = 0;

    // Receiving, by Discord user.
    std::map<std::string, Watching> watching_;
};

// The parent's answers about who is who, remembered for this helper: (Overlan member, Discord id).
// `direct_known` in a call carries what the program remembered from before.
void seed_known(const Json& list);
void confirm(uint32_t member, const std::string& user, bool ok);

// Leaves every direct stream and stops the network thread.
void shutdown();

} // namespace direct
