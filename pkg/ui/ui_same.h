// Whether a frame is the one that is on the screen already. A program draws whenever something happened, and mostly nothing that one can
// see is other then; what is the same byte for byte is not handed to the graphics card again.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct UiSame {
    uint64_t sig;      // of the frame that was shown last
    uint64_t at_ns;    // and when that was
    bool     known;    // false after a picture, letters, the size or the look changed: then every frame is another one
} UiSame;

// Whatever was overlooked, and a card that starts anew by itself, is made good after so long.
#define UI_SAME_NS 60000000000uLL

static inline uint64_t ui_same_mix(uint64_t h, const void *p, uint64_t n) {
    const uint8_t *b = (const uint8_t *)p;
    h = (h ^ n) * 0x9E3779B97F4A7C15uLL;
    if (!b) return h;
    uint64_t lanes[4] = { h, h ^ 0xA0761D6478BD642FuLL, h ^ 0xE7037ED1A0B428DBuLL, h ^ 0x8EBC6AF09C88C6E3uLL };
    for (; n >= 32uLL; n -= 32uLL, b += 32) {
        uint64_t w[4];
        memcpy(w, b, 32);
        for (int i = 0; i < 4; i++) {
            lanes[i] = (lanes[i] ^ w[i]) * 0x9FB21C651E98DF25uLL;
            lanes[i] ^= lanes[i] >> 32;
        }
    }
    for (int i = 0; i < 4; i++) h = (h ^ lanes[i]) * 0x9E3779B97F4A7C15uLL, h ^= h >> 29;
    for (; n; n--, b++) h = (h ^ *b) * 0x100000001B3uLL;
    return h ^ h >> 32;
}

// True: leave it out. Else it is remembered as the one shown; `ui_same_failed` when showing it did not work.
static inline bool ui_same_frame(UiSame *s, uint64_t sig, uint64_t now_ns) {
    if (s->known && s->sig == sig && now_ns - s->at_ns < UI_SAME_NS) return true;
    s->known = true;
    s->sig = sig;
    s->at_ns = now_ns;
    return false;
}
static inline void ui_same_failed(UiSame *s) { s->known = false; }
