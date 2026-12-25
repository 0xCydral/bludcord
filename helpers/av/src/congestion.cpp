#include "congestion.hpp"

#include <algorithm>
#include <cmath>

#include "util.hpp"

namespace {

constexpr int64_t kTwccWrapUs = (int64_t(1) << 24) * 64000LL;  // 1073.74 s
constexpr int64_t kBurstUs = 5000;                           // 5 ms packet group window
constexpr size_t kTrendWindow = 20;
constexpr double kSmoothing = 0.9;
constexpr double kThresholdGain = 4.0;
constexpr double kOveruseTimeMs = 50.0;                      // sustained overuse window (ms)
constexpr double kUpGain = 0.004;
constexpr double kDownGain = 0.039;
constexpr int64_t kAckWindowUs = 1000000;                    // 1.0 s acknowledged receive-rate window
constexpr int64_t kSentWindowUs = 1000000;                   // 1.0 s sent-rate window
constexpr int64_t kBestWindowUs = 30000000;                  // 30 s best proven rate window

} // namespace

Congestion::Congestion() = default;

void Congestion::reset(int natural_ceiling)
{
    std::lock_guard lock(m_);
    history_.fill({});
    natural_ceiling_ = std::max(kMinRate, natural_ceiling);
    remb_bps_ = 0;
    int cap = effective_ceiling_locked();
    target_bps_ = std::min(cap, kStartRate);
    has_recv_clock_ = false;
    last_raw_recv_ = 0;
    recv_wrap_offset_ = 0;
    has_min_offset_ = false;
    min_offset_us_ = 0;
    min_offset_at_us_ = 0;
    high_queue_since_us_ = 0;
    last_queue_ms_ = 0;
    recent_loss_ = 0;
    cur_ = {};
    prev_ = {};
    has_prev_ = false;
    skip_next_delta_ = false;
    trend_win_.clear();
    first_arrival_us_ = -1;
    accum_delay_ms_ = 0;
    smoothed_delay_ms_ = 0;
    prev_trend_ = 0;
    threshold_ms_ = 12.5;
    last_threshold_us_ = 0;
    overuse_time_ms_ = 0;
    overuse_count_ = 0;
    num_deltas_ = 0;
    signal_ = Signal::Normal;
    acks_.clear();
    ack_bytes_ = 0;
    sents_.clear();
    sent_bytes_ = 0;
    best_30s_.clear();
    last_best_at_us_ = 0;
    mode_ = Mode::Increase;
    seen_overuse_ = false;
    recover_target_bps_ = 0;
    prev_overuse_us_ = 0;
    last_update_us_ = 0;
    last_decrease_us_ = 0;
    last_loss_drop_us_ = 0;
    hold_until_us_ = 0;
    normal_since_us_ = 0;
}

void Congestion::set_ceiling(int natural_ceiling)
{
    std::lock_guard lock(m_);
    natural_ceiling_ = std::max(kMinRate, natural_ceiling);
    int cap = effective_ceiling_locked();
    if (target_bps_ > cap) target_bps_ = cap;
    if (recover_target_bps_ > cap) recover_target_bps_ = cap;
}

void Congestion::set_rtt(int rtt_ms)
{
    std::lock_guard lock(m_);
    rtt_ms_ = std::clamp(rtt_ms, 5, 1000);
}

int Congestion::effective_ceiling_locked() const
{
    // Never above 8 Mbit/s unless the server itself names a higher REMB ceiling (direct sharing goes to 25).
    int cap = std::min(natural_ceiling_, kDefaultCeiling);
    if (remb_bps_ > kDefaultCeiling) cap = std::min(natural_ceiling_, int(std::min(remb_bps_, 25000000.0)));
    return std::max(kMinRate, cap);
}

void Congestion::on_sent(uint16_t transport_seq, int64_t sent_us, size_t wire_bytes)
{
    std::lock_guard lock(m_);
    history_[transport_seq % kHistory] = {transport_seq, sent_us, wire_bytes, true};
    sents_.push_back({sent_us, wire_bytes});
    sent_bytes_ += wire_bytes;
    while (!sents_.empty() && sent_us - sents_.front().at_us > kSentWindowUs) {
        sent_bytes_ -= sents_.front().bytes;
        sents_.pop_front();
    }
}

