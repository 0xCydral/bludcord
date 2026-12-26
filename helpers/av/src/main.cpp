#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>

#include <sodium.h>

extern "C" {
#include <libavutil/log.h>
}

#include "call.hpp"
#include "dave.hpp"
#include "direct.hpp"
#include "film.hpp"
#include "json.hpp"
#include "overlan.hpp"
#include "play.hpp"
#include "sandbox.hpp"
#include "sound.hpp"
#include "video.hpp"
#include "web.hpp"

static void devices()
{
    std::vector<pulse::Device> in, out;
    if (!pulse::devices(in, out)) trouble(kNoSoundServer);
    auto list = [](auto& all) {
        std::string s;
        for (auto& d : all) s += (s.empty() ? "" : ",") + Obj().s("id", d.id).s("name", d.name).done();
        return "[" + s + "]";
    };
    auto cams = cameras();
    emit(Obj().s("on", "devices").raw("inputs", list(in)).raw("outputs", list(out)).raw("cameras", list(cams)).done());
    main_wake().ring();
}

static void command(const Json& c)
{
    std::string what = c.str("do"), id = c.str("id");
    bool on = c.flag("on");
    if (what == "seen") Film::seen(c.str("key"));
    else if (what == "call") calls::join(c);
    else if (what == "hang") calls::hang(id);
    else if (what == "mute") sound::set_mute(on);
    else if (what == "deaf") sound::set_deaf(on);
    else if (what == "meter") sound::set_meter(on);
    else if (what == "volume") sound::set_volume(c.str("user"), c.flag("stream"), c.num("to", 100));
    else if (what == "input") {
        sound::Input i;
        i.device = c.str("device");
        i.gain = std::clamp(c.num("gain", 100), 0.0, 100.0);
        i.gate = std::clamp(c.num("gate", 0), 0.0, 100.0);
        auto noise = c.str("noise", c.flag("clean", true) ? "strong" : "off");
        i.noise = noise == "off" ? sound::Noise::Off : noise == "gentle" ? sound::Noise::Gentle : sound::Noise::Strong;
        i.open = c.flag("open");
        i.echo = c.flag("echo", true);
        i.hold = c.flag("hold");
        sound::set_input(i);
    }
    else if (what == "output") sound::set_output(c.str("device"), std::clamp(c.num("gain", 100), 0.0, 100.0));
    else if (what == "talk") sound::set_talk(on);
    else if (what == "direct_who") {
        direct::confirm(uint32_t(std::clamp<double>(c.num("member", 0), 0, 4294967295.0)), c.str("user"), c.flag("ok"));
    }
    else if (what == "direct_limits") direct::limits(int(std::clamp(c.num("most", 0), 0.0, 1000.0) * 1e6), c.flag("relay"), c.integer("sound", 320, 64, 448) * 1000);
    else if (what == "devices") devices();
    else if (what == "camera") calls::share(c, false);
    else if (what == "screen") calls::share(c, true);
    else if (what == "screens") screens_command(c);
    else if (what == "look") calls::look(c);
    else if (what == "play") players::play(c);
    else if (what == "hold") players::hold(id, on);
    else if (what == "seek") players::seek(id, c.num("to"));
    else if (what == "loud") players::loud(id, c.num("to", 100));
    else if (what == "stop") players::stop(id);
    else if (what == "try") sound::try_mic(c.str("what"));
    else if (what == "record") sound::record(c.str("path"));
    else if (what == "recorded") sound::recorded(c.flag("keep"));
    else if (what == "sound") players::sound(c.str("url"), c.num("gain", 100));
    else if (what == "even") sound::set_even(on);
    else if (what == "chime") sound::chime(c.str("what"));
    else if (what == "sound_choose" && testing()) {
        std::string why;
        bool good = pulse::choose_test(why);
        emit(Obj().s("on", "sound_choose").b("ok", good).s("why", why).done());
    }
    else if (what == "overlan" && testing()) {
        overlan::Snapshot s;
        std::string why;
        bool ok = false;
        uint64_t generation = 0;
        if (c.flag("now")) {
            ok = overlan::read(s, &why);
        }
        else {
            overlan::watch().start();
            overlan::watch().latest(s, generation);
            ok = s.usable();
            if (!ok) why = "not there";
        }
        std::string members = "[";
        for (size_t i = 0; i < s.members.size(); ++i) {
            auto& m = s.members[i];
            members += (i ? "," : "") + Obj().i("id", m.node_id).s("name", m.name).s("address", m.address).b("online", m.online)
                           .s("path", m.path).i("rtt", m.has_rtt ? m.rtt_ms : -1).i("loss", m.has_loss ? m.loss_pct : -1)
                           .i("jitter", m.has_jitter ? m.jitter_ms : -1).done();
        }
        members += "]";
        emit(Obj().s("on", "overlan_probe").b("ok", ok).s("why", why).s("status", s.status).s("self", s.self_address)
                 .i("self_id", s.self_id).i("generation", int64_t(generation)).raw("members", members).done());
    }
}

int main()
{
    if (!setup_process()) return 0;
    if (!logging()) quiet_stderr();
    tidy();
    if (sodium_init() < 0) return 1;
    web::start();
    Dave::quiet_log();
    av_log_set_level(logging() ? AV_LOG_ERROR : AV_LOG_QUIET);
    sandbox();
    emit_start();
    emit(Obj().s("on", "hello").i("version", 1).done());

    input_start();
    std::string rest;
    bool busy = false, skipping = false;
    while (!stopping()) {
        Poll p[2] = {{input_fd(), kPollIn, 0}, {main_wake().fd(), kPollIn, 0}};
        int n = poll_sockets(p, 2, busy ? 1000 : -1);
        if (stopping()) break;
        if (n > 0 && p[1].revents) {
            main_wake().clear();
            busy = true;
        }
        bool fed = false;
        std::string chunk;
        while (input_read(chunk)) {
            fed = true;
            rest.append(chunk);
            size_t from = 0;
            for (size_t end; (end = rest.find('\n', from)) != std::string::npos; from = end + 1) {
                if (std::exchange(skipping, false)) continue;
                Json c;
                if (Json::parse(std::string_view(rest).substr(from, end - from), c)) command(c);
            }
            rest.erase(0, from);
            if (rest.size() > 1 << 20) {
                rest.clear();
                skipping = true;
            }
        }
        if (fed) busy = true;
        if (input_ended()) break;
        sound::tend_try();
        if (busy && !sound::tick()) {
            busy = false;
            return_memory();
        }
    }
    start_alarm();
    screens_stop();
    players::stop_all();
    calls::leave_all();
    direct::shutdown();
    overlan::watch().stop();
    sound::stop();
    Film::sweep();
    emit_finish();
    exit_now(0);
}
