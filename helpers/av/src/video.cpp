#include "video.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
}

#if defined(__has_include) && __has_include(<wels/codec_api.h>)
#define HAVE_OPENH264_DIRECT 1
#include <wels/codec_api.h>
#else
#define HAVE_OPENH264_DIRECT 0
#endif

static AVCodecID id_of(Codec c)
{
    switch (c) {
    case Codec::H264: return AV_CODEC_ID_H264;
    case Codec::H265: return AV_CODEC_ID_HEVC;
    case Codec::VP8: return AV_CODEC_ID_VP8;
    case Codec::VP9: return AV_CODEC_ID_VP9;
    case Codec::AV1: return AV_CODEC_ID_AV1;
    default: return AV_CODEC_ID_NONE;
    }
}

// The software decoders by name: the first that is there is taken.
static const AVCodec* decoder(int id)
{
    if (id == AV_CODEC_ID_AV1) return avcodec_find_decoder_by_name("libdav1d");
    static const int known[] = {AV_CODEC_ID_H264, AV_CODEC_ID_HEVC, AV_CODEC_ID_VP8, AV_CODEC_ID_VP9, AV_CODEC_ID_MPEG4,
        AV_CODEC_ID_MJPEG, AV_CODEC_ID_GIF, AV_CODEC_ID_OPUS, AV_CODEC_ID_VORBIS, AV_CODEC_ID_AAC, AV_CODEC_ID_MP3,
        AV_CODEC_ID_FLAC, AV_CODEC_ID_ALAC, AV_CODEC_ID_AC3, AV_CODEC_ID_PCM_S16LE, AV_CODEC_ID_PCM_S24LE, AV_CODEC_ID_PCM_S32LE,
        AV_CODEC_ID_PCM_F32LE, AV_CODEC_ID_PCM_U8, AV_CODEC_ID_PCM_S16BE};
    if (std::find(std::begin(known), std::end(known), id) == std::end(known)) return nullptr;
    return avcodec_find_decoder(AVCodecID(id));
}

bool can_decode(Codec c) { return decoder(id_of(c)) != nullptr; }

void close_codec(AVCodecContext* c) { avcodec_free_context(&c); }

AVCodecContext* open_decoder(int id, const void* parameters, bool live)
{
    auto codec = decoder(id);
    if (!codec) return nullptr;
    auto c = avcodec_alloc_context3(codec);
    if (!c) return nullptr;
    if (parameters && avcodec_parameters_to_context(c, static_cast<const AVCodecParameters*>(parameters)) < 0) {
        close_codec(c);
        return nullptr;
    }
    c->max_pixels = 8192 * 4608;
    c->max_samples = 48000 * 10;
    if (c->codec_type == AVMEDIA_TYPE_VIDEO) {
        c->thread_count = 4;
        if (live) {
            c->flags |= AV_CODEC_FLAG_LOW_DELAY;
            c->thread_type = FF_THREAD_SLICE;
        }
    }
    AVDictionary* options = nullptr;
    if (live && id == AV_CODEC_ID_AV1) av_dict_set(&options, "max_frame_delay", "1", 0);
    int r = avcodec_open2(c, codec, &options);
    av_dict_free(&options);
    if (r < 0) {
        close_codec(c);
        return nullptr;
    }
    return c;
}

// ---- other people's

Watcher::Watcher(std::string key, int w, int h, std::function<void()> bad, std::function<void(int, int)> sized)
  : bad_(std::move(bad)), sized_(std::move(sized)), film_(std::move(key), w, h, [this] {
        std::lock_guard lock(m_);
        poked_ = true;
        wake_.notify_one();
    })
{
    thread_ = std::thread([this] { run(); });
}

Watcher::~Watcher()
{
    {
        std::lock_guard lock(m_);
        stop_ = true;
        wake_.notify_one();
    }
    thread_.join();
}

void Watcher::frame(Codec codec, Frame frame)
{
    std::lock_guard lock(m_);
    if (bytes_ > 16 << 20 || queue_.size() > 90) {  // this machine cannot keep up: start again at a key frame
        queue_.clear();
        bytes_ = 0;
        broken_ = true;
    }
    bytes_ += frame.data.size();
    queue_.emplace_back(codec, std::move(frame));
    wake_.notify_one();
}