int64_t Congestion::unwrap_recv(int64_t raw_us)
{
    int64_t mod = raw_us % kTwccWrapUs;
    if (mod < 0) mod += kTwccWrapUs;
    if (!has_recv_clock_) {
        has_recv_clock_ = true;
        last_raw_recv_ = mod;
        recv_wrap_offset_ = 0;
        return mod;
    }
    int64_t diff = mod - last_raw_recv_;
    if (diff < -kTwccWrapUs / 2) recv_wrap_offset_ += kTwccWrapUs;
    else if (diff > kTwccWrapUs / 2) recv_wrap_offset_ -= kTwccWrapUs;
    last_raw_recv_ = mod;
    return recv_wrap_offset_ + mod;
}

double Congestion::acked_bps_locked() const
{
    if (acks_.size() < 8) return 0;
    int64_t span = acks_.back().at_us - acks_.front().at_us;
    if (span < 180000) return 0;  // need enough span for a steady rate
    size_t bytes = ack_bytes_ - acks_.front().bytes;
    return double(bytes) * 8e6 / double(span);
}

double Congestion::acked_short_bps_locked() const
{
    if (acks_.size() < 8) return 0;
    int64_t end = acks_.back().at_us;
    size_t bytes = 0;
    int64_t start = end;
    int count = 0;
    for (auto it = acks_.rbegin(); it != acks_.rend(); ++it) {
        if (end - it->at_us > 300000 && count >= 8) break;
        start = it->at_us;
        bytes += it->bytes;
        ++count;
    }
    int64_t span = end - start;
    if (count < 8 || span < 80000) return 0;
    bytes -= acks_[acks_.size() - size_t(count)].bytes;
    return double(bytes) * 8e6 / double(span);
}

double Congestion::sent_bps_locked(int64_t now_us) const
{
    if (sents_.size() < 8) return 0;
    int64_t span = std::max(now_us, sents_.back().at_us) - sents_.front().at_us;
    if (span < 250000) return 0;
    size_t bytes = sent_bytes_ - sents_.front().bytes;
    return double(bytes) * 8e6 / double(span);
}

void Congestion::record_best_locked(int64_t now_us, double acked_bps)
{
    if (acked_bps <= 0 || acks_.size() < 15 || recent_loss_ > 0.05) return;
    if (last_best_at_us_ && now_us - last_best_at_us_ < 250000) return;
    last_best_at_us_ = now_us;
    best_30s_.push_back({now_us, acked_bps});
    while (!best_30s_.empty() && now_us - best_30s_.front().at_us > kBestWindowUs) best_30s_.pop_front();
}

double Congestion::best_rate_30s_locked(int64_t now_us) const
{
    double best = 0;
    for (auto& p : best_30s_)
        if (now_us - p.at_us <= kBestWindowUs && p.bps > best) best = p.bps;
    return best;
}

bool Congestion::severe_congestion_locked(int64_t now_us) const
{
    if (recent_loss_ > 0.10) return true;
    return high_queue_since_us_ > 0 && now_us - high_queue_since_us_ >= 500000;
}

void Congestion::update_trend(double send_delta_ms, double recv_delta_ms, int64_t recv_us)
{
    double delay_delta = recv_delta_ms - send_delta_ms;
    // Reject single-group scheduling jumps; real link queuing builds smoothly across consecutive groups.
    if (send_delta_ms <= 0 || send_delta_ms > 80.0 || recv_delta_ms > 120.0 || std::abs(delay_delta) > 80.0) return;

    if (first_arrival_us_ < 0) first_arrival_us_ = recv_us;
    double arrival_ms = double(recv_us - first_arrival_us_) / 1000.0;

    ++num_deltas_;
    accum_delay_ms_ += delay_delta;
    smoothed_delay_ms_ = kSmoothing * smoothed_delay_ms_ + (1.0 - kSmoothing) * accum_delay_ms_;
    trend_win_.push_back({arrival_ms, smoothed_delay_ms_});
    if (trend_win_.size() > kTrendWindow) trend_win_.pop_front();

    double trend = prev_trend_;
    if (trend_win_.size() >= 6) {
        double sum_x = 0, sum_y = 0;
        for (auto& pt : trend_win_) {
            sum_x += pt.arrival_ms;
            sum_y += pt.smoothed_ms;
        }
        double mx = sum_x / double(trend_win_.size());
        double my = sum_y / double(trend_win_.size());
        double num = 0, den = 0;
        for (auto& pt : trend_win_) {
            double dx = pt.arrival_ms - mx;
            num += dx * (pt.smoothed_ms - my);
            den += dx * dx;
        }
        if (den > 1e-6) trend = num / den;
    }

    double modified = std::min(num_deltas_, 60) * trend * kThresholdGain;
    double dt_ms = last_threshold_us_ ? std::clamp(double(recv_us - last_threshold_us_) / 1000.0, 0.0, 100.0) : recv_delta_ms;
    last_threshold_us_ = recv_us;

    if (modified > threshold_ms_) {
        overuse_time_ms_ += std::min(recv_delta_ms, 30.0);
        ++overuse_count_;
        if (overuse_time_ms_ >= kOveruseTimeMs && overuse_count_ >= 3 && trend >= prev_trend_) {
            signal_ = Signal::Overuse;
            overuse_time_ms_ = 0;
            overuse_count_ = 0;
        }
    }
    else if (modified < -threshold_ms_) {
        overuse_time_ms_ = 0;
        overuse_count_ = 0;
        signal_ = Signal::Underuse;
    }
    else {
        overuse_time_ms_ = 0;
        overuse_count_ = 0;
        signal_ = Signal::Normal;
    }
    prev_trend_ = trend;

    double abs_m = std::abs(modified);
    if (abs_m <= threshold_ms_ + 15.0) {
        double k = abs_m < threshold_ms_ ? kDownGain : kUpGain;
        threshold_ms_ = std::clamp(threshold_ms_ + k * (abs_m - threshold_ms_) * dt_ms, 12.5, 25.0);
    }
}

