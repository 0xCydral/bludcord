// How fast a share may send, so that the line stays free for the call and for the game.
//
// It watches the queue itself: how much longer packets take now than they do on an empty line. Of the
// last tenth of a second only the quickest packet counts. A busy computer makes some packets late, a
// full line makes all of them late, so the quickest one tells the two apart.
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <mutex>
#include <utility>
#include <vector>

#include "rtp.hpp"

class Congestion {
  public:
    static constexpr int kMinRate = 150000;
    static constexpr int kStartRate = 2500000;
    static constexpr int kDefaultCeiling = 8000000;

    void reset(int natural_ceiling);
    void restart();  // the same share on another server
    void set_ceiling(int natural_ceiling);
    void set_rtt(int rtt_ms);
    // False: what the arrivals show as lost is left alone; on_loss() tells of loss instead.
    void loss_from_arrivals(bool on) { loss_from_arrivals_ = on; }

    // `sent_us` is taken just before the socket is called. Late stamps would make packets look
    // quicker than the line is, and that error would stay; early ones only look like a late packet.
    void on_sent(uint16_t transport_seq, int64_t sent_us, size_t wire_bytes);
    void on_twcc(const std::vector<Feedback::Arrival>& arrivals, int64_t now_us);
    // What the receiver reports say; it counts only while no arrival times come.
    void on_loss(double fraction, int64_t now_us);
    void on_remb(double bps, int64_t now_us);
    // The voice call's own way there and back has been long for a whole second.
    void on_voice_late(int64_t now_us);

    // Packets left this much late because this computer was busy.
    void on_own_delay(int64_t now_us, int64_t late_us);

    int target_bps() const;
    int pace_bps() const;  // how fast packets may leave now
    int ceiling_bps() const;
    double queue_ms() const;

  private:
    struct Sent {
        int64_t at = 0;
        uint32_t bytes = 0;
        uint16_t seq = 0;
        bool valid = false;
    };
    struct Arrived {
        int64_t at, took;
        uint32_t bytes;
    };
    int ceiling() const;
    double set(double bps);
    int64_t unwrap(int64_t raw_us);
    double arrived_bps(int64_t window_us) const;
    bool sending_less(int64_t now_us) const;
    bool measure_queue();
    void judge(int64_t now_us);
    void lost(double fraction, int64_t now_us);
    void climb(int64_t now_us);
    double least(int64_t now_us) const;

    mutable std::mutex m_;
    bool loss_from_arrivals_ = true;
    std::array<Sent, 4096> history_{};
    int natural_ = kDefaultCeiling;
    double remb_ = 0, target_ = kStartRate;
    int64_t rtt_ = 50000;

    bool has_clock_ = false;  // the receiver's clock starts again every 18 minutes
    int64_t raw_ = 0, wraps_ = 0;

    std::deque<std::pair<int64_t, uint32_t>> sent_;     // of the last second
    std::deque<Arrived> arrived_;                       // of the last second, by the receiver's clock
    std::deque<std::pair<int64_t, int64_t>> quickest_;  // the least time taken in each second, for half a minute
    std::deque<std::pair<int64_t, double>> best_;       // rates that arrived, for half a minute

    double queue_ = 0;                 // ms that wait in the line
    int64_t late_since_ = 0;           // since when it is too long
    int64_t long_since_ = 0;           // since when it is over 100 ms
    int cuts_ = 0;                     // since the line was last free
    double line_before_ = 0;           // what the line was thought to carry before them

    double line_ = 0;                  // what the line is thought to carry; 0 until it was full once
    int64_t calm_since_ = 0, climbed_at_ = 0, cut_at_ = 0, hold_until_ = 0, feedback_at_ = 0;
    int seen_ = 0, missing_ = 0;
    int64_t counted_since_ = 0;
    double loss_ = 0;
    int voice_cuts_ = 0;
    int64_t voice_cut_at_ = 0, own_until_ = 0;
};

// The voice call's own way there and back, asked four times a second while something is shared.
// Late is it only when the quickest answer of a whole second is: one late answer is a busy computer.
class LateVoice {
  public:
    bool note(int64_t rtt_us, int64_t now_us);

  private:
    std::deque<std::pair<int64_t, int64_t>> last_, usual_;
    int64_t late_since_ = 0;
};

// Lets packets out evenly. A thread that woke late may catch up on what it missed, so that a busy
// computer costs no speed, but after a pause nothing leaves in a burst.
class Pacer {
  public:
    void clear();
    // There is something to send again after nothing was.
    void begin(int64_t now_us);
    // Time has passed. Returns how much later it is than was asked for.
    int64_t tick(int64_t now_us, int bps);
    bool may(size_t bytes) const { return budget_ >= double(bytes); }
    int64_t wait_us(size_t bytes);
    void spend(size_t bytes);
    // How long what waits will take.
    static double backlog_ms(size_t waiting, int bps) { return double(waiting) * 8000.0 / double(bps); }

  private:
    double budget_ = 0, bps_ = 1e6;
    int64_t last_ = 0, due_ = 0;
};
