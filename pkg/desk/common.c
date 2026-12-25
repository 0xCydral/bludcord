// The same on every system: waking the window from another thread, times, and making pictures smaller.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "desk.h"
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#endif

// `ui`'s own. Its Blood side belongs to the one task that has the window.
extern uint64_t blood_ui_post_event(uint64_t host, uint64_t kind, uint64_t mods, int64_t a, int64_t b);
extern uint64_t blood_ui_image(uint64_t host, uint64_t image, const uint8_t *rgba, uint64_t rgba_len, uint64_t w, uint64_t h);

// No event of the toolkit's own: it only ends the wait for one.
#define WAKE_EVENT 0x4002u

static _Atomic uint64_t window;
static _Atomic bool     nudged;

uint64_t desk_set_window(uint64_t host) {
    atomic_store(&window, host);
    return host;
}

uint64_t desk_wake(void) {
    uint64_t host = atomic_load(&window);
    if (host == 0 || atomic_exchange(&nudged, true)) return 0;
    return blood_ui_post_event(host, WAKE_EVENT, 0, 0, 0);
}

uint64_t desk_woken(void) { return atomic_exchange(&nudged, false); }

static double now_ms(void) {
#ifdef _WIN32
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (double)t.QuadPart * 1e3 / (double)f.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
#endif
}

static double born;
static bool   timed;
__attribute__((constructor)) static void begin(void) {
    born = now_ms();
    timed = getenv("KREW_TIMES") != NULL;
}

static void rest_ms(uint32_t ms) {
#ifdef _WIN32
    Sleep(ms);
#else
    nanosleep(&(struct timespec){ .tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1000000 }, NULL);
#endif
}

// The last thing that was done, for whoever has to say where it got stuck.
static char last_step[80];

uint64_t desk_stamp(const uint8_t *what, uint64_t len) {
    snprintf(last_step, sizeof last_step, "%.*s", (int)(len < 79 ? len : 79), (const char *)what);
    if (!timed) return 0;
    fprintf(stderr, "%7.0f ms  %.*s\n", now_ms() - born, (int)len, (const char *)what);
    // A test lets it get stuck at the step that it names.
    const char *stuck = getenv("KREW_TEST_STUCK");
    if (stuck && strlen(stuck) == len && !memcmp(stuck, what, len)) rest_ms(20000);
    return 0;
}

// ---- the end ----

static _Atomic int64_t owed;

uint64_t desk_owe(uint64_t on) {
    atomic_fetch_add(&owed, on ? 1 : -1);
    return 0;
}

// The system takes back all that a program has. Whoever tidies up first waits for others: for the graphics card, for Explorer, and on
// Windows for every library that wants to say goodbye.
uint64_t desk_leave(uint64_t code) {
#ifdef _WIN32
    TerminateProcess(GetCurrentProcess(), (UINT)code);
#else
    _exit((int)code);
#endif
    return 0;
}

static uint32_t end_ms, owed_ms, end_code;
static FILE    *end_log;
#ifdef _WIN32
static DWORD WINAPI end_watch(void *none) {
#else
static void *end_watch(void *none) {
#endif
    (void)none;
    uint32_t gone = 0;
    for (; gone < end_ms || (gone < owed_ms && atomic_load(&owed) > 0); gone += 10) rest_ms(10);
    if (timed) fprintf(stderr, "%7.0f ms  ended by force, stuck after: %s\n", now_ms() - born, last_step);
    if (end_log) {
        fprintf(end_log, "ended by force after %u ms, stuck after: %s\n", (unsigned)gone, last_step);
        fflush(end_log);
    }
    desk_leave(end_code);
    return 0;
}

uint64_t desk_leave_within(uint64_t ms, uint64_t owes, uint64_t code, const uint8_t *log, uint64_t len) {
    // Opened now, while there is time; it stays empty when all goes well.
    char path[1024];
    if (len && len < sizeof path) {
        memcpy(path, log, len);
        path[len] = 0;
#ifdef _WIN32
        wchar_t w[1024];
        if (MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 1024)) end_log = _wfopen(w, L"ab");
#else
        end_log = fopen(path, "ab");
#endif
    }
    end_ms = (uint32_t)ms;
    owed_ms = (uint32_t)owes;
    end_code = (uint32_t)code;
#ifdef _WIN32
    HANDLE t = CreateThread(NULL, 0, end_watch, NULL, 0, NULL);
    if (t) SetThreadPriority(t, THREAD_PRIORITY_HIGHEST);
    if (t) CloseHandle(t);
    return t != NULL;
#else
    pthread_t t;
    if (pthread_create(&t, NULL, end_watch, NULL)) return 0;
    pthread_detach(t);
    return 1;
#endif
}