void Congestion::apply_signal(Signal sig, int64_t now_us)
{
    int cap = effective_ceiling_locked();
    if (!last_update_us_) last_update_us_ = now_us;
    double dt = std::clamp(double(now_us - last_update_us_) / 1e6, 0.0, 1.0);
    last_update_us_ = now_us;

    double acked = acked_bps_locked();
    double sent = sent_bps_locked(now_us);
    record_best_locked(now_us, acked);
    bool severe = severe_congestion_locked(now_us);
    double best30 = best_rate_30s_locked(now_us);
    double floor_bps = severe ? double(kMinRate) : std::max(double(kMinRate), best30 * 0.30);

    if (sig == Signal::Overuse) {
        // When the encoder delivers meaningfully less than allowed, local CPU/content pauses
        // must not drag the bandwidth estimate down unless queuing or loss is truly severe.
        bool app_limited = !severe && sent > 0 && sent < target_bps_ * 0.72;
        if (app_limited) {
            accum_delay_ms_ = smoothed_delay_ms_ = 0;
            trend_win_.clear();
            return;
        }
        seen_overuse_ = true;
        normal_since_us_ = 0;
        int64_t cooldown = std::max<int64_t>(300000, int64_t(rtt_ms_) * 1000);
        if (now_us - last_decrease_us_ >= cooldown) {
            // If a real step-down is confirmed (queue > 45 ms and short receive rate well below target)
            // or overuse repeats quickly at a lower rate, adapt recovery target to the new link capacity;
            // otherwise remember where we were so a transient glitch recovers within 3 s.
            double ack_short = acked_short_bps_locked();
            if (last_queue_ms_ > 45.0 && ack_short > 0 && ack_short < target_bps_ * 0.75) {
                recover_target_bps_ = ack_short * 1.05;
            }
            else if (prev_overuse_us_ && now_us - prev_overuse_us_ < 3000000 && acked > 0 && acked < recover_target_bps_ * 0.85) {
                recover_target_bps_ = std::max(target_bps_, acked * 1.10);
            }
            else {
                recover_target_bps_ = std::max(recover_target_bps_, target_bps_);
            }
            prev_overuse_us_ = now_us;

            // GCC decrease: never drop below 85% of what actually arrived in the last second,
            // and never below 30% of the best rate in the last 30 s unless loss > 10% or long queue.
            // When a standing queue is actively building (> 35 ms, e.g. a sharp step-down), use the
            // 300 ms receive rate so we drain the queue within 2 s; when queue is small, trim gently
            // so a busy-PC jitter blip does not dump throughput.
            double cand = target_bps_ * 0.87;
            if (acked > 0 && acks_.size() >= 15) {
                if (last_queue_ms_ > 35.0 || severe) {
                    double ref_acked = (last_queue_ms_ > 35.0 && ack_short > 0) ? std::min(acked, ack_short) : acked;
                    cand = std::min(target_bps_ * 0.85, ref_acked * 0.85);
                }
                else {
                    cand = std::max(cand, acked * 0.85);
                }
            }
            target_bps_ = std::clamp(std::max(cand, floor_bps), double(kMinRate), double(cap));
            last_decrease_us_ = now_us;
            accum_delay_ms_ = smoothed_delay_ms_ = 0;
            trend_win_.clear();
        }
        mode_ = Mode::Decrease;
        return;
    }

    if (sig == Signal::Underuse) {
        normal_since_us_ = 0;
        mode_ = Mode::Hold;
        return;
    }

    // Normal: leave Decrease/Hold and climb cleanly when not held by recent loss or a voice spike.
    if (mode_ == Mode::Decrease || mode_ == Mode::Hold) {
        mode_ = Mode::Increase;
        normal_since_us_ = now_us;
    }
    if (!normal_since_us_) normal_since_us_ = now_us;
    if (now_us < hold_until_us_) return;

    double rec_cap = std::min<double>(cap, recover_target_bps_);
    if (!seen_overuse_) {
        // Free-line startup: climb ~1.5x/s so 2.5 Mbit/s reaches 8 Mbit/s well inside 10 s.
        double next = target_bps_ * std::pow(1.5, dt);
        if (acked > 0) next = std::min(next, std::max(target_bps_ * 1.10, acked * 1.65 + 400000.0));
        target_bps_ = std::clamp(next, double(kMinRate), double(cap));
    }
    else if (rec_cap > 0 && target_bps_ < rec_cap * 0.90) {
        // Fast recovery after a drop when delay is calm: reach 90% of pre-drop rate within < 3 s.
        double next = std::min(target_bps_ * std::pow(1.55, dt), rec_cap * 0.92);
        if (acked > 0) next = std::min(next, std::max(target_bps_ * 1.15, acked * 1.80 + 500000.0));
        target_bps_ = std::clamp(next, double(kMinRate), double(cap));
    }
    else {
        // Gentle probe above 90% of previous peak so we use >= 75-85% of the line without queuing.
        double steady_secs = double(now_us - normal_since_us_) / 1e6;
        double rate_up = steady_secs > 1.5 ? target_bps_ * 0.10 : target_bps_ * 0.08;
        double next = target_bps_ + std::max(rate_up, 35000.0) * dt;
        if (acked > 0) next = std::min(next, std::max(target_bps_ * 1.07, acked * 1.45 + 300000.0));
        target_bps_ = std::clamp(next, double(kMinRate), double(cap));
        if (target_bps_ > recover_target_bps_) recover_target_bps_ = target_bps_;
    }

    if (remb_bps_ > 0) target_bps_ = std::min(target_bps_, remb_bps_ * 0.95);
    target_bps_ = std::clamp(target_bps_, double(kMinRate), double(cap));
}

