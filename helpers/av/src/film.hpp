// Pictures for the parent, by shared memory, as PROTOCOL.md lays it out.
#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <string>

extern "C" {
#include <libavutil/frame.h>
#include <libswscale/swscale.h>
}

class Film {
  public:
    // `poke` is called from another thread when flush() has something to do again.
    Film(std::string key, int w, int h, std::function<void()> poke);
    ~Film();
    Film(const Film&) = delete;
    void size(int w, int h);
    // Takes the newest picture (its own reference). Shown now, or once the last one has been seen.
    void offer(const AVFrame* frame, int turned);
    void flush();
    void seen();

    static void seen(const std::string& key);  // by name, from the parent
    static void sweep();                       // removes every file left

  private:
    bool grow(size_t bytes);
    void show();
    std::string key_;
    std::function<void()> poke_;
    std::mutex m_;
    int want_w_, want_h_;
    AVFrame* last_;
    int turned_ = 0;
    bool waiting_ = false;  // last_ has not been shown
    bool ready_ = true;     // the parent has taken what it was told of
    bool told_ = false;
    SwsContext* sws_ = nullptr;
    std::string path_, old_path_;
    uint8_t* map_ = nullptr;
    size_t map_size_ = 0, room_ = 0;
};

// Fits w x h into a box without growing it, even both ways.
void fit(int w, int h, int box_w, int box_h, int& out_w, int& out_h);
