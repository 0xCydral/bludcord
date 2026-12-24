// One person's voice: packets in from the network in any order, even sound out.
#pragma once
#include <map>
#include <mutex>

#include <opus/opus.h>

#include "util.hpp"

class Voice {
  public:
    Voice();
    ~Voice();
    Voice(const Voice&) = delete;
    void packet(uint16_t seq, uint32_t time, const uint8_t* opus, size_t size, int64_t now_us);
    // Adds the next `frames` stereo frames. Costs next to nothing while the person is silent.
    // `energy`, if given, gets the sum of squares of what was taken before `gain`.
    void mix(float* out, int frames, float gain, double* energy = nullptr);

  private:
    void decode_next();
    struct Packet {
        uint32_t time;
        Bytes data;
    };
    std::mutex m_;
    OpusDecoder* opus_;
    std::map<int64_t, Packet> waiting_;
    std::vector<float> pcm_;
    size_t at_ = 0;
    int64_t next_ = 0, last_ = -1;
    bool playing_ = false, ending_ = false;
    int64_t first_at_ = 0;   // when the packet that starts a new spell came in
    int missed_ = 0;         // packets made up in a row
    int length_ = 960;       // samples in the last packet
    int fat_ = 0;            // how long more has been waiting than is needed
    double base_ = 0, late_ = 0;  // the quickest way here, and how much later packets come at worst
    bool timed_ = false;
};

inline bool is_silence(const uint8_t* p, size_t n) { return n == 3 && p[0] == 0xF8 && p[1] == 0xFF && p[2] == 0xFE; }
