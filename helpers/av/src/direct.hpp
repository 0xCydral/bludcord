// A screen shared straight from Krew to Krew over Overlan, beside Discord's stream. One of these
// belongs to a stream call: the one who shares sends, the ones who watch receive.
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "congestion.hpp"
#include "overlan.hpp"
#include "rtp.hpp"

struct Json;
class Share;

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
    void stop();
    void set(View v);

    const std::string& call() const { return call_; }
    using Send = std::function<bool(const std::string&, int, const void*, size_t)>;
    // On the engine's thread.
    void on_hello(const uint8_t* p, size_t n, const std::string& ip, int port, const overlan::Snapshot& snap, int64_t now, const Send& send);
    void on_packet(const uint8_t* p, size_t n, const std::string& ip, int port, const overlan::Snapshot& snap, int64_t now, const Send& send);
    void tick(int64_t now, const overlan::Snapshot& snap, const Send& send);
    int next_wait_ms() const;

  private:
    struct Peer {
        uint32_t member = 0;
        std::string name, address, user;
        uint8_t codecs = 0;
        int max_w = 0, max_h = 0, max_fps = 0;
        int64_t first_at = 0, heard_at = 0, sent_at = 0;
        bool ok = false, asked = false;
    };
    struct Out {
        bool rtx = false, parity = false;
        uint16_t seq = 0;
        uint32_t time = 0;
        bool marker = false;
        uint64_t frame = 0;
        std::shared_ptr<const Bytes> payload;
        Bytes built;  // a parity packet, ready to send
    };
    struct Viewer {
        uint32_t tag = 0, member = 0;
        std::string address, user;
        uint8_t codecs = 0;
        int64_t joined_at = 0, last_join = 0;
        Congestion cc;
        int rtt_ms = 80, loss_pct = 0;
        double loss = 0;
        int cap_bps = 25000000;
        std::deque<Out> queue;
        size_t queued = 0;
        double budget = 2400;
        int64_t pace_at = 0;
        uint16_t tseq = 0;
        uint64_t sent_pkts = 0, sent_bytes = 0, rtx_sent = 0, nacks = 0, key_asks = 0;
    };
    struct Watch {
        uint32_t tag = 0, member = 0;
        std::string address, user;
        int w = 0, h = 0;
        int64_t since = 0, last_join = 0, last_media = 0;
        int rtt_ms = 100, loss_pct = 0;
        int64_t hold_ms = 200;
        bool direct = false, got_media = false, said_key = false;
        struct RxPacket {
            uint32_t time;
            bool marker;
            Bytes data;
        };
        struct Miss {
            int64_t since = 0, asked = 0;
            int tries = 0;
        };
        struct Group {
            uint16_t base = 0;
            uint8_t count = 0, marker = 255;
            uint32_t time = 0;
            std::vector<uint16_t> lens;
            Bytes x;
            bool used = false;
        };
        std::map<int64_t, RxPacket> pkts;
        std::map<int64_t, Miss> miss;
        std::vector<Group> groups;
        int64_t next = -1, last = -1;
        bool waiting_key = true;
        int64_t key_asked = 0, last_key_sent = 0;
        Arrivals arrivals;
        Report report;
        uint32_t tseq_seen = 0;
    };

    Bytes make_hello_locked() const;
    void emit_status_locked(const overlan::Snapshot& snap);
    void emit_ask(const Peer& p);
    void on_encoded(const uint8_t* data, size_t size, bool key, int64_t at);
    void handle_rtcp(Peer& peer, Viewer* v, Watch* w, const uint8_t* p, size_t n, int64_t now);
    bool rx_packet(Watch& w, uint16_t seq, uint32_t time, bool marker, const uint8_t* p, size_t n, int64_t now);
    void rx_parity(Watch& w, const uint8_t* p, size_t n, int64_t now);
    bool rx_next(Watch& w, Frame& out, int64_t now);
    void rx_missing(Watch& w, int64_t now, std::vector<uint16_t>& nack, bool& key_ask);
    void apply_rate_locked();

    const std::string call_, scope_;  // call id; and the call it is: channel and stream server
    const bool own_;
    const std::string channel_, user_, server_;
    Sink sink_;

    std::mutex m_;
    View view_;
    std::vector<std::array<uint8_t, 32>> keys_;  // newest first, the one before kept too
    std::map<uint32_t, Peer> peers_;
    int64_t next_hello_ = 0;
    std::string last_status_;

    // Sending (own stream): one encoder for all viewers, one paced stream for each viewer.
    std::unique_ptr<Share> share_;  // only the engine's thread touches it
    std::map<uint32_t, Viewer> viewers_;  // by member id
    bool share_needed_ = false, share_bad_ = false;
    int64_t viewers_empty_since_ = 0;
    std::string share_plan_;  // what share_ was made for
    uint16_t tx_seq_ = 0;
    uint32_t tx_ssrc_ = 0x4B440001;
    uint64_t frame_no_ = 0;
    struct Kept {
        uint16_t seq = 0;
        uint32_t time = 0;
        bool marker = false;
        std::shared_ptr<const Bytes> payload;
        int64_t at = 0;
    };
    static constexpr size_t kKept = 1024;
    std::array<Kept, kKept> kept_{};
    int64_t last_key_ask_ = 0;

    // Receiving (watching others): one for each user looked at.
    std::map<std::string, Watch> watches_;  // by Discord user id
};

// The parent's answers about who is who, remembered for this helper: (Overlan member, Discord id).
// `direct_known` in a call carries what the program remembered from before.
void seed_known(const Json& list);
void confirm(const std::string& call, uint32_t member, const std::string& user, bool ok);

// Leaves every direct stream and stops the network thread.
void shutdown();

} // namespace direct
