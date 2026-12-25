// Pictures that lie on a graphics card (AVFrame with hw_frames_ctx), so that they need not go through memory.
#pragma once
#include <memory>

struct AVFrame;

// Scales them there, once and well, into NV12 as the card's encoders take it. Each who wants a size of its own has one.
class CardScaler {
  public:
    virtual ~CardScaler() = default;
    // Whether `from` lies on the card this was opened for; after a lost device it does not.
    virtual bool fits(const AVFrame* from) const = 0;
    // The caller frees it. Null when it failed.
    virtual AVFrame* make(const AVFrame* from, int w, int h) = 0;
};

// Null when the card cannot, or on systems without any of this: the picture is fetched and the processor does it.
std::unique_ptr<CardScaler> open_card_scaler(const AVFrame* like);

// The picture in memory, as it is. False when the card is gone.
bool fetch(const AVFrame* from, AVFrame* to);
