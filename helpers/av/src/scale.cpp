#include "scale.hpp"

#include <algorithm>
#include <cstring>
#include <thread>

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

Scaler::~Scaler() { sws_freeContext(sws_); }

static int space_of(const AVFrame* f)
{
    if (f->colorspace == AVCOL_SPC_UNSPECIFIED || f->colorspace == AVCOL_SPC_RGB) return f->height >= 720 ? SWS_CS_ITU709 : SWS_CS_ITU601;
    return int(f->colorspace);
}

bool Scaler::scale(const AVFrame* from, AVFrame* to)
{
    auto a = av_pix_fmt_desc_get(AVPixelFormat(from->format)), b = av_pix_fmt_desc_get(AVPixelFormat(to->format));
    if (!a || !b) return false;
    bool rgb_in = a->flags & AV_PIX_FMT_FLAG_RGB, rgb_out = b->flags & AV_PIX_FMT_FLAG_RGB;
    int key[9] = {from->width, from->height, from->format, to->width, to->height, to->format,
        rgb_in ? 0 : space_of(from), from->color_range, rgb_out ? 0 : space_of(to)};
    if (!sws_ || memcmp(key, key_, sizeof key) != 0) {
        sws_freeContext(sws_);
        sws_ = sws_alloc_context();
        if (!sws_) return false;
        // Bicubic keeps edges and small text nearly as Lanczos does, for two thirds of the time.
        int cores = std::max(1, int(std::thread::hardware_concurrency()));
        auto set = [&](const char* name, int64_t v) { av_opt_set_int(sws_, name, v, 0); };
        set("srcw", from->width);
        set("srch", from->height);
        set("src_format", from->format);
        set("dstw", to->width);
        set("dsth", to->height);
        set("dst_format", to->format);
        const char* test = getenv("KREW_AV_TEST") ? getenv("KREW_AV_FILTER") : nullptr;
        set("sws_flags", (test ? atoi(test) : SWS_BICUBIC) | SWS_ACCURATE_RND);
        set("threads", from->width * from->height > 1000000 ? std::min(4, cores) : 1);
        bool full_in = rgb_in || from->color_range == AVCOL_RANGE_JPEG;
        sws_setColorspaceDetails(sws_, sws_getCoefficients(space_of(from)), full_in, sws_getCoefficients(space_of(to)), rgb_out, 0, 1 << 16, 1 << 16);
        if (sws_init_context(sws_, nullptr, nullptr) < 0) {
            sws_freeContext(sws_);
            sws_ = nullptr;
            return false;
        }
        sws_setColorspaceDetails(sws_, sws_getCoefficients(space_of(from)), full_in, sws_getCoefficients(space_of(to)), rgb_out, 0, 1 << 16, 1 << 16);
        memcpy(key_, key, sizeof key);
    }
    return sws_scale_frame(sws_, to, from) >= 0;
}
