// Turns pictures into what goes over the line.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "rtp.hpp"

struct AVFrame;
struct AVBufferRef;

struct EncoderPlan {
    Codec codec = Codec::H264;
    int w = 1280, h = 720, fps = 30;
    int rate = 2500000;          // bits a second
    bool clear = false;          // text and desktops rather than motion
    AVBufferRef* card = nullptr; // the pictures lie on a graphics card: the frames' own AVHWFramesContext
};

class Encoder {
  public:
    using Out = std::function<void(const uint8_t* data, size_t size, bool key)>;
    virtual ~Encoder() = default;
    // `f` is in format(), of the size of the plan. Nothing may come out (a picture left out to keep the rate).
    // False: this encoder is broken, and another has to be opened.
    virtual bool encode(AVFrame* f, bool key, int64_t ms, const Out& out) = 0;
    virtual void rate(int bps) = 0;
    // Whether it shares its bits out by the time of each picture. If not, it takes plan.fps for granted.
    virtual bool by_time() const { return true; }
    virtual int format() const = 0;  // an AVPixelFormat
    virtual const char* name() const = 0;
    // How coarse the last picture had to be, 0 to 51 as H.264 counts; -1 when the encoder does not say.
    virtual int coarse() { return -1; }
};

// The processor's encoder, for H264 alone. Null if there is none.
std::unique_ptr<Encoder> open_soft_encoder(const EncoderPlan& plan);

// One of the graphics card for pictures that lie on it already (plan.card). Null if it has none for this codec.
std::unique_ptr<Encoder> open_card_encoder(const EncoderPlan& plan);

// Which of AV1 and H265 a card of this computer encodes, the better one first. Found out once, on a thread of its own, which
// card_codecs_look() begins; empty until then, and on systems where no picture lies on a card.
void card_codecs_look();
std::vector<Codec> card_codecs();

// The most that is worth sending for a size: above it nobody sees a difference (docs in README.md, "How many bits").
int share_natural_rate(int w, int h, int fps);