void Watcher::run()
{
    name_thread("av-watch");
    AVCodecContext* dec = nullptr;
    Codec now = Codec::None;
    auto pkt = av_packet_alloc();
    auto pic = av_frame_alloc();
    int w = 0, h = 0, failures = 0;
    std::unique_lock lock(m_);
    while (!stop_) {
        wake_.wait(lock, [&] { return stop_ || poked_ || !queue_.empty(); });
        if (stop_) break;
        if (std::exchange(poked_, false)) {
            lock.unlock();
            film_.flush();
            lock.lock();
            continue;
        }
        auto [codec, f] = std::move(queue_.front());
        queue_.pop_front();
        bytes_ -= std::min(bytes_, f.data.size());
        bool skip = broken_ && !f.key;
        if (f.key) broken_ = false;
        lock.unlock();
        if (skip) bad_();
        else {
            if (codec != now) {
                close_codec(dec);
                dec = open_decoder(id_of(codec), nullptr, true);
                now = codec;
            }
            if (dec && av_new_packet(pkt, int(f.data.size())) == 0) {
                memcpy(pkt->data, f.data.data(), f.data.size());
                if (f.key) pkt->flags |= AV_PKT_FLAG_KEY;
                int r = avcodec_send_packet(dec, pkt);
                av_packet_unref(pkt);
                bool got = false;
                while (r >= 0 && avcodec_receive_frame(dec, pic) == 0) {
                    got = true;
                    failures = 0;
                    if (pic->width != w || pic->height != h) sized_(w = pic->width, h = pic->height);
                    film_.offer(pic, 0);
                    av_frame_unref(pic);
                }
                if (r < 0 || (!got && ++failures > 10)) {
                    failures = 0;
                    bad_();
                }
            }
        }
        lock.lock();
    }
    lock.unlock();
    av_frame_free(&pic);
    av_packet_free(&pkt);
    close_codec(dec);
}

// ---- one source for several

Feed::Feed() : last_(av_frame_alloc()) {}

Feed::~Feed() { av_frame_free(&last_); }

void Feed::offer(AVFrame* f)
{
    std::lock_guard lock(m_);
    av_frame_unref(last_);
    av_frame_ref(last_, f);
    for (auto& [number, got] : got_) got(f);
}

int Feed::join(Camera::Got got)
{
    std::lock_guard lock(m_);
    if (last_->width > 0) got(last_);
    got_[next_] = std::move(got);
    return next_++;
}

void Feed::leave(int number)
{
    std::lock_guard lock(m_);
    got_.erase(number);
}

void Feed::size(int& w, int& h) const
{
    std::lock_guard lock(m_);
    w = last_->width;
    h = last_->height;
}

namespace {

class Fed : public Camera {
  public:
    Fed(std::shared_ptr<Feed> feed, Got got) : feed_(std::move(feed)), number_(feed_->join(std::move(got))) {}
    ~Fed() override { feed_->leave(number_); }

  private:
    std::shared_ptr<Feed> feed_;
    int number_;
};

} // namespace

std::unique_ptr<Camera> open_feed(std::shared_ptr<Feed> feed, Camera::Got got)
{
    return std::make_unique<Fed>(std::move(feed), std::move(got));
}

// ---- our own

static void normalize(Share::Plan& plan)
{
    if (plan.w > 0) plan.w = std::clamp(plan.w, 64, 3840) / 2 * 2;
    else plan.w = 0;  // as large as the source is
    if (plan.h > 0) plan.h = std::clamp(plan.h, 64, 2160) / 2 * 2;
    else plan.h = 0;
    plan.fps = std::clamp(plan.fps, 1, 60);
}

int share_natural_rate(int w, int h, int fps)
{
    // About 0.07 bits for a pixel at 30 pictures a second; more pictures cost less each.
    double most = 0.07 * double(std::max(1, w)) * double(std::max(1, h)) * std::pow(fps / 30.0, 0.7) * 30;
    return int(std::clamp(most, 300000.0, 16000000.0));
}

int share_top_rate(int w, int h, int fps)
{
    // Never above 8 Mbit/s unless Discord's server allows more by its own word.
    return std::min(share_natural_rate(w, h, fps), 8000000);
}