// Averaged down over each output pixel's own area, in premultiplied colour, in the middle of a square.
void desk_shrink(const uint8_t *from, uint32_t w, uint32_t h, int64_t pitch, bool bgra, uint32_t size, uint8_t *out) {
    const double side = w > h ? w : h, step = side / size, ox = (side - w) / 2.0, oy = (side - h) / 2.0;
    for (uint32_t y = 0; y < size; y++) {
        for (uint32_t x = 0; x < size; x++) {
            const double y0 = y * step - oy, y1 = y0 + step, x0 = x * step - ox, x1 = x0 + step;
            double       c[4] = {0}, area = 0;
            for (int64_t sy = (int64_t)floor(y0); (double)sy < y1; sy++) {
                const double hy = fmin((double)sy + 1, y1) - fmax((double)sy, y0);
                for (int64_t sx = (int64_t)floor(x0); (double)sx < x1; sx++) {
                    const double part = hy * (fmin((double)sx + 1, x1) - fmax((double)sx, x0));
                    area += part;
                    if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
                    const uint8_t *p = from + sy * pitch + sx * 4;
                    for (int k = 0; k < 4; k++) c[k] += part * p[k];
                }
            }
            uint8_t     *o = out + ((uint64_t)y * size + x) * 4;
            const double a = c[3];
            for (int k = 0; k < 3; k++) o[k] = a > 0 ? (uint8_t)fmin(255, c[bgra ? 2 - k : k] * 255 / a + 0.5) : 0;
            o[3] = area > 0 ? (uint8_t)(a / area + 0.5) : 0;
        }
    }
}

bool desk_fit(const uint8_t *from, uint32_t w, uint32_t h, int64_t pitch, bool bgra, uint32_t size, uint8_t *out) {
    uint32_t left = w, right = 0, top = h, bottom = 0;
    for (uint32_t y = 0; y < h; y++) {
        for (uint32_t x = 0; x < w; x++) {
            if (from[(int64_t)y * pitch + x * 4 + 3] == 0) continue;
            if (x < left) left = x;
            if (x + 1 > right) right = x + 1;
            if (y < top) top = y;
            bottom = y + 1;
        }
    }
    if (left >= right) return false;
    desk_shrink(from + (int64_t)top * pitch + left * 4, right - left, bottom - top, pitch, bgra, size, out);
    return true;
}

// `helpers/av/PROTOCOL.md` has the layout. Every value is read once and looked at before it is used.
uint64_t desk_film_view(const uint8_t *at, uint64_t size, const uint8_t **pixels, uint64_t *bytes) {
    if (!at || size < 64) return 0;
    uint32_t magic, newest, dims[2];
    uint64_t from;
    memcpy(&magic, at, 4);
    newest = __atomic_load_n((const uint32_t *)(at + 4), __ATOMIC_ACQUIRE);
    if (magic != 0x46434256u || newest > 1) return 0;
    memcpy(dims, at + 8 + (uint64_t)newest * 8, 8);
    memcpy(&from, at + 24 + (uint64_t)newest * 8, 8);
    if (dims[0] == 0 || dims[1] == 0 || dims[0] > 8192 || dims[1] > 8192) return 0;
    const uint64_t all = (uint64_t)dims[0] * dims[1] * 4;
    if (from > size || all > size - from) return 0;
    if (pixels) *pixels = at + from;
    if (bytes) *bytes = all;
    return (uint64_t)dims[0] << 32 | dims[1];
}

