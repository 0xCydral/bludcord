// Sender-side congestion control (draft-ietf-rmcat-gcc): delay trend from TWCC, loss, REMB,
// and voice round-trip spikes, resilient to local CPU and thread scheduling stalls.
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <mutex>
#include <vector>

#include "rtp.hpp"

class Congestion {
  public:
    static constexpr int kMinRate = 150000;
    static constexpr int kStartRate = 2500000;
    static constexpr int kDefaultCeiling = 8000000;

    Congestion();

    void reset(int natural_ceiling);
    void set_ceiling(int natural_ceiling);
    void set_rtt(int rtt_ms);
    // False: what the arrivals show as lost is left alone; on_loss() tells of loss instead.
    void loss_from_arrivals(bool on) { loss_from_arrivals_ = on; }

    // Called right as a packet is written to the UDP socket, with the true send timestamp.
    void on_sent(uint16_t transport_seq, int64_t sent_us, size_t wire_bytes);
    // Called on the call's thread when TWCC feedback arrives.
    void on_twcc(const std::vector<Feedback::Arrival>& arrivals, int64_t now_us);
    // Further limits from RTCP RR loss, REMB, and the voice call's own round trip.
    void on_loss(double fraction, int64_t now_us);
    void on_remb(double bps, int64_t now_us);
    void on_voice_spike(double excess_ms, int64_t now_us);

    int target_bps() const;
    int pacing_bps() const;
    int ceiling_bps() const;

  private:
    enum class Signal { Normal, Underuse, Overuse };
    enum class Mode { Increase, Hold, Decrease };

    struct Sent {
        uint16_t seq = 0;
        int64_t sent_us = 0;
        size_t bytes = 0;
        bool valid = false;
    };
    struct Group {
        int64_t first_send = 0, last_send = 0;
        int64_t first_recv = 0, last_recv = 0;
        size_t bytes = 0;
        int count = 0;
        bool open = false;
    };
    struct Point {
        double arrival_ms;
        double smoothed_ms;
    };
    struct Sample {
        int64_t at_us;
        size_t bytes;
    };
    struct Peak {
        int64_t at_us;
        double bps;
    };

    int effective_ceiling_locked() const;
    void update_trend(double send_delta_ms, double recv_delta_ms, int64_t recv_us);
    void apply_signal(Signal sig, int64_t now_us);
    double acked_bps_locked() const;
    double acked_short_bps_locked() const;
    double sent_bps_locked(int64_t now_us) const;
    double best_rate_30s_locked(int64_t now_us) const;
    bool severe_congestion_locked(int64_t now_us) const;
    int64_t unwrap_recv(int64_t raw_us);
    void record_best_locked(int64_t now_us, double acked_bps);

    mutable std::mutex m_;
    bool loss_from_arrivals_ = true;
    static constexpr size_t kHistory = 4096;
    std::array<Sent, kHistory> history_{};

    int natural_ceiling_ = kDefaultCeiling;
    double remb_bps_ = 0;
    double target_bps_ = kStartRate;
    int rtt_ms_ = 50;

    // Receiver clock unwrapper (TWCC 24-bit reference_time wraps at 2^24 * 64 ms).
    bool has_recv_clock_ = false;
    int64_t last_raw_recv_ = 0;
    int64_t recv_wrap_offset_ = 0;

    // One-way offset baseline to tell real sustained queuing (>100 ms for >=0.5 s) from local jitter.
    bool has_min_offset_ = false;
    int64_t min_offset_us_ = 0;
    int64_t min_offset_at_us_ = 0;
    int64_t high_queue_since_us_ = 0;
    double last_queue_ms_ = 0;
    double recent_loss_ = 0;

    // Packet groups (5 ms burst window) and trendline estimator.
    Group cur_{}, prev_{};
    bool has_prev_ = false;
    bool skip_next_delta_ = false;
    std::deque<Point> trend_win_;
    int64_t first_arrival_us_ = -1;
    double accum_delay_ms_ = 0;
    double smoothed_delay_ms_ = 0;
    double prev_trend_ = 0;
    double threshold_ms_ = 12.5;
    int64_t last_threshold_us_ = 0;
    double overuse_time_ms_ = 0;
    int overuse_count_ = 0;
    int num_deltas_ = 0;
    Signal signal_ = Signal::Normal;

    // 1-second acknowledged receive rate and 1-second sent rate (for app-limited detection).
    std::deque<Sample> acks_;
    size_t ack_bytes_ = 0;
    std::deque<Sample> sents_;
    size_t sent_bytes_ = 0;

    // Best proven receive rate over the last 30 seconds.
    std::deque<Peak> best_30s_;
    int64_t last_best_at_us_ = 0;

    // AIMD rate controller and fast recovery state.
    Mode mode_ = Mode::Increase;
    bool seen_overuse_ = false;
    double recover_target_bps_ = 0;
    int64_t prev_overuse_us_ = 0;
    int64_t last_update_us_ = 0;
    int64_t last_decrease_us_ = 0;
    int64_t last_loss_drop_us_ = 0;
    int64_t hold_until_us_ = 0;
    int64_t normal_since_us_ = 0;
};
