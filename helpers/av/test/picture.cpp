// Judges encoders and scalers with the made-up scenes; test/quality.py runs it.
//   picture ref SCENE W H FPS N                          the scene itself, as y4m on stdout
//   picture sent SCENE W H OUT_W OUT_H FPS KBIT N [clear] [card] [h265|av1]
//       what someone who watches gets, as y4m; times on stderr. card: scaled and encoded by the graphics card, on Windows
//   scene `still`: the game for half a second, then text that does not move; stderr has how sharp (PSNR) each picture of it was
#include <cstdlib>

#include "../src/card.hpp"
#include "../src/encoder.hpp"
#include "../src/scale.hpp"
#include "../src/util.hpp"
#include "../src/video.hpp"
#include "scenes.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
}
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>

#include "../src/win/shrink.hpp"

// The scene as a texture, as a captured screen comes.
struct Screen {
    Com<ID3D11Device> device;
    Com<ID3D11DeviceContext> context;
    Com<ID3D11Texture2D> texture;
    CardPool pool;
    std::unique_ptr<CardScaler> scaler;
    AVFrame* make(int w, int h, int to_w, int to_h)
    {
        AVFrame *f = pool.take(texture.get(), w, h), *out = nullptr;
        if (f && !scaler) scaler = open_card_scaler(f);
        if (scaler) out = scaler->make(f, to_w, to_h);
        av_frame_free(&f);
        return out;
    }
    bool open(int w, int h)
    {
        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.out(), nullptr, context.out()))) return false;
        D3D11_TEXTURE2D_DESC d{};
        d.Width = UINT(w);
        d.Height = UINT(h);
        d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
        d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        return SUCCEEDED(device->CreateTexture2D(&d, nullptr, texture.out())) && pool.open(device.get(), context.get());
    }
};
#endif

static AVFrame* make(int format, int w, int h)
{
    auto f = av_frame_alloc();
    f->format = format;
    f->width = w;
    f->height = h;
    if (format != AV_PIX_FMT_BGR0) {
        f->colorspace = AVCOL_SPC_BT709;
        f->color_range = AVCOL_RANGE_MPEG;
    }
    if (av_frame_get_buffer(f, 0) < 0) exit(1);
    return f;
}

static void write(const AVFrame* f)
{
    fputs("FRAME\n", stdout);
    for (int p = 0; p < 3; ++p)
        for (int y = 0; y < (p ? f->height / 2 : f->height); ++y)
            fwrite(f->data[p] + y * f->linesize[p], 1, size_t(p ? f->width / 2 : f->width), stdout);
}

int main(int argc, char** argv)
{
    if (argc < 7) return 2;
#ifdef _WIN32
    _setmode(1, _O_BINARY);
#endif
    std::string what = argv[1], scene = argv[2];
    int w = atoi(argv[3]), h = atoi(argv[4]);
    auto full = make(AV_PIX_FMT_BGR0, w, h);
    bool still = scene == "still";
    auto draw = [&](double t) { scenes::draw(still ? t < 0.5 ? "game" : "text" : scene, {full->data[0], full->linesize[0], w, h}, still && t >= 0.5 ? 0 : t); };
    auto head = [](int a, int b, int fps) { printf("YUV4MPEG2 W%d H%d F%d:1 Ip A1:1 C420mpeg2\n", a, b, fps); };
    Scaler scaler;
    if (what == "ref") {
        int fps = atoi(argv[5]), n = atoi(argv[6]);
        auto yuv = make(AV_PIX_FMT_YUV420P, w, h);
        head(w, h, fps);
        for (int i = 0; i < n; ++i) {
            draw(double(i) / fps);
            scaler.scale(full, yuv);
            write(yuv);
        }
        return 0;
    }
    if (argc < 10) return 2;
    int ow = atoi(argv[5]), oh = atoi(argv[6]), fps = atoi(argv[7]), kbit = atoi(argv[8]), n = atoi(argv[9]);
    EncoderPlan plan;
    plan.w = ow;
    plan.h = oh;
    plan.fps = fps;
    plan.rate = kbit * 1000;
    bool card = false;
    for (int i = 10; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "clear") plan.clear = true;
        if (a == "card") card = true;
        if (a == "h265") plan.codec = Codec::H265;
        if (a == "av1") plan.codec = Codec::AV1;
    }