Share::Share(Plan plan, Send send, std::function<void()> began, std::function<void(std::string)> ended,
             std::function<void(std::string)> renewed)
  : plan_(std::move(plan)), send_(std::move(send)), began_(std::move(began)), ended_(std::move(ended)),
    renewed_(std::move(renewed)), newest_(av_frame_alloc())
{
    normalize(plan_);
    next_plan_ = plan_;
    to_ = std::move(plan_.to);
    source_fps_ = plan_.source_fps;
    thread_ = std::thread([this] { run(); });
}

void Share::change(Plan plan)
{
    normalize(plan);
    std::lock_guard lock(m_);
    if (plan_.what != "screen" || plan.what != "screen") return;
    if (screen_asks()) plan.source = plan_.source;  // the desktop asks itself; the source is ignored
    next_plan_ = std::move(plan);
    change_pending_ = true;
    wake_.notify_all();
}

Share::~Share()
{
    mirror(false, "", 0, 0);
    {
        std::lock_guard lock(m_);
        stop_ = true;
        wake_.notify_all();
    }
    thread_.join();
    av_frame_free(&newest_);
    sws_freeContext(sws_);
}

void Share::mirror(bool on, const std::string& key, int w, int h)
{
    std::unique_ptr<Film> old;
    std::lock_guard lock(mirror_m_);
    if (!on) old = std::move(mirror_);
    else if (mirror_) mirror_->size(w, h);
    else mirror_ = std::make_unique<Film>(key, w, h, [this] {
        mirror_poked_ = true;
        poke();
    });
}

void Share::poke()
{
    std::lock_guard lock(m_);
    wake_.notify_all();
}

void Share::want(int quality, double pixels)
{
    if (quality > 0 && quality_ == 0) key_ = true;
    quality_ = quality;
    pixels_ = pixels;
    poke();
}

void Share::set_rate(int bps)
{
    // Direct sharing reaches 25 Mbit/s at 1440p60; Discord's own ceiling stays as its server sets it.
    rate_ = std::clamp(bps, 150000, 25000000);
}

static void encoder_rate(AVCodecContext* c, int rate)
{
    c->bit_rate = c->rc_max_rate = rate;
    // About 200 ms of VBV buffer so keyframes do not burst across the line.
    c->rc_buffer_size = std::max(rate / 5, 30000);
}

void Share::update_encoder_rate(int rate)
{
#if HAVE_OPENH264_DIRECT
    if (openh264_) {
        auto* svc = static_cast<ISVCEncoder*>(openh264_);
        int max_rate = int(std::min<int64_t>(int64_t(rate) * 115 / 100, 25000000));
        SBitrateInfo mi_all{SPATIAL_LAYER_ALL, max_rate};
        SBitrateInfo bi_all{SPATIAL_LAYER_ALL, rate};
        SBitrateInfo mi0{SPATIAL_LAYER_0, max_rate};
        SBitrateInfo bi0{SPATIAL_LAYER_0, rate};
        svc->SetOption(ENCODER_OPTION_MAX_BITRATE, &mi_all);
        svc->SetOption(ENCODER_OPTION_MAX_BITRATE, &mi0);
        svc->SetOption(ENCODER_OPTION_BITRATE, &bi_all);
        svc->SetOption(ENCODER_OPTION_BITRATE, &bi0);
        enc_rate_ = rate;
        return;
    }
#endif
    if (enc_) {
        encoder_rate(enc_, rate);
        enc_rate_ = rate;
    }
}

