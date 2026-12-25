// What gives way when bits are short (Yield in video.hpp): goes as far as needed, comes back, and does not swing. No arguments.
// Built by hand against the helper's objects, as picture.cpp is.
#include <cstdio>

#include "../src/video.hpp"

static int bad = 0;

// A minute and a half of a scene that needs `coarse` when nothing gives way; each step makes it 5 finer. How often it changed, and where it ended.
static void scene(const char* name, Yield& y, int64_t& at, int coarse, int seconds, int end, int most_changes)
{
    int changes = 0;
    for (int i = 0; i < seconds * 30; ++i) {
        at += 33333;
        changes += y.add(coarse - 5 * y.level() + i % 3 - 1, at, 30);
    }
    bool good = y.level() == end && changes <= most_changes;
    printf("%s %s: level %d after %d changes\n", good ? "ok  " : "FAIL", name, y.level(), changes);
    bad += !good;
}

int main()
{
    Yield y;
    int64_t at = 1000000;
    scene("enough bits", y, at, 22, 30, 0, 0);
    scene("a little short", y, at, 35, 90, 1, 1);
    scene("far too short", y, at, 46, 90, 2, 1);
    scene("enough again", y, at, 22, 90, 0, 2);
    scene("just before the edge", y, at, 32, 90, 0, 0);
    scene("on the edge it goes one way and stays", y, at, 33, 90, 1, 1);
    Yield other;
    at = 1000000;
    for (int i = 0; i < 300; ++i) other.add(-1, at += 33333, 30);  // an encoder that does not say
    scene("one that says nothing changes nothing", other, at, 22, 1, 0, 0);
    return bad != 0;
}
