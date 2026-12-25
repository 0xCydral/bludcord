#include "congestion.hpp"

#include <algorithm>
#include <cmath>

namespace {

constexpr int64_t kWrapUs = (int64_t(1) << 24) * 64000;
constexpr int64_t kSecond = 1000000;
constexpr int64_t kHalfMinute = 30 * kSecond;
constexpr int64_t kNowUs = 120000;   // the queue is the quickest packet of this time
constexpr double kFull = 20;         // ms of queue that are too many
constexpr double kFree = 10;         // ms up to which the line counts as free
constexpr double kLong = 60;         // ms that are drained in a hurry
constexpr int64_t kSureUs = 80000;   // so long it must last

} // namespace

void Congestion::reset(int natural_ceiling)
{
    {
        std::lock_guard lock(m_);
        natural_ = std::max(kMinRate, natural_ceiling);
    }
    restart();
}

void Congestion::restart()
{
    std::lock_guard lock(m_);
    history_.fill({});
    remb_ = queue_ = line_before_ = line_ = loss_ = 0;
    has_clock_ = false;
    sent_.clear();
    arrived_.clear();
    quickest_.clear();
    best_.clear();
    late_since_ = long_since_ = calm_since_ = climbed_at_ = cut_at_ = hold_until_ = feedback_at_ = counted_since_ = voice_cut_at_ = own_until_ = 0;
    cuts_ = seen_ = missing_ = voice_cuts_ = 0;
    set(kStartRate);
}

void Congestion::set_ceiling(int natural_ceiling)
{
    std::lock_guard lock(m_);
    natural_ = std::max(kMinRate, natural_ceiling);
    set(target_);
}

void Congestion::set_rtt(int rtt_ms)
{
    std::lock_guard lock(m_);
    rtt_ = std::clamp(rtt_ms, 5, 1000) * int64_t(1000);
}

int Congestion::ceiling() const
{
    // Never above 8 Mbit/s unless the server itself says that more is fine. Straight to a friend nobody else has a say, and it
    // goes to 25.
    double most = remb_ > kDefaultCeiling ? std::min(remb_, 25000000.0) : kDefaultCeiling;
    return std::max(kMinRate, int(std::min<double>(natural_, most)));
}

double Congestion::set(double bps)
{
    if (remb_ > 0) bps = std::min(bps, remb_ * 0.95);
    return target_ = std::clamp<double>(bps, kMinRate, ceiling());
}

void Congestion::on_sent(uint16_t seq, int64_t sent_us, size_t bytes)
{
    std::lock_guard lock(m_);
    history_[seq % history_.size()] = {sent_us, uint32_t(bytes), seq, true};
    sent_.push_back({sent_us, uint32_t(bytes)});
    while (sent_us - sent_.front().first > kSecond) sent_.pop_front();
}

int64_t Congestion::unwrap(int64_t raw)
{
    if (has_clock_ && raw - raw_ < -kWrapUs / 2) wraps_ += kWrapUs;
    else if (has_clock_ && raw - raw_ > kWrapUs / 2) wraps_ -= kWrapUs;
    if (!has_clock_) wraps_ = 0;
    has_clock_ = true;
    raw_ = raw;
    return wraps_ + raw;
}

double Congestion::arrived_bps(int64_t window) const
{
    if (arrived_.empty()) return 0;
    double bytes = 0;
    int64_t end = arrived_.back().at;
    for (auto a = arrived_.rbegin(); a != arrived_.rend() && end - a->at < window; ++a) bytes += a->bytes;
    return bytes * 8e6 / double(window);
}

// The encoder gives less than it may: then what arrives says nothing about the line.
bool Congestion::sending_less(int64_t now) const
{
    double bytes = 0;
    for (auto& [at, n] : sent_)
        if (now - at < kSecond) bytes += n;
    return bytes * 8 < target_ * 0.7;
}