bool Share::open_encoder(int w, int h, int fps)
{
    close_encoder();
    most_ = allowed_ ? allowed_ : share_top_rate(w, h, fps);
    if (!rate_) rate_ = std::min(most_, 2500000);
    else if (int most = allowed_ ? allowed_ : share_natural_rate(w, h, fps); rate_ > most) rate_ = most;
    old_most_ = most_;
    enc_w_ = w;
    enc_h_ = h;
    enc_fps_ = fps;
    int cores = std::max(2, int(std::thread::hardware_concurrency()));
    if (auto codec = avcodec_find_encoder_by_name("libx264")) {
        auto c = avcodec_alloc_context3(codec);
        c->width = w;
        c->height = h;
        c->pix_fmt = AV_PIX_FMT_YUV420P;
        c->time_base = {1, 1000};
        c->framerate = {fps, 1};
        c->gop_size = fps * 60;
        c->max_b_frames = 0;
        c->thread_count = w * h > 1000000 ? std::min(8, cores) : 2;
        c->colorspace = AVCOL_SPC_BT709;
        c->color_primaries = AVCOL_PRI_BT709;
        c->color_trc = AVCOL_TRC_BT709;
        c->color_range = AVCOL_RANGE_MPEG;
        encoder_rate(c, rate_);
        AVDictionary* o = nullptr;
        av_dict_set(&o, "preset", w * h * fps > 1280 * 720 * 45 ? "superfast" : "veryfast", 0);
        av_dict_set(&o, "tune", "zerolatency", 0);
        av_dict_set(&o, "profile", "baseline", 0);
        av_dict_set(&o, "forced-idr", "1", 0);
        int r = avcodec_open2(c, codec, &o);
        av_dict_free(&o);
        if (r == 0) {
            enc_ = c;
            enc_rate_ = rate_;
            say("encoding %dx%d at %d kbit with libx264", w, h, enc_rate_ / 1000);
            return true;
        }
        close_codec(c);
    }
#if HAVE_OPENH264_DIRECT
    {
        // Drive OpenH264 directly: FFmpeg's libopenh264 wrapper never updates bitrate after open
        // and leaves frame timestamps zeroed, which breaks live congestion control.
        ISVCEncoder* svc = nullptr;
        if (WelsCreateSVCEncoder(&svc) == 0 && svc) {
            int quiet = WELS_LOG_QUIET;
            svc->SetOption(ENCODER_OPTION_TRACE_LEVEL, &quiet);
            SEncParamExt param{};
            svc->GetDefaultParams(&param);
            int rate = rate_;
            int max_rate = int(std::min<int64_t>(int64_t(rate) * 115 / 100, 25000000));
            param.iUsageType = CAMERA_VIDEO_REAL_TIME;
            param.iPicWidth = w;
            param.iPicHeight = h;
            param.iTargetBitrate = rate;
            param.iMaxBitrate = max_rate;
            param.iRCMode = RC_TIMESTAMP_MODE;
            param.fMaxFrameRate = float(fps);
            param.iTemporalLayerNum = 1;
            param.iSpatialLayerNum = 1;
            param.iComplexityMode = w * h > 1000000 ? LOW_COMPLEXITY : MEDIUM_COMPLEXITY;
            param.uiIntraPeriod = unsigned(fps * 60);
            param.eSpsPpsIdStrategy = CONSTANT_ID;
            param.bPrefixNalAddingCtrl = false;
            param.iEntropyCodingModeFlag = 0;
            param.bEnableFrameSkip = true;
            param.bEnableDenoise = false;
            param.bEnableBackgroundDetection = true;
            param.bEnableAdaptiveQuant = true;
            param.bEnableLongTermReference = false;
            param.iLoopFilterDisableIdc = 0;
            param.iMultipleThreadIdc = static_cast<unsigned short>(w * h > 1000000 ? std::min(8, cores) : 2);
            auto& l0 = param.sSpatialLayers[0];
            l0.iVideoWidth = w;
            l0.iVideoHeight = h;
            l0.fFrameRate = float(fps);
            l0.iSpatialBitrate = rate;
            l0.iMaxSpatialBitrate = max_rate;
            l0.uiProfileIdc = PRO_BASELINE;
            l0.bColorDescriptionPresent = true;
            l0.bFullRange = false;
            l0.uiColorMatrix = AVCOL_SPC_BT709;
            l0.uiColorPrimaries = AVCOL_PRI_BT709;
            l0.uiTransferCharacteristics = AVCOL_TRC_BT709;
            l0.bVideoSignalTypePresent = true;
            if (svc->InitializeExt(&param) == cmResultSuccess) {
                openh264_ = svc;
                enc_rate_ = rate;
                enc_real_fps_ = float(fps);
                say("encoding %dx%d at %d kbit with openh264", w, h, enc_rate_ / 1000);
                return true;
            }
            WelsDestroySVCEncoder(svc);
        }
    }
#endif
    if (auto codec = avcodec_find_encoder_by_name("libopenh264")) {
        auto c = avcodec_alloc_context3(codec);
        c->width = w;
        c->height = h;
        c->pix_fmt = AV_PIX_FMT_YUV420P;
        c->time_base = {1, 1000};
        c->framerate = {fps, 1};
        c->gop_size = fps * 60;
        c->max_b_frames = 0;
        c->thread_count = w * h > 1000000 ? std::min(8, cores) : 2;
        c->colorspace = AVCOL_SPC_BT709;
        c->color_primaries = AVCOL_PRI_BT709;
        c->color_trc = AVCOL_TRC_BT709;
        c->color_range = AVCOL_RANGE_MPEG;
        encoder_rate(c, rate_);
        AVDictionary* o = nullptr;
        av_dict_set(&o, "rc_mode", "bitrate", 0);
        av_dict_set(&o, "allow_skip_frames", "1", 0);
        int r = avcodec_open2(c, codec, &o);
        av_dict_free(&o);
        if (r == 0) {
            enc_ = c;
            enc_rate_ = rate_;
            say("encoding %dx%d at %d kbit with libopenh264", w, h, enc_rate_ / 1000);
            return true;
        }
        close_codec(c);
    }
    return false;
}

