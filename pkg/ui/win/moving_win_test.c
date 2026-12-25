// Moving pictures in the Windows renderer, without a window. Standalone:
//   clang -std=c23 -O2 -I../mac moving_win_test.c d3d12_win.c text_win.c -o moving_win_test.exe
//       -ld3d12 -ldxgi -ldwrite -ldxguid -lole32 -luuid -lgdi32 -luser32 -ladvapi32 -lwinmm
// (with the Windows SDK; MinGW declares the two calls ...HandleForHeapStart otherwise)
//   moving_win_test.exe [warp]           checks everything
//   moving_win_test.exe bench W H N      N pictures at 60 a second: one line of times
//   moving_win_test.exe pixels           a checksum of each picture read back, to compare two builds of the renderer
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef COBJMACROS
#define COBJMACROS
#endif
#include "ui_win.h"
#include <windows.h>
#include <d3d12.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>

static int failed;
#define CHECK(x) do { if (!(x)) { failed++; printf("FAIL %s:%d %s\n", __func__, __LINE__, #x); } } while (0)

static double now_ms(void) {
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (double)t.QuadPart * 1000.0 / (double)f.QuadPart;
}

static double cpu_ms(void) {
    FILETIME a, b, k, u;
    GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u);
    return (double)((((uint64_t)k.dwHighDateTime << 32) | k.dwLowDateTime) + (((uint64_t)u.dwHighDateTime << 32) | u.dwLowDateTime)) / 1e4;
}

// Game-like enough: every pixel differs from its neighbours and from the picture before.
static void paint(uint8_t *px, uint32_t w, uint32_t h, uint32_t n) {
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++) {
            uint8_t *p = px + ((size_t)y * w + x) * 4u;
            p[0] = (uint8_t)(x * 3u + n * 7u);
            p[1] = (uint8_t)(y * 5u + n * 11u);
            p[2] = (uint8_t)((x ^ y) + n);
            p[3] = 255u;
        }
}

static ImageInst inst(uint32_t image, float x, float y, float w, float h) {
    ImageInst m;
    memset(&m, 0, sizeof m);
    m.rect = (blood_f32x4){ x, y, w, h };
    m.uv = (blood_f32x4){ 0.0f, 0.0f, 1.0f, 1.0f };
    m.tint = ui_f16x4(1.0f, 1.0f, 1.0f, 1.0f);
    m.image = image;
    return m;
}

static void draw(UiGpu *g, const ImageInst *m, uint32_t n) {
    ui_gpu_render(g, NULL, 0, NULL, 0, NULL, 0, NULL, 0, NULL, 0, m, n, NULL, 0, 0.0f, 0);
}

static UiGpu *make(uint32_t w, uint32_t h, bool warp) {
    UiWinSurface s = { .kind = UI_WIN_SURFACE_HEADLESS, .hwnd = NULL, .prefer_warp = warp };
    return ui_gpu_create(&s, w, h, 1.0f);
}

// Drawn one to one, what is read back (BGRA) is what was given (RGBA).
static bool same(UiGpu *g, uint32_t tw, uint32_t th, uint32_t x0, uint32_t y0, const uint8_t *px, uint32_t w, uint32_t h) {
    uint8_t *out = malloc((size_t)tw * th * 4u);
    bool ok = ui_gpu_read_pixels(g, out, (uint64_t)tw * th * 4u) != 0;
    for (uint32_t y = 0; ok && y < h; y++)
        for (uint32_t x = 0; ok && x < w; x++) {
            const uint8_t *a = out + ((size_t)(y + y0) * tw + x + x0) * 4u, *b = px + ((size_t)y * w + x) * 4u;
            ok = a[2] == b[0] && a[1] == b[1] && a[0] == b[2];
        }
    free(out);
    return ok;
}

