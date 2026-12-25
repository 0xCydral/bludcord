// Made-up pictures to judge quality by, the same on every machine: a game in motion and a desktop with small text.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace scenes {

// Letters of 5x7, a row a byte.
inline const uint8_t* letter(char c)
{
    static const uint8_t font[][7] = {
        {14, 17, 19, 21, 25, 17, 14}, {4, 12, 4, 4, 4, 4, 14}, {14, 17, 1, 6, 8, 16, 31}, {14, 17, 1, 6, 1, 17, 14}, {2, 6, 10, 18, 31, 2, 2},
        {31, 16, 30, 1, 1, 17, 14}, {6, 8, 16, 30, 17, 17, 14}, {31, 1, 2, 4, 8, 8, 8}, {14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 2, 12},
        {0, 0, 14, 1, 15, 17, 15}, {16, 16, 30, 17, 17, 17, 30}, {0, 0, 14, 16, 16, 17, 14}, {1, 1, 15, 17, 17, 17, 15}, {0, 0, 14, 17, 31, 16, 14},
        {6, 9, 8, 28, 8, 8, 8}, {0, 15, 17, 17, 15, 1, 14}, {16, 16, 22, 25, 17, 17, 17}, {4, 0, 12, 4, 4, 4, 14}, {2, 0, 6, 2, 2, 18, 12},
        {16, 16, 18, 20, 24, 20, 18}, {12, 4, 4, 4, 4, 4, 14}, {0, 0, 26, 21, 21, 17, 17}, {0, 0, 22, 25, 17, 17, 17}, {0, 0, 14, 17, 17, 17, 14},
        {0, 0, 30, 17, 30, 16, 16}, {0, 0, 13, 19, 15, 1, 1}, {0, 0, 22, 25, 16, 16, 16}, {0, 0, 14, 16, 14, 1, 30}, {8, 8, 28, 8, 8, 9, 6},
        {0, 0, 17, 17, 17, 19, 13}, {0, 0, 17, 17, 17, 10, 4}, {0, 0, 17, 17, 21, 21, 10}, {0, 0, 17, 10, 4, 10, 17}, {0, 0, 17, 17, 15, 1, 14}, {0, 0, 31, 2, 4, 8, 31}};
    static const uint8_t none[7] = {};
    if (c >= '0' && c <= '9') return font[c - '0'];
    if (c >= 'a' && c <= 'z') return font[10 + c - 'a'];
    return none;
}

struct Canvas {
    uint8_t* at;
    int stride, w, h;
    void put(int x, int y, uint32_t rgb)
    {
        if (x >= 0 && y >= 0 && x < w && y < h) reinterpret_cast<uint32_t*>(at + size_t(y) * stride)[x] = rgb;
    }
    void text(int x, int y, const std::string& s, uint32_t rgb, int size)
    {
        for (char c : s) {
            auto l = letter(c);
            for (int r = 0; r < 7 * size; ++r)
                for (int k = 0; k < 5 * size; ++k)
                    if (l[r / size] >> (4 - k / size) & 1) put(x + k, y + r, rgb);
            x += 6 * size;
        }
    }
};

inline uint32_t hash(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352d;
    x ^= x >> 15;
    x *= 0x846ca68b;
    return x ^ x >> 16;
}