#ifdef _WIN32
    Screen screen;
    if (card && !screen.open(w, h)) return 5;
#endif
    auto enc = kbit && !card ? open_soft_encoder(plan) : nullptr;
    if (kbit && !card && !enc) return 3;
    auto dec = open_decoder(plan.codec == Codec::H264 ? AV_CODEC_ID_H264 : plan.codec == Codec::H265 ? AV_CODEC_ID_HEVC : AV_CODEC_ID_AV1, nullptr, true);
    auto pkt = av_packet_alloc();
    auto yuv = make(AV_PIX_FMT_YUV420P, ow, oh);
    auto got = av_frame_alloc(), next = av_frame_alloc();
    head(ow, oh, fps);
    AVFrame *give = yuv, *made = nullptr;
    double scaling = 0, encoding = 0, bytes = 0, largest = 0, coarse = 0;
    int left_out = 0;
    for (int i = 0; i < n; ++i) {
        draw(double(i) / fps);
        int64_t a = now_us();
#ifdef _WIN32
        if (card) {
            screen.context->UpdateSubresource(screen.texture.get(), 0, nullptr, full->data[0], UINT(full->linesize[0]), 0);
            a = now_us();
            av_frame_free(&made);
            give = made = screen.make(w, h, ow, oh);
            if (!made) return 6;
            if (!kbit) {
                auto here = av_frame_alloc();
                if (av_hwframe_transfer_data(here, made, 0) < 0) return 6;
                here->colorspace = AVCOL_SPC_BT709;
                here->color_range = AVCOL_RANGE_MPEG;
                scaler.scale(here, yuv);
                av_frame_free(&here);
            }
            else if (!enc) {
                plan.card = made->hw_frames_ctx;
                enc = open_card_encoder(plan);
                if (!enc) return 3;
            }
        }
        else
#endif
        scaler.scale(full, yuv);
        int64_t b = now_us();
        scaling += double(b - a);
        if (!kbit) {
            write(yuv);
            continue;
        }
        bool any = false;
        std::vector<uint8_t> data;
        if (!enc->encode(give, i == 0, int64_t(i) * 1000 / fps, [&](const uint8_t* p, size_t size, bool) { any = true; data.insert(data.end(), p, p + size); })) return 4;
        encoding += double(now_us() - b);
        bytes += double(data.size());
        coarse += enc->coarse();
        if (i) largest = std::max(largest, double(data.size()));
        if (any) {
            av_new_packet(pkt, int(data.size()));
            memcpy(pkt->data, data.data(), data.size());
            if (avcodec_send_packet(dec, pkt) == 0 && avcodec_receive_frame(dec, next) == 0) {
                av_frame_unref(got);
                av_frame_move_ref(got, next);
            }
            av_packet_unref(pkt);
        }
        else ++left_out;
        if (still && got->width) {
            // Against what was given to the encoder, brightness alone.
            auto truth = av_frame_alloc();
            if (give->hw_frames_ctx) av_hwframe_transfer_data(truth, give, 0);
            else av_frame_ref(truth, give);
            double sum = 0;
            for (int y = 0; y < oh; ++y)
                for (int x = 0; x < ow; ++x) {
                    double d = double(truth->data[0][y * truth->linesize[0] + x]) - got->data[0][y * got->linesize[0] + x];
                    sum += d * d;
                }
            fprintf(stderr, "%.0f ms: %.1f dB %zu bytes\n", (double(i) / fps - 0.5) * 1000, 10 * std::log10(65025.0 * ow * oh / std::max(sum, 1.0)), data.size());
            av_frame_free(&truth);
        }
        if (got->width) write(got);
    }
    if (kbit) fprintf(stderr, "%s scale %.2f ms encode %.2f ms sent %.0f kbit/s left out %d largest %.0f KB coarse %.0f\n", enc->name(), scaling / n / 1000, encoding / n / 1000, bytes * 8 * fps / n / 1000, left_out, largest / 1024, coarse / n);
    else fprintf(stderr, "scale %.2f ms\n", scaling / n / 1000);
    return 0;
}
