#include "card.hpp"

#include <mutex>
#include <thread>

#include "encoder.hpp"
#include "util.hpp"

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
}

#ifndef _WIN32
std::unique_ptr<CardScaler> open_card_scaler(const AVFrame*) { return nullptr; }
static std::vector<Codec> look() { return {}; }
#else
std::vector<Codec> card_look();  // win/shrink.cpp
static std::vector<Codec> look() { return card_look(); }
#endif

bool fetch(const AVFrame* from, AVFrame* to)
{
    av_frame_unref(to);
    if (av_hwframe_transfer_data(to, from, 0) < 0) return false;
    to->colorspace = from->colorspace;
    to->color_range = from->color_range;
    return true;
}

static std::mutex found_m;
static std::vector<Codec> found;

void card_codecs_look()
{
    static std::once_flag once;
    std::call_once(once, [] {
        std::thread([] {
            name_thread("av-card");
            auto all = look();
            std::lock_guard lock(found_m);
            found = std::move(all);
        }).detach();
    });
}

std::vector<Codec> card_codecs()
{
    std::lock_guard lock(found_m);
    return found;
}
