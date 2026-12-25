// The control of the line in made-up time: minutes of sharing in a moment, the same each run.
// c++ -std=c++20 -O2 -I ../src line_sim.cpp ../src/congestion.cpp -o line_sim && ./line_sim [-v]
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <random>
#include <string>

#include "congestion.hpp"

namespace {

bool g_trace = false;

struct Case {
    std::string name;
    double mbps;
    double cpu = 0;          // ms threads wake late, on average; now and then ten times that
    double pauses = 0;       // of 20 to 150 ms, a second
    double jitter = 0;       // ms of the line itself, a different one for each packet
    double loss = 0;
    double busy_encoder = 1; // of what it may, the encoder gives this
    double least_use = 0.75, most_p95 = 40, least_second = 0.4;
    std::function<double(double)> rate_at = nullptr, longer = nullptr, others = nullptr;  // of the time in seconds
    bool arrivals = true;
    double least_aim = 0;    // of the line, what it lets the encoder have on average
    double from = 5, until = 60;
};

struct Result {
    double aim, use, p50, p95, most, second, loss;
    std::vector<double> bins;
};

Result run(const Case& c, unsigned seed)
{
    std::mt19937 rng(seed);
    auto rnd = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); };
    std::exponential_distribution<double> ex(1);
    auto late = [&]() -> int64_t {
        double ms = 0.1;
        if (c.cpu > 0) ms += ex(rng) * c.cpu * (rnd(0, 1) < 0.03 ? 10 : 1);
        return int64_t(ms * 1000);
    };
    Congestion cc;
    cc.reset(16000000);
    Pacer pacer;
    std::multimap<int64_t, std::function<void()>> todo;
    int64_t now = 1000000, end = now + int64_t(c.until * 1e6), start = now;
    auto secs = [&] { return double(now - start) / 1e6; };
    auto at = [&](int64_t t, std::function<void()> f) { todo.emplace(std::max(t, now), std::move(f)); };

    struct Packet { size_t bytes; };
    std::deque<Packet> queue;
    size_t waiting = 0;
    bool pacing = false;
    double line_free = 0;  // when the line has sent all it has
    uint16_t seq = 0;
    std::vector<Feedback::Arrival> pending;
    std::map<uint16_t, int64_t> got;
    uint16_t reported = 0;
    std::vector<double> waits, bins(size_t(c.until) + 1);
    double sent = 0, dropped = 0, aimed = 0;
    int looks = 0;
    int64_t next_pause = now + 500000;

    auto line_rate = [&] { return (c.rate_at ? c.rate_at(secs()) : c.mbps) * 1e6; };
    auto send = [&](size_t bytes) {
        int64_t stamp = now;
        cc.on_sent(seq, stamp, bytes);
        double rate = line_rate();
        if (c.others) line_free = std::max<double>(line_free, double(now) + c.others(secs()) * 1000);
        double leaves = std::max<double>(line_free, double(now)) + double(bytes) * 8e6 / rate;
        double q = leaves - double(now);
        ++sent;
        if (secs() > c.from) waits.push_back(q / 1000);
        if (q > 300000 || rnd(0, 1) < c.loss) ++dropped;
        else {
            line_free = leaves;
            bins[size_t(secs())] += double(bytes) * 8 / 1e6;
            got[seq] = int64_t(leaves + 15000 + (c.longer ? c.longer(secs()) * 1000 : 0) + (c.jitter > 0 ? ex(rng) * c.jitter * 1000 : 0)) + 777000000;
        }
        ++seq;
    };
    std::function<void()> pace = [&] {
        if (c.pauses > 0 && now >= next_pause) {
            next_pause = now + int64_t(rnd(0.5, 1.5) / c.pauses * 1e6);
            at(now + int64_t(rnd(20, 150) * 1000), pace);
            return;
        }
        if (int64_t behind = pacer.tick(now, cc.pace_bps()); behind > 10000) cc.on_own_delay(now, behind);
        while (!queue.empty() && pacer.may(queue.front().bytes)) {
            size_t n = queue.front().bytes;
            queue.pop_front();
            waiting -= n;
            send(n);
            pacer.spend(n);
        }
        if (queue.empty()) pacing = false;
        else at(now + pacer.wait_us(queue.front().bytes) + late(), pace);
    };
    int frame = 0;
    int64_t next_picture = now;
    std::function<void()> picture = [&] {
        double share = cc.target_bps() * 0.94 / 60 / 8 * c.busy_encoder;
        double size = share * rnd(0.6, 1.4) * (++frame % 1800 == 1 ? 8 : 1);
        if (Pacer::backlog_ms(waiting, cc.target_bps()) < 200) {
            if (queue.empty() && !pacing) {
                pacer.begin(now);
                pacing = true;
                at(now + late(), pace);
            }
            for (double left = size; left > 0; left -= 1100) {
                size_t n = size_t(std::min(left, 1100.0)) + 80;
                queue.push_back({n});
                waiting += n;
            }
        }
        next_picture = std::max(next_picture + 16667, now - 16667);
        at(next_picture + late() / 2, picture);
    };
    std::function<void()> report = [&] {
        if (secs() > c.from) aimed += cc.target_bps() / std::min(line_rate(), 8e6), ++looks;
        std::vector<Feedback::Arrival> a;
        uint16_t last = reported;
        bool any = false;
        for (auto& [s, t] : got)
            if (t - 777000000 <= now && (!any || int16_t(s - last) > 0)) last = s, any = true;
        if (any && c.arrivals) {
            for (uint16_t s = reported;; ++s) {
                Feedback::Arrival x{};
                x.seq = s;
                auto g = got.find(s);
                x.received = g != got.end() && g->second - 777000000 <= now;
                if (x.received) {
                    x.at_us = g->second / 250 * 250 % ((int64_t(1) << 24) * 64000);
                    got.erase(g);
                }
                a.push_back(x);
                if (s == last) break;
            }
            reported = uint16_t(last + 1);
            at(now + 15000 + late() + (c.pauses > 0 && rnd(0, 1) < 0.2 ? int64_t(rnd(20, 150) * 1000) : 0),
               [&, a] { cc.on_twcc(a, now); });
        }
        at(now + 50000 + late(), report);
    };
    LateVoice voice;
    std::function<void()> ping = [&] {
        double q = std::max(0.0, line_free - double(now)) + (c.longer ? c.longer(secs()) * 1000 : 0);
        int64_t asked = now;
        at(now + int64_t(q) + 30000 + late(), [&, asked] {
            if (voice.note(now - asked, now)) cc.on_voice_late(now);
        });
        at(now + 250000, ping);
    };
    std::function<void()> receiver = [&] {
        cc.on_loss(sent > 0 ? dropped / sent : 0, now);
        at(now + 1000000, receiver);
    };
    at(now, picture);
    at(now + 50000, report);
    at(now + 1000000, receiver);
    at(now, ping);
    std::function<void()> trace = [&] {
        printf("%5.1f target %.2f real %3.0f seen %3.0f behind %3.0f\n", secs(), cc.target_bps() / 1e6, std::max(0.0, line_free - double(now)) / 1000,
               cc.queue_ms(), Pacer::backlog_ms(waiting, cc.target_bps()));
        at(now + 100000, trace);
    };
    if (g_trace) at(now, trace);
    while (!todo.empty() && todo.begin()->first < end) {
        auto it = todo.begin();
        now = it->first;
        auto f = std::move(it->second);
        todo.erase(it);
        f();
    }
    Result r{};
    std::sort(waits.begin(), waits.end());
    auto part = [&](double p) { return waits.empty() ? 0 : waits[size_t(double(waits.size() - 1) * p)]; };
    r.p50 = part(0.5), r.p95 = part(0.95), r.most = part(1);
    r.loss = dropped / std::max(1.0, sent);
    double all = 0, may = 0;
    r.second = 1e9;
    for (size_t s = size_t(c.from); s < size_t(c.until); ++s) {
        double top = std::min(c.rate_at ? std::min(c.rate_at(double(s)), c.rate_at(double(s) + 0.99)) : c.mbps, 8.0);
        all += bins[s], may += top;
        r.second = std::min(r.second, bins[s] / top);
    }
    r.use = all / may;
    r.bins = bins;
    r.aim = aimed / std::max(1, looks);
    return r;
}

} // namespace