void Congestion::on_twcc(const std::vector<Feedback::Arrival>& arrivals, int64_t now_us)
{
    if (arrivals.empty()) return;
    std::lock_guard lock(m_);

    int seen = 0, lost = 0;
    bool got_signal = false;
    Signal worst = Signal::Normal;

    for (auto& a : arrivals) {
        ++seen;
        if (!a.received) {
            ++lost;
            continue;
        }
        auto& sent = history_[a.seq % kHistory];
        if (!sent.valid || sent.seq != a.seq) continue;
        if (now_us - sent.sent_us > 10000000 || now_us < sent.sent_us) continue;

        int64_t recv_us = unwrap_recv(a.at_us);

        // Track minimum one-way clock offset to estimate standing queue depth independently of trend.
        int64_t offset = recv_us - sent.sent_us;
        if (!has_min_offset_ || offset < min_offset_us_) {
            has_min_offset_ = true;
            min_offset_us_ = offset;
            min_offset_at_us_ = now_us;
        }
        else if (now_us - min_offset_at_us_ > 1000000) {
            // Very slow upward drift (0.2 ms/s) absorbs clock skew without masking a standing queue.
            int64_t secs = (now_us - min_offset_at_us_) / 1000000;
            min_offset_us_ = std::min(offset, min_offset_us_ + secs * 200);
            min_offset_at_us_ = now_us;
        }
        last_queue_ms_ = double(offset - min_offset_us_) / 1000.0;
        if (last_queue_ms_ > 100.0) {
            if (!high_queue_since_us_) high_queue_since_us_ = now_us;
        }
        else if (last_queue_ms_ <= 85.0) {
            high_queue_since_us_ = 0;
        }

        // Update 1-second acknowledged receive bitrate window.
        if (acks_.empty() || recv_us >= acks_.back().at_us) {
            acks_.push_back({recv_us, sent.bytes});
            ack_bytes_ += sent.bytes;
            while (!acks_.empty() && recv_us - acks_.front().at_us > kAckWindowUs) {
                ack_bytes_ -= acks_.front().bytes;
                acks_.pop_front();
            }
        }

        // Group packets into 5 ms send bursts (draft-ietf-rmcat-gcc §5.1).
        if (!cur_.open) {
            cur_ = {sent.sent_us, sent.sent_us, recv_us, recv_us, sent.bytes, 1, true};
            continue;
        }
        if (sent.sent_us < cur_.first_send) continue;  // out-of-order send time
        bool in_burst = (sent.sent_us - cur_.first_send <= kBurstUs)
            || ((recv_us - cur_.last_recv <= kBurstUs) && ((recv_us - cur_.last_recv) - (sent.sent_us - cur_.last_send) < 0)
                && (recv_us - cur_.first_recv <= 100000));
        if (in_burst) {
            if (sent.sent_us >= cur_.last_send) cur_.last_send = sent.sent_us;
            if (recv_us >= cur_.last_recv) cur_.last_recv = recv_us;
            cur_.bytes += sent.bytes;
            ++cur_.count;
            continue;
        }

        // Close current group and filter out local CPU stalls, post-stall bursts, and late feedback.
        if (has_prev_) {
            double inter_send_gap = double(cur_.first_send - prev_.last_send) / 1000.0;
            double cur_send_span = double(cur_.last_send - cur_.first_send) / 1000.0;
            double send_d = double(cur_.last_send - prev_.last_send) / 1000.0;
            double recv_d = double(cur_.last_recv - prev_.last_recv) / 1000.0;
            bool stalled = inter_send_gap > 100.0 || cur_send_span > 25.0 || send_d > 120.0 || recv_d > 140.0
                || std::abs(recv_d - send_d) > 80.0;
            if (stalled) {
                // Skip this stalled group and the immediate post-stall burst drain so local pauses
                // never masquerade as a filling network queue.
                overuse_time_ms_ = 0;
                overuse_count_ = 0;
                skip_next_delta_ = true;
            }
            else if (skip_next_delta_) {
                skip_next_delta_ = false;
            }
            else {
                update_trend(send_d, recv_d, cur_.last_recv);
                got_signal = true;
                if (signal_ == Signal::Overuse) worst = Signal::Overuse;
                else if (signal_ == Signal::Underuse && worst == Signal::Normal) worst = Signal::Underuse;
            }
        }
        prev_ = cur_;
        has_prev_ = true;
        cur_ = {sent.sent_us, sent.sent_us, recv_us, recv_us, sent.bytes, 1, true};
    }

    if (seen >= 20 && loss_from_arrivals_) {
        double frac = double(lost) / double(seen);
        recent_loss_ = recent_loss_ * 0.5 + frac * 0.5;
        int64_t cooldown = std::max<int64_t>(300000, int64_t(rtt_ms_) * 1000);
        if (frac > 0.10 && now_us - last_loss_drop_us_ > 500000 && now_us - last_decrease_us_ >= cooldown) {
            double acked = acked_bps_locked();
            double ref = (acked > 0 && acks_.size() >= 15) ? std::max(acked * 0.85, std::min(target_bps_, acked)) : target_bps_;
            recover_target_bps_ = std::max(recover_target_bps_, target_bps_);
            target_bps_ = std::clamp(ref * (1.0 - 0.5 * frac), double(kMinRate), double(effective_ceiling_locked()));
            last_loss_drop_us_ = last_decrease_us_ = now_us;
            hold_until_us_ = std::max(hold_until_us_, now_us + 800000);
            seen_overuse_ = true;
        }
        else if (frac > 0.02) {
            hold_until_us_ = std::max(hold_until_us_, now_us + 400000);
        }
    }

    if (got_signal) apply_signal(worst, now_us);
    else if (seen > 0) apply_signal(Signal::Normal, now_us);
<<<<<<< HEAD

    if (seen >= 20 && loss_from_arrivals_) {
        double frac = double(lost) / double(seen);
        if (frac > 0.10 && now_us - last_loss_drop_us_ > 500000) {
            double acked = acked_bps_locked();
            double ref = acked > 0 ? std::min(target_bps_, acked) : target_bps_;
            target_bps_ = std::clamp(ref * (1.0 - 0.5 * frac), double(kMinRate), double(effective_ceiling_locked()));
            last_loss_drop_us_ = now_us;
            hold_until_us_ = std::max(hold_until_us_, now_us + 1000000);
            seen_overuse_ = true;
        }
        else if (frac > 0.02) {
            hold_until_us_ = std::max(hold_until_us_, now_us + 500000);
        }
    }
=======
>>>>>>> picture
}