void Share::close_encoder()
{
#if HAVE_OPENH264_DIRECT
    if (openh264_) {
        auto* svc = static_cast<ISVCEncoder*>(openh264_);
        svc->Uninitialize();
        WelsDestroySVCEncoder(svc);
        openh264_ = nullptr;
    }
#endif
    close_codec(enc_);
    enc_ = nullptr;
}

void Share::run()
{
    name_thread("av-share");
    bool over = false;
    std::string over_why;
    bool tell_renewed = false;
    std::atomic<bool> first{true};
    std::atomic<int> gen{0};
    // What a new source says before it takes over: a window in which nothing moves has only one picture to give.
    AVFrame* early = av_frame_alloc();
    bool early_over = false;
    std::string early_why;
    Plan plan;
    {
        std::lock_guard lock(m_);
        plan = plan_;
    }
    std::unique_ptr<Camera> source;
    auto make = [&](const Plan& cfg, int my, std::string& why) -> std::unique_ptr<Camera> {
        auto got = [&, my](AVFrame* f) {
            {
                std::lock_guard lock(m_);
                if (my > gen.load()) {
                    av_frame_unref(early);
                    av_frame_ref(early, f);
                    return;
                }
                if (my < gen.load()) return;
            }
            if (first.exchange(false)) began_();
            {
                std::lock_guard lock(mirror_m_);
                if (mirror_) mirror_->offer(f, 0);
            }
            if (to_) to_->offer(f);
            std::lock_guard lock(m_);
            if (gen.load() != my) return;
            av_frame_unref(newest_);
            if (av_frame_ref(newest_, f) == 0) fresh_ = true;
            wake_.notify_all();
        };
        auto gone = [&, my](std::string reason) {
            std::lock_guard lock(m_);
            if (my > gen.load()) {
                early_over = true;
                early_why = std::move(reason);
                return;
            }
            if (my < gen.load()) return;
            over = true;
            over_why = std::move(reason);
            wake_.notify_all();
        };
        if (cfg.from) return open_feed(cfg.from, std::move(got));
        // Opening a portal may wait for the person to choose a window; the destructor waits with us then.
        if (cfg.what == "camera") return open_camera(cfg.device, cfg.w, cfg.h, cfg.fps, std::move(got), std::move(gone), why);
        return open_screen(cfg.source, std::max(cfg.fps, source_fps_), std::move(got), std::move(gone), why, [this] {
            std::lock_guard lock(m_);
            return stop_;
        });
    };
    {
        int my = ++gen;
        std::string why;
        source = make(plan, my, why);
        if (!source) {
            std::lock_guard lock(m_);
            if (!stop_) {
                over = true;
                over_why = std::move(why);
            }
        }
    }
    auto yuv = av_frame_alloc();
    auto src = av_frame_alloc();
    auto pkt = av_packet_alloc();
    int64_t step = 1000000 / plan.fps, next = now_us(), began = next, last_key = 0, last_sent = 0;
    int64_t last_fresh_at = 0, fps_set_at = 0;
    double ema_step_us = double(step);
    int still = 0;
    int w = 0, h = 0;
    std::unique_lock lock(m_);
    while (!stop_ && !over) {
        if (mirror_poked_.exchange(false)) {
            lock.unlock();
            {
                std::lock_guard mirror_lock(mirror_m_);
                if (mirror_) mirror_->flush();
            }
            lock.lock();
            continue;
        }
        if (std::exchange(change_pending_, false)) {
            Plan target = next_plan_;
            bool moved = target.source != plan.source;
            lock.unlock();
            if (!moved) {
                {
                    std::lock_guard l(m_);
                    plan_ = target;
                }
                plan = target;
                step = 1000000 / plan.fps;
                last_key = 0;
                key_ = true;
                tell_renewed = true;
                lock.lock();
                continue;
            }
            std::string why;
            int candidate = gen.load() + 1;
            auto next_source = make(target, candidate, why);
            if (!next_source) {
                // The old source was never touched; it goes on and the person is told why not the new one.
                if (why.empty()) why = "The screen could not be captured.";
                if (renewed_) renewed_(why);
                lock.lock();
                av_frame_unref(early);
                early_over = false;
                continue;
            }
            AVFrame* seen = nullptr;
            {
                std::lock_guard l(m_);
                plan_ = target;
                gen.store(candidate);
                av_frame_unref(newest_);
                fresh_ = early->width > 0;
                if (fresh_) {
                    seen = av_frame_clone(early);
                    av_frame_move_ref(newest_, early);
                }
                if (early_over) {
                    over = true;
                    over_why = std::move(early_why);
                }
            }
            if (seen) {
                if (first.exchange(false)) began_();
                if (to_) to_->offer(seen);
                std::lock_guard mirror_lock(mirror_m_);
                if (mirror_) mirror_->offer(seen, 0);
            }
            av_frame_free(&seen);
            source.reset();
            source = std::move(next_source);
            plan = target;
            step = 1000000 / plan.fps;
            still = 0;
            last_key = 0;
            next = now_us();
            key_ = true;
            tell_renewed = true;
            lock.lock();
            continue;
        }
        // New pictures are sent as they come; one that stays is repeated 3 times to make it sharp,
        // then once a second, so that nobody takes the silence for a broken line.
        bool have = newest_->width > 0 && quality_ > 0;
        bool due = have && (fresh_ || key_ || still < 3 || now_us() - last_sent > 1000000);
        int64_t now = now_us();
        if (!due) {
            if (have) wake_.wait_for(lock, std::chrono::milliseconds(1000));
            else wake_.wait(lock);
            continue;
        }
        if (now < next) {
            wake_.wait_for(lock, std::chrono::microseconds(next - now),
                           [&] { return stop_ || over || mirror_poked_ || change_pending_; });
            continue;
        }
        next = std::max(next + step, now - step);
        bool was_fresh = fresh_;
        still = was_fresh ? 0 : still + 1;
        fresh_ = false;
        av_frame_unref(src);
        if (av_frame_ref(src, newest_) < 0) break;
        lock.unlock();

        double shrink = 1;
        int box_w = plan.w > 0 ? plan.w : std::min(src->width, 3840);
        int box_h = plan.h > 0 ? plan.h : std::min(src->height, 2160);
        if (double p = pixels_; p > 0) {
            double k = std::sqrt(p / (double(box_w) * box_h));
            shrink = k > 0.75 ? 1 : k > 0.5 ? 0.75 : k > 0.3 ? 0.5 : 0.3;
        }
        if (quality_ <= 50) shrink = std::min(shrink, 0.5);
        int nw, nh;
        fit(src->width, src->height, int(box_w * shrink), int(box_h * shrink), nw, nh);
        if (nw != w || nh != h || (!enc_ && !openh264_)) {
            allowed_ = plan.most;
            w = nw;
            h = nh;
            av_frame_unref(yuv);
            yuv->format = AV_PIX_FMT_YUV420P;
            yuv->width = w;
            yuv->height = h;
            yuv->colorspace = AVCOL_SPC_BT709;
            yuv->color_range = AVCOL_RANGE_MPEG;
            if (av_frame_get_buffer(yuv, 0) < 0 || !open_encoder(w, h, plan.fps)) {
                lock.lock();
                over = true;
                over_why = "There is no H.264 encoder on this computer.";
                break;
            }
            key_ = true;
        }
        if (int r = rate_; r > 0 && std::abs(r - enc_rate_) > std::max(enc_rate_ / 20, 40000)) {
            update_encoder_rate(r);
        }
        sws_ = sws_getCachedContext(sws_, src->width, src->height, AVPixelFormat(src->format), w, h, AV_PIX_FMT_YUV420P,
                                    SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (sws_ && av_frame_make_writable(yuv) == 0) {
            sws_setColorspaceDetails(sws_, sws_getCoefficients(src->colorspace == AVCOL_SPC_BT709 ? SWS_CS_ITU709 : SWS_CS_ITU601),
                                     src->color_range == AVCOL_RANGE_JPEG, sws_getCoefficients(SWS_CS_ITU709), 0, 0, 1 << 16, 1 << 16);
            sws_scale(sws_, src->data, src->linesize, 0, src->height, yuv->data, yuv->linesize);
            int64_t at = now_us();
            if (was_fresh) {
                if (last_fresh_at > 0) {
                    int64_t dt = at - last_fresh_at;
                    if (dt > 5000 && dt < 500000) ema_step_us = ema_step_us * 0.85 + double(dt) * 0.15;
                }
                last_fresh_at = at;
#if HAVE_OPENH264_DIRECT
                if (openh264_ && at - fps_set_at > 500000) {
                    // Tell OpenH264 the actual encode cadence so its bits/frame budget matches target bitrate.
                    float real_fps = float(std::clamp(1000000.0 / std::max(ema_step_us, 1000.0), 5.0, double(plan.fps)));
                    if (std::abs(real_fps - enc_real_fps_) > std::max(enc_real_fps_ * 0.12f, 2.0f)) {
                        static_cast<ISVCEncoder*>(openh264_)->SetOption(ENCODER_OPTION_FRAME_RATE, &real_fps);
                        enc_real_fps_ = real_fps;
                        fps_set_at = at;
                    }
                }
#endif
            }
            yuv->pts = (at - began) / 1000;
            bool key = key_ && at - last_key > 300000;
            yuv->pict_type = key ? AV_PICTURE_TYPE_I : AV_PICTURE_TYPE_NONE;
            if (key) {
                key_ = false;
                last_key = at;
            }
            last_sent = at;
#if HAVE_OPENH264_DIRECT
            if (openh264_) {
                auto* svc = static_cast<ISVCEncoder*>(openh264_);
                SSourcePicture sp{};
                sp.iColorFormat = videoFormatI420;
                sp.iPicWidth = w;
                sp.iPicHeight = h;
                sp.uiTimeStamp = (at - began) / 1000;
                for (int i = 0; i < 3; ++i) {
                    sp.iStride[i] = yuv->linesize[i];
                    sp.pData[i] = yuv->data[i];
                }
                if (key) svc->ForceIntraFrame(true);
                SFrameBSInfo fbi{};
                if (svc->EncodeFrame(&sp, &fbi) == cmResultSuccess && fbi.eFrameType != videoFrameTypeSkip) {
                    size_t total = 0;
                    for (int li = 0; li < fbi.iLayerNum; ++li)
                        for (int ni = 0; ni < fbi.sLayerInfo[li].iNalCount; ++ni)
                            total += size_t(fbi.sLayerInfo[li].pNalLengthInByte[ni]);
                    if (total > 0) {
                        Bytes out_buf;
                        out_buf.reserve(total);
                        for (int li = 0; li < fbi.iLayerNum; ++li) {
                            size_t lbytes = 0;
                            for (int ni = 0; ni < fbi.sLayerInfo[li].iNalCount; ++ni)
                                lbytes += size_t(fbi.sLayerInfo[li].pNalLengthInByte[ni]);
                            out_buf.insert(out_buf.end(), fbi.sLayerInfo[li].pBsBuf, fbi.sLayerInfo[li].pBsBuf + lbytes);
                        }
                        send_(out_buf.data(), out_buf.size(), fbi.eFrameType == videoFrameTypeIDR, at);
                        if (std::exchange(tell_renewed, false) && renewed_) renewed_(std::string());
                    }
                }
            }
            else
#endif
            if (enc_ && avcodec_send_frame(enc_, yuv) == 0)
                while (avcodec_receive_packet(enc_, pkt) == 0) {
                    send_(pkt->data, size_t(pkt->size), pkt->flags & AV_PKT_FLAG_KEY, at);
                    av_packet_unref(pkt);
                    if (std::exchange(tell_renewed, false) && renewed_) renewed_(std::string());
                }
        }
        lock.lock();
    }
    bool told = over && !stop_;
    lock.unlock();
    source.reset();
    close_encoder();
    av_packet_free(&pkt);
    av_frame_free(&yuv);
    av_frame_free(&src);
    av_frame_free(&early);
    if (told) ended_(over_why);
}
