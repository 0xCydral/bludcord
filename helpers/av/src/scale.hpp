// One good scaling, on the processor.
#pragma once

struct AVFrame;
struct SwsContext;

class Scaler {
  public:
    ~Scaler();
    Scaler() = default;
    Scaler(const Scaler&) = delete;
    // Fills `to`, whose size, format, colour space and buffer are set, from `from`. RGB counts as full range.
    bool scale(const AVFrame* from, AVFrame* to);

  private:
    SwsContext* sws_ = nullptr;
    int key_[9] = {};
};
