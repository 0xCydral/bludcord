// A screen shared straight from Krew to Krew over Overlan, beside Discord's stream. One of these
// belongs to a stream call: the one who shares sends, the ones who watch receive.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "overlan.hpp"
#include "util.hpp"

struct Json;

namespace direct {

constexpr int kPort = 47800;   // the UDP port on our Overlan address

// What the call tells its direct side, a few times a second.
struct View {
    bool up = false;                             // the call is up and its end-to-end key stands
    std::string scope;                           // which call it is: channel and stream server
    std::vector<std::array<uint8_t, 32>> keys;   // the DAVE epoch authenticator, once there is one
    std::set<std::string> users;                 // who else Discord says is in the call
    bool sharing = false;                        // our own stream: a screen or camera is shared
    std::string what, device, source;            // what is shared, as Share::Plan has it
    int w = 0, h = 0, fps = 0;
    bool sound = false;
    std::map<std::string, std::pair<int, int>> looks;  // users we look at, and how large
};

// What the direct side tells the call. Called on the direct thread; the call posts to itself.
struct Sink {};

class Direct : public std::enable_shared_from_this<Direct> {
  public:
    using Send = std::function<bool(const std::string&, int, const void*, size_t)>;

    Direct(std::string call, bool own, std::string user, Sink sink);
    // Between these two it says hello to the members of the network, and hears theirs.
    void start();
    void stop();
    void set(View v);

    // On the engine's thread.
    void on_hello(const uint8_t* p, size_t n, const std::string& ip, const overlan::Snapshot& snap, int64_t now, const Send& send);
    void tick(int64_t now, const overlan::Snapshot& snap, const Send& send);

  private:
    struct Key {
        std::array<uint8_t, 32> auth;
        int64_t until;  // 0 while it is the newest
    };
    struct Peer {
        uint32_t member = 0;
        std::string name, address, user;
        uint8_t codecs = 0;
        int max_w = 0, max_h = 0, max_fps = 0;
        int64_t heard_at = 0;
        bool ok = false;
    };

    Bytes make_hello_locked(uint32_t from, uint32_t to) const;
    void emit_status_locked(const overlan::Snapshot& snap);

    const std::string call_;
    const bool own_;
    const std::string user_;
    Sink sink_;

    std::mutex m_;
    View view_;
    std::vector<Key> keys_;  // newest first; the one before for a few seconds more
    std::map<uint32_t, Peer> peers_;
    int64_t next_hello_ = 0;
    std::string last_status_;
};

// The parent's answers about who is who, remembered for this helper: (Overlan member, Discord id).
// `direct_known` in a call carries what the program remembered from before.
void seed_known(const Json& list);
void confirm(const std::string& call, uint32_t member, const std::string& user, bool ok);

// Leaves every direct stream and stops the network thread.
void shutdown();

} // namespace direct