void Congestion::on_loss(double fraction, int64_t now_us)
{
    std::lock_guard lock(m_);
    recent_loss_ = fraction;
    int cap = effective_ceiling_locked();
    int64_t cooldown = std::max<int64_t>(300000, int64_t(rtt_ms_) * 1000);
    if (fraction > 0.10 && now_us - last_loss_drop_us_ > 500000 && now_us - last_decrease_us_ >= cooldown) {
        double acked = acked_bps_locked();
        double ref = (acked > 0 && acks_.size() >= 15) ? std::max(acked * 0.85, std::min(target_bps_, acked)) : target_bps_;
        recover_target_bps_ = std::max(recover_target_bps_, target_bps_);
        target_bps_ = std::clamp(ref * (1.0 - 0.5 * fraction), double(kMinRate), double(cap));
        last_loss_drop_us_ = last_decrease_us_ = now_us;
        hold_until_us_ = std::max(hold_until_us_, now_us + 800000);
        seen_overuse_ = true;
    }
    else if (fraction > 0.02) {
        hold_until_us_ = std::max(hold_until_us_, now_us + 400000);
    }
}

void Congestion::on_remb(double bps, int64_t)
{
    if (bps <= 0) return;
    std::lock_guard lock(m_);
    remb_bps_ = bps;
    int cap = effective_ceiling_locked();
    target_bps_ = std::clamp(std::min(target_bps_, bps * 0.95), double(kMinRate), double(cap));
    if (recover_target_bps_ > target_bps_) recover_target_bps_ = target_bps_;
}

