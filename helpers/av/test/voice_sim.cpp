// One person's voice in made-up time: clocks that differ, late and lost packets, and what is heard of it.
// c++ -std=c++20 -O2 -I ../src voice_sim.cpp ../src/voice.cpp -lopus -o voice_sim && ./voice_sim
#include <cmath>
#include <cstdio>
#include <map>
#include <random>

#include "voice.hpp"

int64_t g_now = 1000000;
int64_t now_us() { return g_now; }

namespace {

struct Case {
    const char* name;
    double drift = 0;     // of their clock, in millionths
    double jitter = 0;    // ms, on average
    double loss = 0;
    double worse_at = 1e9, worse = 0;  // from this second on so many ms more jitter
    double most_delay = 60, most_bad = 0;
    int most_made_up = 0;  // of 3150 packets; what the packet after brings back does not count
};

struct Result {
    double delay, longest, start;
    int bad;
    Voice::Counts n;
};

// A sine must stay one: `bad` counts the hundredths of a second that are not.
Result run(const Case& c, int secs)
{
    std::mt19937 rng(7);
    std::exponential_distribution<double> ex(1);
    std::uniform_real_distribution<double> any(0, 1);
    int err;
    auto enc = opus_encoder_create(48000, 2, OPUS_APPLICATION_VOIP, &err);
    opus_encoder_ctl(enc, OPUS_SET_BITRATE(96000));
    opus_encoder_ctl(enc, OPUS_SET_FORCE_CHANNELS(1));
    opus_encoder_ctl(enc, OPUS_SET_INBAND_FEC(1));
    opus_encoder_ctl(enc, OPUS_SET_PACKET_LOSS_PERC(int(c.loss * 100)));
    Voice v;
    std::multimap<int64_t, std::pair<uint16_t, Bytes>> way;
    double phase = 0, held = 0, longest = 0, first = -1;
    int64_t made = 0, looked = 0;
    int bad = 0;
    double z1 = 0, z2 = 0;
    // 230: a packet of 20 ms is no whole number of swings, so that one left out is seen.
    const double w = 2 * M_PI * 230 / 48000, k = 2 * std::cos(w);
    for (int64_t tick = 0; tick < secs * 100; ++tick) {
        g_now = 1000000 + tick * 10000;
        while (double(made) * 20000 * (1 + c.drift / 1e6) <= double(tick) * 10000) {
            float pcm[1920];
            for (int i = 0; i < 960; ++i, phase += w) pcm[2 * i] = pcm[2 * i + 1] = 0.3f * float(std::sin(phase));
            Bytes b(1275);
            b.resize(size_t(opus_encode_float(enc, pcm, 960, b.data(), 1275)));
            double jitter = c.jitter + (double(tick) / 100 > c.worse_at ? c.worse : 0);
            if (any(rng) >= c.loss) way.emplace(g_now + 20000 + int64_t(ex(rng) * jitter * 1000), std::pair{uint16_t(made), b});
            ++made;
        }
        while (!way.empty() && way.begin()->first <= g_now) {
            auto& [seq, b] = way.begin()->second;
            v.packet(seq, uint32_t(seq) * 960, b.data(), b.size(), way.begin()->first);
            way.erase(way.begin());
        }
        float out[960] = {};
        v.mix(out, 480, 1);
        if (first < 0 && std::abs(out[958]) + std::abs(out[700]) > 0.01f) first = double(tick) * 10;
        if (tick < 300) {
            for (int i = 0; i < 480; ++i) z2 = z1, z1 = out[2 * i];
            continue;
        }
        // What a sine of this pitch would not do: x[n] = k x[n-1] - x[n-2].
        double off = 0;
        for (int i = 0; i < 480; ++i) {
            off = std::max(off, std::abs(out[2 * i] - (k * z1 - z2)));
            z2 = z1, z1 = out[2 * i];
        }
        bad += off > 0.01;
        double h = v.held_ms();
        held += h, longest = std::max(longest, h), ++looked;
    }
    opus_encoder_destroy(enc);
    return {held / double(looked), longest, first, bad, v.counts()};
}

} // namespace

int main()
{
    const Case cases[] = {
        {.name = "calm line", .most_delay = 32},
        {.name = "their clock 100 ppm faster", .drift = -100, .most_delay = 36},
        {.name = "their clock 100 ppm slower", .drift = 100, .most_delay = 36},
        {.name = "their clock 1000 ppm slower", .drift = 1000, .most_delay = 36},
        {.name = "3 ms uneven", .jitter = 3, .most_delay = 60, .most_bad = 0.002},
        {.name = "10 ms uneven", .jitter = 10, .most_delay = 110, .most_bad = 0.005, .most_made_up = 2},
        {.name = "worse after 20 s", .worse_at = 20, .worse = 12, .most_delay = 110, .most_bad = 0.01, .most_made_up = 3},
        {.name = "2% lost", .loss = 0.02, .most_delay = 60, .most_bad = 0.1, .most_made_up = 6},
        {.name = "5% lost, 5 ms uneven", .jitter = 5, .loss = 0.05, .most_delay = 90, .most_bad = 0.2, .most_made_up = 20},
    };
    bool good = true;
    for (auto& c : cases) {
        Result r = run(c, 63);
        bool ok = r.delay <= c.most_delay && r.bad <= c.most_bad * 6000 && r.n.made_up <= c.most_made_up;
        good &= ok;
        printf("%s %-28s heard after %3.0f ms, held %5.1f ms, most %5.1f, %4d of 6000 parts not clean; packets made up %3d, brought back %3d, thrown away %d; stretched %d times\n", ok ? "ok  " : "FAIL", c.name, r.start, r.delay, r.longest,
               r.bad, r.n.made_up, r.n.repaired, r.n.dropped, r.n.stretched);
    }
    return good ? 0 : 1;
}