uint64_t desk_film_picture(const uint8_t *at, uint64_t size, uint8_t *out, uint64_t cap) {
    const uint8_t *px = NULL;
    uint64_t all = 0;
    const uint64_t dims = desk_film_view(at, size, &px, &all);
    if (!dims) return 0;
    if (out && cap >= all) memcpy(out, px, all);
    return dims;
}

uint64_t desk_film_upload(const uint8_t *at, uint64_t size, uint64_t host, uint64_t image) {
    if (host == 0) return 0;
    const uint8_t *px = NULL;
    uint64_t all = 0;
    const uint64_t dims = desk_film_view(at, size, &px, &all);
    if (!dims) return 0;
    const uint64_t w = dims >> 32, h = dims & 0xffffffffu;
    const uint64_t id = blood_ui_image(host, image, px, all, w, h);
    if (id == 0 || id > 0xffffffffu) return 0;
    return (id << 32) | (w << 16) | h;
}

uint64_t desk_film_sample_from(const uint8_t *at, uint64_t size, uint64_t sw, uint64_t sh, uint8_t *out, uint64_t cap) {
    if (!out || sw == 0 || sh == 0 || sw > 8192 || sh > 8192 || cap < sw * sh * 4) return 0;
    const uint8_t *px = NULL;
    uint64_t all = 0;
    const uint64_t dims = desk_film_view(at, size, &px, &all);
    if (!dims) return 0;
    const uint64_t w = dims >> 32, h = dims & 0xffffffffu;
    for (uint64_t y = 0; y < sh; y++) {
        uint64_t sy = (y * h + h / 2) / sh;
        if (sy >= h) sy = h - 1;
        const uint8_t *src_row = px + sy * w * 4;
        uint8_t *dst_row = out + y * sw * 4;
        for (uint64_t x = 0; x < sw; x++) {
            uint64_t sx = (x * w + w / 2) / sw;
            if (sx >= w) sx = w - 1;
            memcpy(dst_row + x * 4, src_row + sx * 4, 4);
        }
    }
    return 1;
}

// ---- reading aloud ----

/// The last turn that was ended. A turn may be ended before it begins.
static uint64_t speech_ended;

bool speech_over(uint64_t turn) { return turn <= __atomic_load_n(&speech_ended, __ATOMIC_SEQ_CST); }

static bool speech_named(const char *name) {
    const char *is = getenv(name);
    return is && *is;
}

/// No test is ever heard.
static bool speech_testing(void) { return speech_named("KREW_AV_TEST") || speech_named("KREW_TEST_SERVER") || speech_named("KREW_TEST_SPEECH"); }

static void speech_noted(const void *text, uint64_t len) {
    const char *path = getenv("KREW_TEST_SPEECH");
    FILE       *f = path && *path ? fopen(path, "ab") : NULL;
    if (!f) return;
    if (len) fwrite(text, 1, len, f);
    fputc('\n', f);
    fclose(f);
}

uint64_t desk_speech_ready(void) { return speech_testing() ? 1 : speech_ready_here(); }

uint64_t desk_speech_say(const uint8_t *text, uint64_t len, uint64_t loud, uint64_t tongue, uint64_t turn, const uint8_t *device, uint64_t devlen) {
    if (speech_over(turn)) return 0;
    if (!speech_testing()) return speech_say_here(text, len, loud, tongue, turn, device, devlen);
    speech_noted(text, len);
    const char *hold = getenv("KREW_TEST_SPEECH_HOLD");
    for (long left = hold ? strtol(hold, NULL, 10) : 0; left > 0; left -= 10) {
        if (speech_over(turn)) { speech_noted("(ended)", 7); break; }
#ifdef _WIN32
        Sleep(10);
#else
        nanosleep(&(struct timespec){ .tv_nsec = 10000000 }, NULL);
#endif
    }
    return 1;
}

uint64_t desk_speech_stop(uint64_t turn) {
    uint64_t was = __atomic_load_n(&speech_ended, __ATOMIC_SEQ_CST);
    while (was < turn && !__atomic_compare_exchange_n(&speech_ended, &was, turn, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {}
    return 1;
}
