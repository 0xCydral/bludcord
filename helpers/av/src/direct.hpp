// A screen shared straight from Krew to Krew over Overlan, beside Discord's stream. One of these
// belongs to a stream call: the one who shares sends, the ones who watch receive.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "overlan.hpp"
#include "rtp.hpp"

struct Json;

namespace direct {

constexpr int kPort = 47800;   // the UDP port on our Overlan address
// Largest UDP payload. Overlan's overlay MTU is 1380 (overlan-proto limits.rs), so an inner IPv4
// packet of 20 + 8 + 1200 = 1228 bytes stays below it and below the 1232 rung of Overlan's path
// MTU ladder (overlan-core pmtu.rs).
constexpr size_t kMtu = 1200;

// What the call tells its direct side, once per tick.
struct View {
    bool up = false;                             // the call is up and its end-to-end key stands
    std::vector<std::array<uint8_t, 32>> keys;   // DAVE epoch authenticators, newest first
    bool sharing = false;                        // our own stream: a screen or camera is shared
    std::string what, device, source;            // what is shared, as Share::Plan has it
    int w = 0, h = 0, fps = 0;
    bool sound = false;
    std::map<std::string, std::pair<int, int>> looks;  // users we look at, and how large
    bool voice = false;                          // a voice call runs in this helper
};

// What the direct side tells the call. Called on the direct thread; the call posts to itself.
struct Sink {
    std::function<void(const std::string& user, bool on)> watching;      // viewer: this user comes directly, or stops
    std::function<void(const std::string& user, Codec codec, Frame frame)> frame;
};

class Direct : public std::enable_shared_from_this<Direct> {
  public:
    Direct(std::string call, bool own, std::string channel, std::string user, std::string server, Sink sink);
    ~Direct();
    void start();
    void set(View v);

    const std::string& call() const { return call_; }
    using Send = std::function<bool(const std::string&, int, const void*, size_t)>;
    // On the engine's thread.
    void on_hello(const uint8_t* p, size_t n, const std::string& ip, int port, const overlan::Snapshot& snap, int64_t now, const Send& send);
    void on_packet(const uint8_t* p, size_t n, const std::string& ip, int port, const overlan::Snapshot& snap, int64_t now, const Send& send);
    void tick(int64_t now, const overlan::Snapshot& snap, const Send& send);

  private:
    struct Peer {
        uint32_t member = 0;
        std::string name, address, user;
        uint8_t codecs = 0;
        int max_w = 0, max_h = 0, max_fps = 0;
        int64_t first_at = 0, heard_at = 0, sent_at = 0;
        bool ok = false, asked = false;
    };
    Bytes make_hello_locked() const;
    void emit_status_locked(const overlan::Snapshot& snap);
    void emit_ask(const Peer& p);

    const std::string call_, scope_;  // call id; and the call it is: channel and stream server
    [[maybe_unused]] const bool own_;
    const std::string channel_, user_, server_;
    Sink sink_;

    std::mutex m_;
    View view_;
    std::vector<std::array<uint8_t, 32>> keys_;  // newest first, the one before kept too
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