double Congestion::least(int64_t now) const
{
    if (loss_ > 0.10 || (long_since_ && now - long_since_ > kSecond / 2)) return kMinRate;
    double best = 0;
    for (auto& [at, bps] : best_) best = std::max(best, bps);
    return (remb_ > 0 ? std::min(best, remb_) : best) * 0.3;
}

// How long packets wait now. False while too few came to say.
bool Congestion::measure_queue()
{
    if (arrived_.empty() || quickest_.empty()) return false;
    int64_t end = arrived_.back().at, took = INT64_MAX;
    int n = 0;
    for (auto a = arrived_.rbegin(); a != arrived_.rend(); ++a, ++n) {
        int64_t ago = end - a->at;
        if (ago > kNowUs && (n >= 5 || ago > 4 * kNowUs)) break;
        took = std::min(took, a->took);
    }
    if (n < 3) return false;
    int64_t empty = INT64_MAX;
    for (auto& q : quickest_) empty = std::min(empty, q.second);
    queue_ = double(took - empty) / 1000;
    return true;
}

void Congestion::on_twcc(const std::vector<Feedback::Arrival>& arrivals, int64_t now)
{
    std::lock_guard lock(m_);
    for (auto& a : arrivals) {
        ++seen_;
        if (!a.received) {
            ++missing_;
            continue;
        }
        auto& s = history_[a.seq % history_.size()];
        if (!s.valid || s.seq != a.seq || now - s.at > 10 * kSecond) continue;
        s.valid = false;
        int64_t at = unwrap(a.at_us), took = at - s.at;
        // The receiver has another clock now.
        if (!quickest_.empty() && std::abs(took - quickest_.back().second) > 5 * kSecond) quickest_.clear(), arrived_.clear();
        // Those that overtook others count from the newest one, so that the times only go up.
        if (!arrived_.empty()) at = std::max(at, arrived_.back().at);
        arrived_.push_back({at, took, s.bytes});
        if (quickest_.empty() || at - quickest_.back().first >= kSecond) quickest_.push_back({at, took});
        else quickest_.back().second = std::min(quickest_.back().second, took);
    }
    if (arrived_.empty()) return;
    feedback_at_ = now;
    int64_t end = arrived_.back().at;
    while (end - arrived_.front().at > kSecond) arrived_.pop_front();
    while (quickest_.size() > 1 && end - quickest_.front().first > kHalfMinute) quickest_.pop_front();

    if (!counted_since_) counted_since_ = now;
    if (loss_from_arrivals_ && seen_ >= 40 && now - counted_since_ >= kSecond / 2) {
        double fraction = double(missing_) / seen_;
        seen_ = missing_ = 0;
        counted_since_ = now;
        lost(fraction, now);
    }
    if (measure_queue()) judge(now);
}

void Congestion::judge(int64_t now)
{
    if (best_.empty() || now - best_.back().first > kSecond / 2) {
        best_.push_back({now, arrived_bps(kSecond)});
        while (now - best_.front().first > kHalfMinute) best_.pop_front();
    }
    if (queue_ <= 100) long_since_ = 0;
    else if (!long_since_) long_since_ = now;

    if (queue_ < kFull) {
        late_since_ = 0;
        if (queue_ < kFree) {
            cuts_ = 0;
            climb(now);
        }
        else {  // between free and full: neither
            if (calm_since_) calm_since_ += now - climbed_at_;
            climbed_at_ = now;
        }
        return;
    }
    calm_since_ = 0;
    climbed_at_ = now;
    if (!late_since_) late_since_ = now;
    if (now - late_since_ < kSureUs || now - cut_at_ < std::max<int64_t>(300000, rtt_)) return;

    // We woke late and caught up; that much waits only for a moment. What stays longer is the line all the same.
    if (now < own_until_ && queue_ < kLong && now - late_since_ < 2 * kSecond / 5) return;
    if (!cuts_) line_before_ = std::max(line_, target_);
    if (cuts_ >= 4 && now - late_since_ > 5 * kSecond / 2) {
        // Much slower for so long, and the packets are as late as before: it is not our queue. The way has
        // become longer, or somebody else fills the line. From now on this is the usual.
        int64_t took = INT64_MAX;
        for (auto& a : arrived_) took = std::min(took, a.took);
        quickest_ = {{arrived_.back().at, took}};
        line_ = line_before_;
        cuts_ = 0;
        return;
    }
    if (cuts_ >= 5) return;
    ++cuts_;
    cut_at_ = now;
    // While packets wait, what arrives is what the line carries.
    double comes = arrived_bps(kSecond * 2 / 5);
    if (queue_ < kLong && sending_less(now)) {
        line_ = std::max(line_, target_);
        set(target_ * 0.85);
        return;
    }
    line_ = comes;
    set(std::min(target_, std::max(comes * (queue_ > kLong ? 0.7 : 0.85), least(now))));
}