static void moving(bool warp) {
    enum { W = 642, H = 362 };
    UiGpu *g = make(W, H, warp);
    CHECK(g != NULL);
    if (!g) return;
    uint8_t *px = malloc(W * H * 4);
    uint32_t id = 0;
    for (uint32_t n = 0; n < 12; n++) {
        paint(px, W, H, n);
        uint32_t got = ui_gpu_upload_image(g, id, px, W * H * 4, W, H);
        CHECK(got != 0 && (id == 0 || got == id));
        id = got;
        ImageInst m = inst(id, 0, 0, W, H);
        draw(g, &m, 1);
        CHECK(same(g, W, H, 0, 0, px, W, H));
        draw(g, &m, 1);  // nothing new: it stays
        CHECK(same(g, W, H, 0, 0, px, W, H));
    }
    // Several between two draws (a window that is behind): the newest is seen.
    for (uint32_t n = 20; n < 29; n++) {
        paint(px, W, H, n);
        CHECK(ui_gpu_upload_image(g, id, px, W * H * 4, W, H) == id);
    }
    ImageInst m = inst(id, 0, 0, W, H);
    draw(g, &m, 1);
    CHECK(same(g, W, H, 0, 0, px, W, H));
    // Other sizes, also twice before a draw, and back.
    static const uint32_t sizes[][2] = { { 320, 180 }, { 64, 64 }, { 2, 2 }, { 639, 361 }, { 642, 362 }, { 100, 300 } };
    for (uint32_t i = 0; i < 6; i++) {
        uint32_t w = sizes[i][0], h = sizes[i][1];
        paint(px, w, h, 40 + i);
        CHECK(ui_gpu_upload_image(g, id, px, (uint64_t)w * h * 4, w, h) == id);
        if (i == 1) continue;
        m = inst(id, 0, 0, (float)w, (float)h);
        draw(g, &m, 1);
        CHECK(same(g, W, H, 0, 0, px, w, h));
    }
    // Let go while a picture still waits to be copied, and the place is used again.
    paint(px, 64, 64, 1);
    CHECK(ui_gpu_upload_image(g, id, px, 64 * 64 * 4, 64, 64) == id);
    ui_gpu_release_image(g, id);
    draw(g, &m, 1);
    uint32_t again = ui_gpu_upload_image(g, 0, px, 64 * 64 * 4, 64, 64);
    CHECK(again == id);
    m = inst(again, 0, 0, 64, 64);
    draw(g, &m, 1);
    CHECK(same(g, W, H, 0, 0, px, 64, 64));
    free(px);
    CHECK(ui_gpu_debug_error_count(g) == 0);
    ui_gpu_destroy(g);
}

// Six streams, each with its own size and its own pace, beside a picture that never moves.
static void several(bool warp) {
    enum { W = 660, H = 400, N = 6 };
    UiGpu *g = make(W, H, warp);
    CHECK(g != NULL);
    if (!g) return;
    uint8_t *px[N + 1];
    uint32_t id[N + 1] = { 0 };
    ImageInst m[N + 1];
    for (uint32_t i = 0; i <= N; i++) {
        px[i] = malloc(100 * 200 * 4);
        paint(px[i], 80 + i, 100 + i * 3, i * 9);
        id[i] = ui_gpu_upload_image(g, 0, px[i], (uint64_t)(80 + i) * (100 + i * 3) * 4, 80 + i, 100 + i * 3);
        CHECK(id[i] != 0);
        m[i] = inst(id[i], (float)(i * 90), 10, (float)(80 + i), (float)(100 + i * 3));
    }
    for (uint32_t n = 1; n < 30; n++) {
        for (uint32_t i = 0; i < N; i++)
            if (n % (i + 1) == 0) {
                paint(px[i], 80 + i, 100 + i * 3, n * 13 + i);
                CHECK(ui_gpu_upload_image(g, id[i], px[i], (uint64_t)(80 + i) * (100 + i * 3) * 4, 80 + i, 100 + i * 3) == id[i]);
            }
        draw(g, m, N + 1);
        for (uint32_t i = 0; i <= N; i++) CHECK(same(g, W, H, i * 90, 10, px[i], 80 + i, 100 + i * 3));
    }
    for (uint32_t i = 0; i <= N; i++) free(px[i]);
    CHECK(ui_gpu_debug_error_count(g) == 0);
    ui_gpu_destroy(g);
}

// The card goes away: before a draw, between two, and with a picture waiting. The next picture is seen again under the same name.
static void lost(bool warp) {
    enum { W = 320, H = 200 };
    UiGpu *g = make(W, H, warp);
    CHECK(g != NULL);
    if (!g) return;
    uint8_t *px = malloc(W * H * 4);
    paint(px, W, H, 0);
    uint32_t id = ui_gpu_upload_image(g, 0, px, W * H * 4, W, H);
    ImageInst m = inst(id, 0, 0, W, H);
    for (uint32_t n = 1; n < 25; n++) {
        paint(px, W, H, n);
        CHECK(ui_gpu_upload_image(g, id, px, W * H * 4, W, H) == id);
        if (n % 8 == 3) CHECK(ui_gpu_recover_device_removed(g));  // with one waiting
        draw(g, &m, 1);
        if (n % 8 == 3) continue;  // that one was lost with the card
        CHECK(same(g, W, H, 0, 0, px, W, H));
        if (n % 8 == 6) CHECK(ui_gpu_recover_device_removed(g));
    }
    CHECK(ui_gpu_device_removed_count(g) == 6);
    free(px);
    CHECK(ui_gpu_debug_error_count(g) == 0);
    ui_gpu_destroy(g);
}

