// bludcord-sticker SIZE MOST STILL < sticker.json > frames
//
// Draws one of Discord's vector stickers (Lottie) with ThorVG. It is a program of its own so that what
// comes from the network is not read inside bludcord, and so that the memory it takes is gone afterwards.
// Writes four little-endian 32 bit numbers: how many frames, their width and height, and the
// milliseconds each is shown; then the frames as RGBA.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <sys/resource.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <sys/prctl.h>
#endif

#include "thorvg_capi.h"

enum { MOST_BYTES = 8 << 20, STEP_MS = 50 };

int main(int argc, char **argv) {
    if (argc != 4) return 2;
    const uint32_t size = (uint32_t)atoi(argv[1]);
    const uint32_t most = (uint32_t)atoi(argv[2]);
    const int      still = atoi(argv[3]);
    if (size < 8 || size > 1024 || most < 1 || most > 240) return 2;

    // A sticker made to be endless work ends here instead. On Windows the one who starts this sees to it.
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#else
    setrlimit(RLIMIT_CPU, &(struct rlimit){ 10, 10 });
    setrlimit(RLIMIT_AS, &(struct rlimit){ 512u << 20, 512u << 20 });
    setrlimit(RLIMIT_CORE, &(struct rlimit){ 0, 0 });
    alarm(20);
#endif
#ifdef __linux__
    prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
#endif

    char *text = malloc(MOST_BYTES + 1);
    if (!text) return 1;
    size_t len = fread(text, 1, MOST_BYTES + 1, stdin);
    if (len == 0 || len > MOST_BYTES) return 1;
    text[len] = 0;

    if (tvg_engine_init(0) != TVG_RESULT_SUCCESS) return 1;
    Tvg_Canvas    canvas = tvg_swcanvas_create(TVG_ENGINE_OPTION_DEFAULT);
    Tvg_Animation anim = tvg_animation_new();
    Tvg_Paint     pic = tvg_animation_get_picture(anim);
    if (!canvas || !pic) return 1;
    if (tvg_picture_load_data(pic, text, (uint32_t)len, "lottie+json", NULL, false) != TVG_RESULT_SUCCESS) return 1;

    float pw = 0, ph = 0, all = 0, secs = 0;
    tvg_picture_get_size(pic, &pw, &ph);
    tvg_animation_get_total_frame(anim, &all);
    tvg_animation_get_duration(anim, &secs);
    if (!(pw >= 1.0f && ph >= 1.0f && pw < 16384.0f && ph < 16384.0f)) return 1;
    const float    fit = (float)size / fmaxf(pw, ph);
    const uint32_t w = (uint32_t)fmaxf(1.0f, roundf(pw * fit)), h = (uint32_t)fmaxf(1.0f, roundf(ph * fit));
    tvg_picture_set_size(pic, (float)w, (float)h);

    uint32_t n = 1, wait = 0;
    if (!still && all > 1.0f && isfinite(secs) && secs > 0.0f && secs < 600.0f) {
        const double ms = secs * 1000.0;
        n = (uint32_t)fmin(fmax(round(ms / STEP_MS), 1.0), most);
        if ((float)n > all) n = (uint32_t)all;
        wait = n > 1 ? (uint32_t)lround(ms / n) : 0;
    }

    uint32_t *px = calloc((size_t)w * h, 4);
    if (!px || tvg_swcanvas_set_target(canvas, px, w, w, h, TVG_COLORSPACE_ABGR8888S) != TVG_RESULT_SUCCESS) return 1;
    if (tvg_canvas_add(canvas, pic) != TVG_RESULT_SUCCESS) return 1;
    const uint32_t head[4] = { n, w, h, wait };
    if (fwrite(head, 4, 4, stdout) != 4) return 1;
    for (uint32_t i = 0; i < n; i++) {
        tvg_animation_set_frame(anim, all * (float)i / (float)n);
        tvg_canvas_update(canvas);
        if (tvg_canvas_draw(canvas, true) != TVG_RESULT_SUCCESS || tvg_canvas_sync(canvas) != TVG_RESULT_SUCCESS) return 1;
        if (fwrite(px, 4, (size_t)w * h, stdout) != (size_t)w * h) return 1;
    }
    return fflush(stdout) == 0 ? 0 : 1;
}
