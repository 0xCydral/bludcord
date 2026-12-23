// Linux: how the C libraries here treat memory, and which fonts there are.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "desk.h"
#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_COLOR_H
#include <hb-ft.h>
#include <hb.h>
#include <malloc.h>
#include <pthread.h>
#include <string.h>
#include <sys/prctl.h>

// The C libraries here, the graphics driver first among them, free much of what they take while
// starting. By default most of that stays with the program: every thread has a heap of its own, and
// the size from which memory goes straight back grows with use.
__attribute__((constructor)) static void thrift(void) {
    mallopt(M_ARENA_MAX, 1);
    mallopt(M_MMAP_THRESHOLD, 128 * 1024);
    mallopt(M_TRIM_THRESHOLD, 128 * 1024);
    prctl(PR_SET_THP_DISABLE, 1, 0, 0, 0);
}

uint64_t desk_huge(uint64_t on) {
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    static unsigned        n;
    pthread_mutex_lock(&mu);
    if (on) n++; else if (n) n--;
    prctl(PR_SET_THP_DISABLE, n ? 0 : 1, 0, 0, 0);
    pthread_mutex_unlock(&mu);
    return 0;
}

uint64_t desk_trim(void) { return (uint64_t)malloc_trim(0); }

/// The best match for a Fontconfig pattern such as `sans-serif:italic`, to be destroyed by who asks.
static FcPattern *match(const char *pattern) {
    if (!FcInit()) return NULL;
    FcPattern *pat = FcNameParse((const FcChar8 *)pattern);
    if (!pat) return NULL;
    FcConfigSubstitute(NULL, pat, FcMatchPattern);
    FcDefaultSubstitute(pat);
    FcResult   res = FcResultNoMatch;
    FcPattern *m = FcFontMatch(NULL, pat, &res);
    FcPatternDestroy(pat);
    return m;
}

uint64_t desk_font(const uint8_t *name, uint64_t len, uint8_t *out, uint64_t cap) {
    char buf[128];
    if (!name || len == 0 || len >= sizeof buf || !out) return 0;
    memcpy(buf, name, len);
    buf[len] = 0;
    FcPattern *m = match(buf);
    FcChar8   *file = NULL;
    uint64_t   n = 0;
    if (m && FcPatternGetString(m, FC_FILE, 0, &file) == FcResultMatch && file) {
        n = strlen((const char *)file);
        if (n > cap) n = 0;
        memcpy(out, file, n);
    }
    if (m) FcPatternDestroy(m);
    return n;
}

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static bool            tried;
static FT_Library      lib;
static FT_Face         face;
static hb_font_t      *font;

static void open_font(void) {
    tried = true;
    if (FT_Init_FreeType(&lib) != 0) return;
    FcPattern *m = match("emoji:color=true");
    FcChar8   *file = NULL;
    int        index = 0;
    if (m && FcPatternGetString(m, FC_FILE, 0, &file) == FcResultMatch) {
        FcPatternGetInteger(m, FC_INDEX, 0, &index);
        if (FT_New_Face(lib, (const char *)file, index, &face) == 0) {
            if (!FT_HAS_COLOR(face)) {
                FT_Done_Face(face);
                face = NULL;
            } else {
                // A font of bitmaps has fixed sizes: take the largest. One of outlines is drawn at 128.
                if (face->num_fixed_sizes > 0) {
                    int best = 0;
                    for (int i = 1; i < face->num_fixed_sizes; i++)
                        if (face->available_sizes[i].height > face->available_sizes[best].height) best = i;
                    FT_Select_Size(face, best);
                } else {
                    FT_Set_Pixel_Sizes(face, 0, 128);
                }
                font = hb_ft_font_create_referenced(face);
            }
        }
    }
    if (m) FcPatternDestroy(m);
}

uint64_t desk_emoji(const uint8_t *text, uint64_t len, uint64_t size, uint8_t *out, uint64_t cap) {
    if (!text || len == 0 || len > 128 || size == 0 || size > 512 || !out || cap < size * size * 4) return 0;
    uint64_t ok = 0;
    pthread_mutex_lock(&mu);
    if (!tried) open_font();
    hb_buffer_t *buf = font ? hb_buffer_create() : NULL;
    if (buf) {
        hb_buffer_add_utf8(buf, (const char *)text, (int)len, 0, (int)len);
        hb_buffer_guess_segment_properties(buf);
        hb_shape(font, buf, NULL, 0);
        unsigned int     n = 0;
        hb_glyph_info_t *info = hb_buffer_get_glyph_infos(buf, &n);
        // More than one glyph with a picture means the font does not know the sequence; its first is
        // still the closest thing to it.
        uint32_t gid = 0;
        for (unsigned int i = 0; i < n && !gid; i++) gid = info[i].codepoint;
        if (gid && FT_Load_Glyph(face, gid, FT_LOAD_COLOR) == 0 && FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) == 0) {
            const FT_Bitmap *bm = &face->glyph->bitmap;
            if (bm->pixel_mode == FT_PIXEL_MODE_BGRA && bm->width > 0 && bm->rows > 0) {
                // With a negative pitch the last row comes first.
                const uint8_t *top = bm->pitch >= 0 ? bm->buffer : bm->buffer + (int64_t)(bm->rows - 1) * -bm->pitch;
                desk_shrink(top, bm->width, bm->rows, bm->pitch, true, (uint32_t)size, out);
                ok = 1;
            }
        }
        hb_buffer_destroy(buf);
    }
    pthread_mutex_unlock(&mu);
    return ok;
}
