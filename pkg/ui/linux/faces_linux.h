// One open font file for every size it is drawn or measured at, shared by the renderer
// (text_linux.c, which holds the code) and the measurer (wgpu_linux.c).
#pragma once
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_SIZES_H
#include <hb.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    FT_Face    ft;   // shared with the other sizes of the same file
    FT_Size    size; // this one's own
    hb_font_t *hb;
} UiSized;

// Held around everything below and around any use of a face.
void       ui_faces_lock(void);
void       ui_faces_unlock(void);
FT_Library ui_faces_library(void);
// 'px_q4' is in quarter pixels; with 'fixed' a font of bitmaps gets its nearest size.
bool       ui_sized_open(UiSized *s, const char *path, int index, uint32_t px_q4, bool fixed);
void       ui_sized_close(UiSized *s);

// A face has one size at a time: this makes it this one's.
static inline FT_Face ui_sized_use(const UiSized *s) {
    if (s->ft->size != s->size) FT_Activate_Size(s->size);
    return s->ft;
}