void Congestion::climb(int64_t now)
{
    if (!calm_since_) calm_since_ = climbed_at_ = now;
    double dt = std::min(double(now - climbed_at_) / 1e6, 0.3), calm = double(now - calm_since_) / 1e6;
    climbed_at_ = now;
    if (now < hold_until_) return;
    double next;
    if (!line_) next = target_ * std::pow(1.6, dt);  // it was never full: find out where it ends
    else if (target_ < line_ * 0.9) next = std::min(target_ * std::pow(1.8, dt), line_ * 0.9);
    else next = target_ * (1 + std::min(0.006 * std::pow(2.0, calm / 1.5), 0.4) * dt);  // carefully at first
    // What was never sent proves nothing: not far beyond what arrives now, or arrived lately. Twice as much must be
    // possible, though: an encoder slowed by a busy computer gives half, and would be allowed less and less.
    double proven = std::max<double>(arrived_bps(kSecond) * 2 + 300000, kStartRate);
    for (auto& [at, bps] : best_) proven = std::max(proven, bps);
    set(std::max(target_, std::min(next, proven)));
}

void Congestion::lost(double fraction, int64_t now)
{
    loss_ = fraction;
    // A line that loses a few packets while none of them waits is a poor line, not a full one.
    if (fraction > 0.05 || (fraction > 0.02 && queue_ > kFree)) hold_until_ = std::max(hold_until_, now + kSecond / 2);
    if (fraction <= 0.10 || now - cut_at_ < std::max<int64_t>(300000, rtt_)) return;
    double comes = arrived_bps(kSecond);
    line_ = target_;
    if (comes > 0 && !sending_less(now)) line_ = std::min(line_, comes);
    set(line_ * (1 - fraction / 2));
    cut_at_ = now;
}

void Congestion::on_loss(double fraction, int64_t now)
{
    std::lock_guard lock(m_);
    if (loss_from_arrivals_ && feedback_at_ && now - feedback_at_ < 3 * kSecond) return;
    lost(fraction, now);
    if (!loss_from_arrivals_) return;
    if (fraction > 0.02 || now < hold_until_) return;
    // Without arrival times there is only the loss and the voice call to go by, so more carefully.
    if (!sending_less(now)) set(target_ * (line_ && target_ > line_ * 0.85 ? 1.01 : 1.08));
}

void Congestion::on_remb(double bps, int64_t)
{
    if (bps <= 0) return;
    std::lock_guard lock(m_);
    remb_ = bps;
    set(target_);
}

void Congestion::on_voice_late(int64_t now)
{
    std::lock_guard lock(m_);
    if (now - voice_cut_at_ > 10 * kSecond) voice_cuts_ = 0;
    // Three times and no more while the share's own packets are quick: then the share is not why.
    bool free = feedback_at_ && now - feedback_at_ < 3 * kSecond && queue_ < kFree;
    if ((free && voice_cuts_ >= 3) || now - cut_at_ < std::max<int64_t>(300000, rtt_)) return;
    if (free) line_ = std::max(line_, target_);
    else if (!voice_cuts_) line_ = target_;
    ++voice_cuts_;
    cut_at_ = voice_cut_at_ = now;
    hold_until_ = now + kSecond;
    set(std::max(target_ * 0.85, least(now)));
}