// Stone with grain, 1024x1024 and halved again and again, as a game has it.
struct Stone {
    std::vector<std::vector<float>> levels;
    Stone()
    {
        const int n = 1024;
        std::vector<float> v(n * n);
        for (int octave = 0; octave < 8; ++octave) {
            int cell = 256 >> octave;
            float weight = std::pow(0.82f, float(octave));
            for (int y = 0; y < n; ++y)
                for (int x = 0; x < n; ++x) {
                    int cx = x / cell, cy = y / cell, m = n / cell;
                    float fx = float(x % cell) / cell, fy = float(y % cell) / cell;
                    auto at = [&](int i, int j) { return float(hash(uint32_t((i % m) + (j % m) * 4099 + octave * 77777)) & 1023) / 1023; };
                    float a = at(cx, cy) * (1 - fx) + at(cx + 1, cy) * fx, b = at(cx, cy + 1) * (1 - fx) + at(cx + 1, cy + 1) * fx;
                    v[y * n + x] += (a * (1 - fy) + b * fy - 0.5f) * weight;
                }
        }
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) {
                // Joints between the stones.
                int row = y / 128, off = row % 2 * 128;
                if (y % 128 < 6 || (x + off) % 256 < 6) v[y * n + x] -= 0.55f;
            }
        levels.push_back(std::move(v));
        for (int m = n / 2; m >= 4; m /= 2) {
            auto& up = levels.back();
            std::vector<float> d(m * m);
            for (int y = 0; y < m; ++y)
                for (int x = 0; x < m; ++x)
                    d[y * m + x] = (up[2 * y * 2 * m + 2 * x] + up[2 * y * 2 * m + 2 * x + 1] + up[(2 * y + 1) * 2 * m + 2 * x] + up[(2 * y + 1) * 2 * m + 2 * x + 1]) / 4;
            levels.push_back(std::move(d));
        }
    }
    float get(float u, float v, float lod) const
    {
        int l = std::clamp(int(lod), 0, int(levels.size()) - 1), n = 1024 >> l;
        u = (u - std::floor(u)) * n - 0.5f;
        v = (v - std::floor(v)) * n - 0.5f;
        int x = int(std::floor(u)), y = int(std::floor(v));
        float fx = u - x, fy = v - y;
        auto& t = levels[l];
        auto at = [&](int i, int j) { return t[size_t((j + n) % n) * n + (i + n) % n]; };
        return (at(x, y) * (1 - fx) + at(x + 1, y) * fx) * (1 - fy) + (at(x, y + 1) * (1 - fx) + at(x + 1, y + 1) * fx) * fy;
    }
};

template <class F> void rows(int h, F f)
{
    int n = std::max(1, int(std::thread::hardware_concurrency()));
    std::vector<std::thread> t;
    for (int i = 0; i < n; ++i) t.emplace_back([=] { for (int y = h * i / n; y < h * (i + 1) / n; ++y) f(y); });
    for (auto& x : t) x.join();
}