int main(int n, char** args)
{
    bool verbose = n > 1 && !strcmp(args[1], "-v");
    std::string only = n > 2 && !strcmp(args[1], "-t") ? args[2] : "";  // one case as it goes, every tenth of a second
    std::vector<Case> cases;
    for (double m : {10.0, 5.0, 2.0}) {
        std::string s = std::to_string(int(m)) + " Mbit/s, ";
        cases.push_back({s + "quiet", m});
        cases.push_back({.name = s + "threads 3 ms late", .mbps = m, .cpu = 3, .most_p95 = 60});
        cases.push_back({.name = s + "threads 10 ms late", .mbps = m, .cpu = 10, .least_use = 0.65, .most_p95 = 65, .least_second = 0.15});
        cases.push_back({.name = s + "pauses", .mbps = m, .cpu = 0.5, .pauses = 1.2, .least_use = m > 2 ? 0.75 : 0.70, .most_p95 = 60});
        cases.push_back({.name = s + "uneven line", .mbps = m, .jitter = 6, .most_p95 = 60});
    }
    cases.push_back({.name = "5 Mbit/s, pauses, the start", .mbps = 5, .cpu = 0.5, .pauses = 1.2, .least_use = 0.65, .most_p95 = 60, .until = 16});
    for (double m : {10.0, 5.0})
        cases.push_back({.name = std::to_string(int(m)) + " Mbit/s, a starved encoder", .mbps = m, .cpu = 4, .busy_encoder = 0.5, .least_use = 0.35, .most_p95 = 60,
                         .least_second = 0.15, .least_aim = 0.75});
    cases.push_back({.name = "5 Mbit/s, 3% lost", .mbps = 5, .loss = 0.03, .least_use = 0.7});
    cases.push_back({.name = "free line", .mbps = 25, .least_use = 0.85, .least_second = 0.7, .from = 6});
    cases.push_back({.name = "10 to 3 Mbit/s and back", .mbps = 10, .least_use = 0.7, .most_p95 = 60, .least_second = 0.3,
                     .rate_at = [](double t) { return t > 20 && t < 40 ? 3.0 : 10.0; }});
    cases.push_back({.name = "way 40 ms longer", .mbps = 5, .least_use = 0.7, .most_p95 = 60, .least_second = 0.25,
                     .longer = [](double t) { return t > 20 ? 40.0 : 0; }});
    cases.push_back({.name = "no arrival times", .mbps = 5, .least_use = 0.4, .most_p95 = 200, .least_second = 0.2, .arrivals = false});
    int bad = 0;
    for (auto& c : cases) {
        if (!only.empty()) {
            g_trace = true;
            if (c.name == only) run(c, 1);
            continue;
        }
        Result worst{1e9, 1e9, 0, 0, 0, 1e9, 0, {}};
        for (unsigned seed = 1; seed <= 10; ++seed) {
            Result r = run(c, seed);
            if (r.use < worst.use) worst.bins = r.bins;
            worst.aim = std::min(worst.aim, r.aim);
            worst.use = std::min(worst.use, r.use);
            worst.second = std::min(worst.second, r.second);
            worst.p50 = std::max(worst.p50, r.p50);
            worst.p95 = std::max(worst.p95, r.p95);
            worst.most = std::max(worst.most, r.most);
            worst.loss = std::max(worst.loss, r.loss);
        }
        bool good = worst.use >= c.least_use && worst.aim >= c.least_aim && worst.p95 < c.most_p95 && worst.second >= c.least_second;
        bad += !good;
        printf("%s %-30s worst of 10: allowed %3.0f%%, used %3.0f%%, worst second %3.0f%%, queue %3.0f / %3.0f / %3.0f ms, lost %.1f%%\n", good ? "ok  " : "FAIL",
               c.name.c_str(), worst.aim * 100, worst.use * 100, worst.second * 100, worst.p50, worst.p95, worst.most, worst.loss * 100);
        if (verbose) {
            for (double b : worst.bins) printf(" %.1f", b);
            puts("");
        }
    }
    return bad ? 1 : 0;
}