void Congestion::on_voice_spike(double excess_ms, int64_t now_us)
{
    std::lock_guard lock(m_);
    int cap = effective_ceiling_locked();
    int64_t cooldown = std::max<int64_t>(350000, int64_t(rtt_ms_) * 1000);
    if (now_us - last_decrease_us_ < cooldown) return;
    double acked = acked_bps_locked();
    double sent = sent_bps_locked(now_us);
    // If the encoder is barely sending (app-limited) and excess is modest, do not collapse the estimate.
    if (excess_ms < 80.0 && sent > 0 && sent < target_bps_ * 0.55) return;
    double best30 = best_rate_30s_locked(now_us);
    bool severe = severe_congestion_locked(now_us) || excess_ms >= 90.0;
    double floor_bps = severe ? double(kMinRate) : std::max(double(kMinRate), best30 * 0.30);
    double cut = excess_ms > 80.0 ? 0.65 : 0.78;
    recover_target_bps_ = std::max(recover_target_bps_, target_bps_);
    double base = (acked > 0 && acks_.size() >= 15) ? std::max(acked * 0.85, std::min(target_bps_, acked)) : target_bps_;
    double next = base * cut;
    if (!severe && acked > 0 && acks_.size() >= 15) next = std::max(next, acked * 0.85);
    target_bps_ = std::clamp(std::max(next, floor_bps), double(kMinRate), double(cap));
    last_decrease_us_ = now_us;
    hold_until_us_ = std::max(hold_until_us_, now_us + 800000);
    seen_overuse_ = true;
    mode_ = Mode::Hold;
    accum_delay_ms_ = smoothed_delay_ms_ = 0;
    trend_win_.clear();
}

int Congestion::target_bps() const
{
    std::lock_guard lock(m_);
    return int(std::clamp(target_bps_, double(kMinRate), double(effective_ceiling_locked())));
}

int Congestion::pacing_bps() const
{
    std::lock_guard lock(m_);
    double factor = !seen_overuse_ ? 1.15 : (mode_ == Mode::Increase ? 1.05 : 0.98);
    double p = target_bps_ * factor;
    int cap = effective_ceiling_locked();
    return int(std::clamp(p, 250000.0, double(cap) * 1.15));
}

int Congestion::ceiling_bps() const
{
    std::lock_guard lock(m_);
    return effective_ceiling_locked();
}