// Drawn at twice its size a moving picture keeps its edges: a bright line of two pixels stays brighter in its middle than a blend of
// its neighbours, and flat parts stay exactly as they are. One that was given once is drawn as before.
static void enlarged(bool warp) {
    enum { W = 640, H = 360 };
    UiGpu *g = make(W, H, warp);
    CHECK(g != NULL);
    if (!g) return;
    uint8_t *px = malloc(320 * 180 * 4), *a = malloc(W * H * 4), *b = malloc(W * H * 4);
    for (uint32_t i = 0; i < 320 * 180; i++) {
        uint8_t v = i % 320 % 40 == 20 ? 220 : 60;
        px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = v;
        px[i * 4 + 3] = 255;
    }
    uint32_t id = ui_gpu_upload_image(g, 0, px, 320 * 180 * 4, 320, 180);
    ImageInst m = inst(id, 0, 0, W, H);
    draw(g, &m, 1);
    CHECK(ui_gpu_read_pixels(g, a, W * H * 4) != 0);
    CHECK(ui_gpu_upload_image(g, id, px, 320 * 180 * 4, 320, 180) == id);
    draw(g, &m, 1);
    CHECK(ui_gpu_read_pixels(g, b, W * H * 4) != 0);
    const uint8_t *p = a + 180 * W * 4, *q = b + 180 * W * 4;
    CHECK(q[41 * 4] > p[41 * 4] + 4 && q[40 * 4] > p[40 * 4] + 4);  // the line
    CHECK(q[43 * 4] < p[43 * 4] || q[38 * 4] < p[38 * 4]);          // and what is beside it
    CHECK(q[60 * 4] == 60 && p[60 * 4] == 60 && q[0] == 60 && q[(W - 1) * 4] == 60);
    free(px);
    free(a);
    free(b);
    CHECK(ui_gpu_debug_error_count(g) == 0);
    ui_gpu_destroy(g);
}

static int by_size(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

static void bench(uint32_t w, uint32_t h, uint32_t count) {
    UiGpu *g = make(w, h, false);
    if (!g) { failed = 1; return; }
    uint8_t *px[4];
    for (uint32_t i = 0; i < 4; i++) { px[i] = malloc((size_t)w * h * 4u); paint(px[i], w, h, i * 50); }
    uint32_t id = ui_gpu_upload_image(g, 0, px[0], (uint64_t)w * h * 4, w, h);
    ImageInst m = inst(id, 0, 0, (float)w, (float)h);
    double *up = calloc(count, sizeof(double)), sum = 0, t0 = now_ms(), c0 = cpu_ms();
    timeBeginPeriod(1);
    for (uint32_t n = 0; n < count; n++) {
        double due = t0 + n * 1000.0 / 60.0, left = due - now_ms();
        if (left > 1.0) Sleep((DWORD)left);
        double a = now_ms();
        ui_gpu_upload_image(g, id, px[n & 3u], (uint64_t)w * h * 4, w, h);
        up[n] = now_ms() - a;
        sum += up[n];
        draw(g, &m, 1);
    }
    double wall = now_ms() - t0, cpu = cpu_ms() - c0;
    timeEndPeriod(1);
    qsort(up, count, sizeof(double), by_size);
    printf("bench %ux%u: upload mean %.2f ms, half %.2f, 95%% %.2f, most %.2f; %.1f pictures/s; processor %.2f ms each\n",
           w, h, sum / count, up[count / 2], up[count * 95 / 100], up[count - 1], count * 1000.0 / wall, cpu / count);
    for (uint32_t i = 0; i < 4; i++) free(px[i]);
    free(up);
    ui_gpu_destroy(g);
}

static void pixels(void) {
    enum { W = 1281, H = 721 };
    UiGpu *g = make(W, H, true);
    if (!g) { failed = 1; return; }
    uint8_t *px = malloc(1920 * 1080 * 4), *out = malloc(W * H * 4);
    static const uint32_t sizes[][2] = { { 1281, 721 }, { 1920, 1080 }, { 640, 360 }, { 854, 480 } };
    uint32_t id = 0;
    for (uint32_t n = 0; n < 16; n++) {
        uint32_t w = sizes[n / 4][0], h = sizes[n / 4][1];
        paint(px, w, h, n);
        id = ui_gpu_upload_image(g, id, px, (uint64_t)w * h * 4, w, h);
        ImageInst m = inst(id, 0, 0, W, H);
        draw(g, &m, 1);
        ui_gpu_read_pixels(g, out, W * H * 4);
        uint64_t sum = 14695981039346656037uLL;
        for (size_t i = 0; i < W * H * 4; i++) sum = (sum ^ out[i]) * 1099511628211uLL;
        printf("%2u %016llx\n", n, (unsigned long long)sum);
    }
    free(px);
    free(out);
    ui_gpu_destroy(g);
}

int main(int argc, char **argv) {
    if (argc >= 5 && strcmp(argv[1], "bench") == 0) bench((uint32_t)atoi(argv[2]), (uint32_t)atoi(argv[3]), (uint32_t)atoi(argv[4]));
    else if (argc >= 2 && strcmp(argv[1], "pixels") == 0) pixels();
    else {
        bool warp = argc >= 2 && strcmp(argv[1], "warp") == 0;
        moving(warp);
        several(warp);
        lost(warp);
        enlarged(warp);
        printf(failed ? "%d failed\n" : "all passed\n", failed);
    }
    return failed ? 1 : 0;
}
