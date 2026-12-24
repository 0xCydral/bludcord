#include "voice.hpp"

#include <algorithm>
#include <cmath>

#include "rtp.hpp"
#include "sound.hpp"

Voice::Voice()
{
    int err;
    opus_ = opus_decoder_create(kRate, 2, &err);
}

Voice::~Voice() { opus_decoder_destroy(opus_); }

void Voice::packet(uint16_t seq16, uint32_t time, const uint8_t* opus, size_t size, int64_t now)
{
    if (size == 0 || size > 4000) return;
    std::lock_guard lock(m_);
    int64_t seq = last_ < 0 ? seq16 + 65536 : unwrap(seq16, last_);
    if (last_ >= 0 && std::abs(seq - last_) > 1000) {  // they started anew
        waiting_.clear();
        playing_ = false;
        timed_ = false;
        seq = seq16 + 65536;
    }
    if (playing_ && seq < next_) {
        late_ = std::min(200.0, late_ + 10);
        return;
    }

    double way = double(now) / 1000 - double(int32_t(time)) / 48;
    if (!timed_ || way < base_ || way > base_ + 2000) base_ = way;
    timed_ = true;
    late_ = std::max(late_ * 0.998, std::min(200.0, way - base_));
    base_ += 0.01;

    if (waiting_.empty() && !playing_) first_at_ = now;
    last_ = std::max(last_, seq);
    waiting_.try_emplace(seq, Packet{time, Bytes(opus, opus + size)});
    if (waiting_.size() > 100) waiting_.erase(waiting_.begin());
}

void Voice::decode_next()
{
    pcm_.clear();
    at_ = 0;
    auto it = waiting_.begin();
    if (it != waiting_.end() && it->first > next_ + 25) next_ = it->first;  // a hole nobody can fill
    float* out;
    auto room = [&](int samples) {
        pcm_.resize(size_t(samples) * 2);
        return pcm_.data();
    };
    int n = 0;
    if (it != waiting_.end() && it->first == next_) {
        auto& d = it->second.data;
        ending_ = is_silence(d.data(), d.size());
        out = room(5760);
        n = opus_decode_float(opus_, d.data(), int(d.size()), out, 5760, 0);
        if (n > 0) length_ = n;
        waiting_.erase(it);
        missed_ = 0;
        ++next_;
    }
    else if (it != waiting_.end()) {
        out = room(length_);
        auto& d = it->second.data;
        n = opus_decode_float(opus_, it->first == next_ + 1 ? d.data() : nullptr,
                              it->first == next_ + 1 ? int(d.size()) : 0, out, length_, it->first == next_ + 1);
        ++missed_;
        ++next_;
    }
    else if (!ending_ && missed_ < 5) {
        // Nothing has come: make a little up. It does not count as a number passed over, for the
        // packet may merely be late.
        out = room(length_);
        n = opus_decode_float(opus_, nullptr, 0, out, length_, 0);
        if (++missed_ == 1) late_ = std::min(200.0, late_ + 20);
    }
    else playing_ = false;
    pcm_.resize(n > 0 ? size_t(n) * 2 : 0);
    // What a stranger's packet decodes to can be far too loud, or no number at all.
    for (float& v : pcm_) v = std::isfinite(v) ? std::clamp(v, -1.0f, 1.0f) : 0.0f;
    if (n <= 0 && playing_) pcm_.assign(size_t(length_) * 2, 0.0f);
}

void Voice::mix(float* out, int frames, float gain, double* energy)
{
    std::lock_guard lock(m_);
    size_t need = size_t(frames) * 2;
    while (need > 0) {
        if (at_ == pcm_.size()) {
            double target = std::clamp(late_ + 20, 40.0, 220.0);
            double has = double(waiting_.size()) * length_ / 48;
            if (!playing_) {
                pcm_.clear();
                at_ = 0;
                if (waiting_.empty()) return;
                if (has < target && double(now_us() - first_at_) / 1000 < target) return;
                playing_ = true;
                ending_ = false;
                missed_ = 0;
                next_ = waiting_.begin()->first;
            }
            if (has > target + 80) {
                if (++fat_ > 40) {
                    fat_ = 0;
                    if (waiting_.begin()->first == next_) ++next_;
                    waiting_.erase(waiting_.begin());
                }
            }
            else fat_ = 0;
            decode_next();
            if (pcm_.empty()) continue;
        }
        size_t n = std::min(need, pcm_.size() - at_);
        const float* from = pcm_.data() + at_;
        if (energy) {
            double e = *energy;
            for (size_t i = 0; i < n; ++i) e += double(from[i]) * from[i];
            *energy = e;
        }
        if (gain > 0)
            for (size_t i = 0; i < n; ++i) out[i] += from[i] * gain;
        out += n;
        at_ += n;
        need -= n;
    }
}