// Someone runs through a corridor and looks around, with things flying past and numbers over it.
inline void game(Canvas c, double t)
{
    static const Stone stone;
    float yaw = float(0.4 * std::sin(t * 1.7) + 0.08 * std::sin(t * 5.1)), pitch = float(0.06 * std::sin(t * 7)), ahead = float(t * 7);
    float sy = std::sin(yaw), cy = std::cos(yaw), px = float(1.1 * std::sin(t * 1.1));
    float side = 4, floor_y = 1.6f, top = -3.0f;
    rows(c.h, [&](int y) {
        auto out = reinterpret_cast<uint32_t*>(c.at + size_t(y) * c.stride);
        for (int x = 0; x < c.w; ++x) {
            float a = (x + 0.5f - c.w * 0.5f) / (c.h * 0.6f), b = (y + 0.5f - c.h * 0.5f) / (c.h * 0.6f) + pitch;
            float dx = a * cy + sy, dz = cy - a * sy;
            float tx = dx > 0 ? (side - px) / dx : (-side - px) / dx, ty = b > 0 ? floor_y / b : top / b;
            bool wall = tx < ty;
            float d = std::min(std::min(tx, ty), 60.0f);
            float wx = px + dx * d, wy = b * d, wz = ahead + dz * d;
            float u = wall ? wz * 0.25f : wx * 0.25f, v = wall ? wy * 0.25f : wz * 0.25f;
            float lod = std::log2(std::max(1.0f, d * 256 / (c.h * 0.6f)));
            float s = 0.5f + 0.42f * stone.get(u, v, lod);
            float lamp = 0.5f + 0.5f * std::max(0.0f, std::cos(wz * 0.8f));
            float light = (0.35f + 0.9f * lamp) / (1 + d * 0.06f);
            float r = s * (wall ? 0.95f : 0.62f) * light, g = s * (wall ? 0.72f : 0.66f) * light, bl = s * (wall ? 0.5f : 0.75f) * light;
            float fog = 1 - std::exp(-d * 0.03f);
            r += (0.32f - r) * fog;
            g += (0.38f - g) * fog;
            bl += (0.5f - bl) * fog;
            auto q = [](float f) { return uint32_t(std::clamp(f, 0.0f, 1.0f) * 255 + 0.5f); };
            out[x] = q(r) << 16 | q(g) << 8 | q(bl);
        }
    });
    // Sparks and someone running by.
    for (int i = 0; i < 90; ++i) {
        double life = std::fmod(t * (0.6 + i % 7 * 0.13) + i * 0.37, 1.0);
        uint32_t h = hash(uint32_t(i));
        int x = int(c.w * (0.5 + (double(h % 1000) / 1000 - 0.5) * (0.2 + 1.6 * life))), y = int(c.h * (0.5 + (double(h / 1000 % 1000) / 1000 - 0.5) * (0.2 + 1.4 * life)));
        int r = int(1 + life * c.h / 240);
        for (int v = -r; v <= r; ++v)
            for (int u = -r; u <= r; ++u)
                if (u * u + v * v <= r * r) c.put(x + u, y + v, 0xffc060);
    }
    int s = std::max(1, c.h / 720);
    char line[80];
    snprintf(line, sizeof line, "ammo %02d  health %03d  time %06.2f", 30 - int(t * 9) % 30, 100 - int(t * 3) % 60, t);
    c.text(20 * s, c.h - 30 * s, line, 0xf4f4f4, 2 * s);
    c.text(20 * s, 20 * s, "north gate   three left   ping 24", 0xe0e0e0, s);
    int m = c.h / 60;
    for (int i = -m; i <= m; ++i) {
        c.put(c.w / 2 + i, c.h / 2, 0x40ff40);
        c.put(c.w / 2, c.h / 2 + i, 0x40ff40);
    }
}

// An editor with small text: still for a second, then three lines further.
inline void text(Canvas c, double t)
{
    static const char* const words[] = {"when", "the", "window", "of", "a", "frame", "moves", "return", "value", "size", "const", "picture",
        "line", "rate", "wait", "until", "next", "let", "match", "queue", "sharp", "small", "text", "read"};
    int first = int(t) * 3, lh = 20;
    rows(c.h, [&](int y) {
        auto out = reinterpret_cast<uint32_t*>(c.at + size_t(y) * c.stride);
        for (int x = 0; x < c.w; ++x) out[x] = x < 260 ? 0x252a31 : 0x1c1f24;
    });
    static const uint32_t ink[] = {0xd4d7dd, 0x8fb8f0, 0xe0a870, 0x9ccf8a, 0xc596e0};
    for (int l = 0; l * lh < c.h; ++l) {
        int n = first + l, x = 280 + int(hash(uint32_t(n)) % 4) * 24, y = l * lh + 4;
        char num[8];
        snprintf(num, sizeof num, "%4d", n % 9999);
        c.text(200, y, num, 0x70757d, 2);
        c.text(16, y, words[hash(uint32_t(l + 991)) % 24], 0xa8adb5, 1);
        for (int k = 0; k < 14 && x < c.w - 40; ++k) {
            uint32_t h = hash(uint32_t(n * 31 + k));
            std::string w = words[h % 24];
            int size = l % 3 == 2 ? 1 : 2;
            c.text(x, y, w, ink[h / 24 % 5], size);
            x += int(w.size() + 1) * 6 * size;
        }
    }
    int cx = int(c.w * (0.5 + 0.3 * std::sin(t * 2))), cy = int(c.h * (0.5 + 0.3 * std::cos(t * 1.3)));
    for (int i = 0; i < 18; ++i)
        for (int j = 0; j <= i * 2 / 3; ++j) c.put(cx + j, cy + i, 0xffffff);
}

inline void draw(const std::string& name, Canvas c, double t) { name == "text" ? text(c, t) : game(c, t); }

} // namespace scenes
