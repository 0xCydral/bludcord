// Pictures of a call: decoding other people's, and capturing and encoding our own.
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "film.hpp"
#include "rtp.hpp"

struct AVCodecContext;

bool can_decode(Codec codec);
void close_codec(AVCodecContext*);
// Only decoders from a short list, set up without surprises. Null if there is none.
AVCodecContext* open_decoder(int id, const void* parameters, bool live);

class Watcher {
  public:
    // `bad` asks for a new key frame, `sized` tells the real size. Both on the watcher's own thread.
    Watcher(std::string key, int w, int h, std::function<void()> bad, std::function<void(int, int)> sized);
    ~Watcher();
    void size(int w, int h) { film_.size(w, h); }
    void frame(Codec codec, Frame frame);

  private:
    void run();
    std::mutex m_;
    std::condition_variable wake_;
    std::deque<std::pair<Codec, Frame>> queue_;
    size_t bytes_ = 0;
    bool stop_ = false, poked_ = false, broken_ = false;
    std::function<void()> bad_;
    std::function<void(int, int)> sized_;
    Film film_;
    std::thread thread_;
};

// Where our own pictures come from. The pictures are handed to `got` on the source's own thread.
class Camera {
  public:
    using Got = std::function<void(AVFrame*)>;   // takes a reference if it wants to keep it
    using Gone = std::function<void(std::string why)>;
    virtual ~Camera() = default;
};

// Null, with `why` in plain words, if it cannot be opened.
std::unique_ptr<Camera> open_camera(const std::string& device, int w, int h, int fps, Camera::Got got, Camera::Gone gone, std::string& why);
// Waits while the person chooses what to share, unless `stopped` turns true.
std::unique_ptr<Camera> open_screen(int fps, Camera::Got got, Camera::Gone gone, std::string& why, std::function<bool()> stopped);
std::unique_ptr<Camera> open_pattern(int w, int h, int fps, Camera::Got got, Camera::Gone gone);  // for tests
struct CameraName {
    std::string id, name;
};
std::vector<CameraName> cameras();

// Encodes a source to H264 for one call.
class Share {
  public:
    struct Plan {
        std::string what, device;  // "camera" or "screen"
        int w = 1280, h = 720, fps = 30;
        bool sound = false;
    };
    using Send = std::function<void(const uint8_t* data, size_t size, bool key, int64_t at_us)>;
    // `began` is called with the first picture of the source, whether or not anybody looks; `ended`
    // at most once, when the source stops of itself or never started.
    Share(Plan plan, Send send, std::function<void()> began, std::function<void(std::string)> ended);
    ~Share();
    const Plan& plan() const { return plan_; }
    void need_key() { key_ = true; poke(); }
    void want(int quality, double pixels);          // from the server: 0 pauses
    void loss(double part, double limit);           // how the line does; limit in bits, 0 if unknown
    int rate() const { return rate_; }
    // Whether the person sees what they show, as a film of that name.
    void mirror(bool on, const std::string& key, int w, int h);

  private:
    void run();
    void poke();
    bool open_encoder(int w, int h);
    void close_encoder();
    Plan plan_;
    Send send_;
    std::function<void()> began_;
    std::function<void(std::string)> ended_;
    std::mutex m_;
    std::condition_variable wake_;
    bool stop_ = false;
    AVFrame* newest_;
    bool fresh_ = false;
    std::mutex mirror_m_;  // never taken while holding m_
    std::unique_ptr<Film> mirror_;
    std::atomic<bool> mirror_poked_{false};
    std::atomic<bool> key_{true};
    std::atomic<int> quality_{100};
    std::atomic<double> pixels_{0};
    std::atomic<int> rate_{0};
    int most_ = 0;
    int64_t raised_ = 0, lowered_ = 0;
    AVCodecContext* enc_ = nullptr;
    int enc_rate_ = 0;
    SwsContext* sws_ = nullptr;
    std::thread thread_;
};
