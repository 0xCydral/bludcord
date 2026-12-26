// Packets: Discord's transport encryption, RTP and RTCP, and taking video frames apart and together.
// Everything here takes bytes from the network and must live with any of them.
#pragma once
#include <map>
#include <memory>
#include <string>
#include <string_view>

#include "util.hpp"

enum class Codec { None, Opus, H264, H265, VP8, VP9, AV1 };

// The payload types we announce, and so the ones we get.
constexpr int kOpusType = 120;
struct CodecInfo {
    Codec codec;
    const char* name;
    int type, rtx;
    bool encode;
};
extern const CodecInfo kVideoCodecs[5];
const CodecInfo& codec_info(Codec codec);
Codec codec_of_type(int type);  // None for RTX and unknown ones
bool is_rtx_type(int type);

// AES-256-GCM or XChaCha20-Poly1305 over everything after the clear header; the nonce is a counter
// that travels at the packet's end.
class Cipher {
  public:
    Cipher();
    ~Cipher();
    Cipher(const Cipher&) = delete;
    static const char* pick(const std::vector<std::string>& modes);  // the best we know, or null
    bool set(std::string_view mode, const uint8_t key[32]);
    void seal(Bytes& packet, size_t clear);
    // Decrypts in place. The size without tag and nonce, or 0 if the packet is not genuine.
    size_t open(uint8_t* packet, size_t size, size_t clear);

  private:
    struct State;
    std::unique_ptr<State> s_;
};

struct Rtp {
    bool marker = false;
    int type = 0;
    uint16_t seq = 0;
    uint32_t time = 0, ssrc = 0;
    size_t at = 0, size = 0;  // the payload
    int transport = -1;       // number for congestion feedback, or -1
    int speaker = -1;         // the packet's own speaking flags, or -1
};

bool is_rtcp(const uint8_t* p, size_t n);
// How much of the header is not encrypted; 0 if this is no RTP packet.
size_t rtp_clear(const uint8_t* p, size_t n);
bool rtp_parse(const uint8_t* p, size_t n, Rtp& out);

// ---- video in

struct Packet {
    uint32_t time = 0;
    bool marker = false;
    Bytes data;
};

struct Frame {
    Bytes data;
    Bytes other;  // AV1: the same frame written the other way about, should decryption refuse `data`
    bool key = false;
    uint32_t time = 0;
};

bool depacketize(Codec codec, const std::vector<const Packet*>& packets, Frame& out);

// Puts one stream's packets in order, says which are missing, and gives whole frames.
class VideoIn {
  public:
    explicit VideoIn(Codec codec) : codec_(codec) {}
    void packet(const Rtp& head, const uint8_t* payload, int64_t now);
    // `rtt`: a hole that was asked about twice in vain is given up.
    bool next(Frame& out, int64_t now, int rtt = 80);
    std::vector<uint16_t> missing(int64_t now, int rtt);
    bool take_wants_key() { return std::exchange(wants_key_, false); }
    // The decoder or decryption failed: nothing is of use until the next key frame.
    void need_key() { waiting_ = wants_key_ = true; }
    bool waiting() const { return waiting_; }
    Codec codec() const { return codec_; }

  private:
    void reset();
    struct Miss {
        int64_t since, asked;
        int tries;
    };
    Codec codec_;
    std::map<int64_t, Packet> packets_;
    std::map<int64_t, Miss> missing_;
    int64_t next_ = -1, last_ = -1;
    int64_t stuck_ = 0;
    size_t bytes_ = 0;
    bool waiting_ = true, wants_key_ = true;
};

// Follows a 16 bit counter across its wrap.
int64_t unwrap(uint16_t seq, int64_t near);

// ---- video out

struct Piece {
    Bytes data;
    bool last = false;
};
std::vector<Piece> packetize_h265(const uint8_t* data, size_t size, size_t limit);
// One temporal unit with sizes in its headers, as encoders give it.
std::vector<Piece> packetize_av1(const uint8_t* data, size_t size, size_t limit, bool key);
std::vector<Piece> packetize_h264(const uint8_t* frame, size_t size, size_t limit);

// ---- RTCP

struct Report {  // what we got of one stream since the last report
    uint32_t ssrc = 0;
    int64_t base = -1, last = -1, got = 0;
    int64_t expected_before = 0, got_before = 0;
    double jitter = 0;
    int64_t transit = 0;
    uint32_t lsr = 0;
    int64_t lsr_at = 0;
    void packet(const Rtp& head, int rate, int64_t now_us);
};

Bytes rtcp_receiver(uint32_t self, std::vector<Report*> streams, int64_t now_us);
Bytes rtcp_sender(uint32_t ssrc, uint64_t ntp, uint32_t time, uint32_t packets, uint32_t bytes);
Bytes rtcp_nack(uint32_t self, uint32_t media, const std::vector<uint16_t>& seqs);
Bytes rtcp_pli(uint32_t self, uint32_t media);

// The most that a screen straight to a friend gets; what goes by Discord has its own, lower limits.
constexpr int kMostDirect = 50000000;

// Tells the server when each packet arrived, so it can judge our line.
class Arrivals {
  public:
    void packet(uint16_t number, int64_t now_us);
    bool any() const { return !seen_.empty(); }
    // Of at most so many packets; those after them are for the next report.
    Bytes report(uint32_t self, uint32_t media, int most = 2000);

  private:
    std::map<int64_t, int64_t> seen_;
    int64_t last_ = -1;
    uint8_t count_ = 0;
};

struct Feedback {
    struct Block {
        uint32_t ssrc;
        double lost;  // 0..1
        uint32_t lsr, delay;
    };
    struct Arrival {
        uint16_t seq;
        bool received;
        int64_t at_us;  // receiver clock (mod 2^24 * 64 ms), meaningful when received
    };
    std::vector<Block> blocks;
    std::vector<std::pair<uint32_t, uint16_t>> nacks;  // stream, number
    std::vector<uint32_t> keys;                        // streams that need a key frame
    std::vector<Arrival> arrivals;                     // from transport feedback, in sequence order
    double limit = 0;                                  // bits per second, 0 if not said
    int seen = 0, lost = 0;                            // from transport feedback
    uint32_t sender = 0, sender_ntp = 0;               // from a sender report
};
void rtcp_parse(const uint8_t* p, size_t n, Feedback& out);
