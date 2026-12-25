// What `desk.blood` asks of C. Each function answers 0 where a system has nothing for it.
#pragma once
#include <stdbool.h>
#include <stdint.h>

/// No answer within the time given, from `desk_child_hear`.
#define DESK_QUIET UINT64_MAX
/// How many programs can be run at once.
#define DESK_CHILDREN 8

// How a program is spoken to: through its input and output, the same but without the variables around
// this program, or through files 3 and 4, where a browser looks for the one who steers it.
enum { DESK_AT_INPUT = 0, DESK_ALONE = 1, DESK_AT_PIPES = 3 };

/// Makes `size` x `size` straight RGBA of the part of a premultiplied picture that has something on it.
/// `bgra` says in which order the picture has its colours. False when it is empty.
bool desk_fit(const uint8_t *from, uint32_t w, uint32_t h, int64_t pitch, bool bgra, uint32_t size, uint8_t *out);
/// The same for a part of it that is given.
void desk_shrink(const uint8_t *from, uint32_t w, uint32_t h, int64_t pitch, bool bgra, uint32_t size, uint8_t *out);

/// One film's header, the same on every system. Reads the newest picture of the `size` bytes mapped at
/// `at`: its size as `w << 32 | h`, or 0. With room for it in `out`, also copies what is on it.
uint64_t desk_film_picture(const uint8_t *at, uint64_t size, uint8_t *out, uint64_t cap);
/// Points `pixels` straight at the newest picture inside `at`, without copying. Answers `w << 32 | h`, or 0.
uint64_t desk_film_view(const uint8_t *at, uint64_t size, const uint8_t **pixels, uint64_t *bytes);
/// Uploads the newest picture mapped at `at` straight to `host`'s `image` slot (or a new one when 0).
/// Answers `(image << 32) | (w << 16) | h`, or 0.
uint64_t desk_film_upload(const uint8_t *at, uint64_t size, uint64_t host, uint64_t image);
/// Samples `sw` x `sh` RGBA pixels straight from the newest picture mapped at `at` into `out`.
uint64_t desk_film_sample_from(const uint8_t *at, uint64_t size, uint64_t sw, uint64_t sh, uint8_t *out, uint64_t cap);

/// Reading text aloud with the computer's voice. `say` waits until it ends, or until `stop` is called from another thread
/// for its `turn` or a later one. In a test nothing is spoken and nothing is opened: what would be said is added to the file
/// `KREW_TEST_SPEECH` names, and takes the milliseconds `KREW_TEST_SPEECH_HOLD` says.
uint64_t desk_speech_ready(void);
uint64_t desk_speech_say(const uint8_t *text, uint64_t len, uint64_t loud, uint64_t tongue, uint64_t turn, const uint8_t *device, uint64_t devlen);
uint64_t desk_speech_stop(uint64_t turn);
/// Whether a turn was ended.
bool     speech_over(uint64_t turn);
/// Windows: says the text into a file instead, and tells how many samples of it can be heard. 0 elsewhere.
uint64_t desk_speech_probe(const uint8_t *text, uint64_t len, uint64_t tongue, uint64_t turn);

uint64_t speech_ready_here(void);
uint64_t speech_say_here(const uint8_t *text, uint64_t len, uint64_t loud, uint64_t tongue, uint64_t turn, const uint8_t *device, uint64_t devlen);