void Congestion::on_own_delay(int64_t now, int64_t late_us)
{
    std::lock_guard lock(m_);
    own_until_ = std::max(own_until_, now + rtt_ + kNowUs + 2 * late_us);
}

int Congestion::target_bps() const
{
    std::lock_guard lock(m_);
    return int(target_);
}

int Congestion::pace_bps() const
{
    std::lock_guard lock(m_);
    // What waits in the line already goes first; so it is free again in half the time.
    if (queue_ > kLong) return int(std::max(target_ * 0.4, double(kMinRate)));
    // A little faster than the encoder, so that a large picture or a pause is made up for, but not past the server's word.
    double most = remb_ > 0 ? std::min<double>(ceiling(), remb_) : ceiling() * 1.1;
    // Nor far past what the line has carried: a slowed encoder's single pictures would pile up in it.
    if (best_.empty()) return int(std::min(target_ * 1.1, std::max(target_, most)));
    double carried = std::max(arrived_bps(kSecond), kStartRate / 1.25);
    for (auto& [at, bps] : best_) carried = std::max(carried, bps);
    return int(std::min({target_ * 1.1, std::max(target_, most), carried * 1.25}));
}

int Congestion::ceiling_bps() const
{
    std::lock_guard lock(m_);
    return ceiling();
}

double Congestion::queue_ms() const
{
    std::lock_guard lock(m_);
    return queue_;
}

bool LateVoice::note(int64_t rtt, int64_t now)
{
    if (last_.empty() || now - last_.back().first > 2 * kSecond) last_.clear(), late_since_ = 0;
    last_.push_back({now, rtt});
    while (now - last_.front().first > kSecond * 5 / 4) last_.pop_front();
    if (usual_.empty() || now - usual_.back().first >= 5 * kSecond) usual_.push_back({now, rtt});
    else usual_.back().second = std::min(usual_.back().second, rtt);
    while (now - usual_.front().first > 60 * kSecond) usual_.pop_front();
    int64_t usual = INT64_MAX, least = INT64_MAX;
    for (auto& [at, us] : usual_) usual = std::min(usual, us);
    for (auto& [at, us] : last_) least = std::min(least, us);
    if (last_.size() < 4 || least < usual + std::max<int64_t>(30000, usual / 2)) {
        late_since_ = 0;
        return false;
    }
    if (!late_since_) late_since_ = now;
    if (now - late_since_ > 8 * kSecond) usual_ = {{now, least}};  // no longer late, but the way it is
    return true;
}

void Pacer::clear()
{
    budget_ = 0;
    last_ = due_ = 0;
}

void Pacer::begin(int64_t now)
{
    budget_ = std::min(budget_ + bps_ * double(now - last_) / 8e6, 2400.0);
    last_ = due_ = now;
}

int64_t Pacer::tick(int64_t now, int bps)
{
    bps_ = bps;
    int64_t late = std::max<int64_t>(now - due_, 0);
    double dt = std::clamp(double(now - last_), 0.0, 40000.0);
    last_ = due_ = now;
    budget_ = std::min(budget_ + bps_ * dt / 8e6, bps_ * 0.040 / 8 + 1300);
    return late;
}

int64_t Pacer::wait_us(size_t bytes)
{
    int64_t us = std::clamp<int64_t>(int64_t((double(bytes) - budget_) * 8e6 / bps_), 500, 10000);
    due_ = last_ + us;
    return us;
}

void Pacer::spend(size_t bytes) { budget_ = std::max(budget_ - double(bytes), -4000.0); }
