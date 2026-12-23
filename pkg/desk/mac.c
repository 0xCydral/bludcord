// macOS: its emoji, and memory given back. Everything else it does for programs is in `ui.desktop`.
#include "desk.h"
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#include <malloc/malloc.h>
#include <stdlib.h>

uint64_t desk_huge(uint64_t on) { (void)on; return 0; }
uint64_t desk_trim(void) { return malloc_zone_pressure_relief(NULL, 0); }

/// Fonts are asked for by pattern only with Fontconfig.
uint64_t desk_font(const uint8_t *name, uint64_t len, uint8_t *out, uint64_t cap) {
    (void)name; (void)len; (void)out; (void)cap;
    return 0;
}

/// Whether a line is written in the font it was asked for in, and not in one that stands in for it.
static bool all_in(CTLineRef line, CFStringRef want) {
    CFArrayRef runs = CTLineGetGlyphRuns(line);
    bool       good = CFArrayGetCount(runs) > 0;
    for (CFIndex i = 0; good && i < CFArrayGetCount(runs); i++) {
        CFDictionaryRef how = CTRunGetAttributes((CTRunRef)CFArrayGetValueAtIndex(runs, i));
        CTFontRef       f = (CTFontRef)CFDictionaryGetValue(how, kCTFontAttributeName);
        CFStringRef     name = f ? CTFontCopyPostScriptName(f) : NULL;
        good = name && CFEqual(name, want);
        if (name) CFRelease(name);
    }
    return good;
}

uint64_t desk_emoji(const uint8_t *text, uint64_t len, uint64_t size, uint8_t *out, uint64_t cap) {
    enum { WIDE = 256 };
    if (!text || len == 0 || len > 128 || size == 0 || size > 512 || !out || cap < size * size * 4) return 0;
    uint64_t        ok = 0;
    CFStringRef     name = CFSTR("AppleColorEmoji");
    CFStringRef     s = CFStringCreateWithBytes(NULL, text, (CFIndex)len, kCFStringEncodingUTF8, false);
    CTFontRef       font = CTFontCreateWithName(name, 160, NULL);
    CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    uint8_t        *px = calloc(WIDE * WIDE, 4);
    if (s && font && rgb && px) {
        const void     *k[] = { kCTFontAttributeName }, *v[] = { font };
        CFDictionaryRef how = CFDictionaryCreate(NULL, k, v, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        CFAttributedStringRef said = CFAttributedStringCreate(NULL, s, how);
        CTLineRef             line = CTLineCreateWithAttributedString(said);
        CGContextRef          c = CGBitmapContextCreate(px, WIDE, WIDE, 8, WIDE * 4, rgb, (uint32_t)kCGImageAlphaPremultipliedLast | (uint32_t)kCGBitmapByteOrder32Big);
        if (line && c && all_in(line, name)) {
            CGContextSetTextPosition(c, 16, 56);
            CTLineDraw(line, c);
            CGContextFlush(c);
            ok = desk_fit(px, WIDE, WIDE, WIDE * 4, false, (uint32_t)size, out);
        }
        if (c) CGContextRelease(c);
        if (line) CFRelease(line);
        if (said) CFRelease(said);
        if (how) CFRelease(how);
    }
    free(px);
    if (rgb) CGColorSpaceRelease(rgb);
    if (font) CFRelease(font);
    if (s) CFRelease(s);
    return ok;
}
