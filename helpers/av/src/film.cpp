#include "film.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
#include <set>
#include <vector>

extern "C" {
#include <libavutil/pixdesc.h>
}
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "json.hpp"
#include "util.hpp"
#include "util.hpp"

namespace {
std::mutex all_m;    // taken before a Film's own
std::mutex files_m;  // taken after
std::map<std::string, Film*> all;
std::set<std::string> files;

std::string new_path()
{
    static std::atomic<int> count{0};
    const char* dir = getenv("XDG_RUNTIME_DIR");
    return std::string(dir && *dir ? dir : "/tmp") + "/bludcord-av-" + std::to_string(getpid()) + "-" + std::to_string(++count) + ".film";
}

void forget(const std::string& path)
{
    if (path.empty()) return;
    unlink(path.c_str());
    std::lock_guard lock(files_m);
    files.erase(path);
}
} // namespace

void fit(int w, int h, int box_w, int box_h, int& out_w, int& out_h)
{
    double k = 1;
    if (box_w > 0) k = std::min(k, double(box_w) / w);
    if (box_h > 0) k = std::min(k, double(box_h) / h);
    out_w = std::max(2, int(w * k + 0.5) / 2 * 2);
    out_h = std::max(2, int(h * k + 0.5) / 2 * 2);
}

Film::Film(std::string key, int w, int h, std::function<void()> poke)
  : key_(std::move(key)), poke_(std::move(poke)), want_w_(w), want_h_(h), last_(av_frame_alloc())
{
    std::lock_guard lock(all_m);
    all[key_] = this;
}

Film::~Film()
{
    {
        std::lock_guard lock(all_m);
        auto it = all.find(key_);
        if (it != all.end() && it->second == this) all.erase(it);
    }
    if (told_) emit(Obj().s("on", "dark").s("key", key_).done());
    if (map_) munmap(map_, map_size_);
    forget(path_);
    forget(old_path_);
    av_frame_free(&last_);
    sws_freeContext(sws_);
}

void Film::sweep()
{
    std::lock_guard lock(files_m);
    for (auto& f : files) unlink(f.c_str());
}

void Film::seen(const std::string& key)
{
    std::lock_guard lock(all_m);
    auto it = all.find(key);
    if (it != all.end()) it->second->seen();
}

void Film::seen()
{
    bool more;
    {
        std::lock_guard lock(m_);
        ready_ = true;
        more = waiting_ || !old_path_.empty();
    }
    if (more && poke_) poke_();
}

void Film::size(int w, int h)
{
    {
        std::lock_guard lock(m_);
        if (w == want_w_ && h == want_h_) return;
        want_w_ = w;
        want_h_ = h;
        waiting_ = last_->width > 0;
    }
    if (poke_) poke_();
}

void Film::offer(const AVFrame* f, int turned)
{
    std::lock_guard lock(m_);
    av_frame_unref(last_);
    if (av_frame_ref(last_, f) < 0) return;
    turned_ = turned;
    waiting_ = true;
    if (ready_) show();
}

void Film::flush()
{
    std::string old;
    {
        std::lock_guard lock(m_);
        if (ready_) old = std::exchange(old_path_, {});
        if (ready_ && waiting_) show();
    }
    forget(old);
}

bool Film::grow(size_t bytes)
{
    if (map_ && bytes <= room_) return true;
    size_t room = (bytes + 4095) / 4096 * 4096, size = 4096 + 2 * room;
    std::string path = new_path();
    int fd = open(path.c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return false;
    // Reserved now, for a full disk would otherwise end us on the first write.
    void* p = posix_fallocate(fd, 0, off_t(size)) == 0 ? mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    ::close(fd);
    if (p == MAP_FAILED) {
        unlink(path.c_str());
        return false;
    }
    if (map_) munmap(map_, map_size_);
    std::string stale = std::exchange(old_path_, std::exchange(path_, path));
    {
        std::lock_guard lock(files_m);
        files.insert(path);
        files.erase(stale);
    }
    if (!stale.empty()) unlink(stale.c_str());
    map_ = static_cast<uint8_t*>(p);
    map_size_ = size;
    room_ = room;
    auto word = reinterpret_cast<uint32_t*>(map_);
    word[0] = 0x46434256;
    word[1] = 1;  // so that picture 0 is written first
    uint64_t at[2] = {4096, 4096 + room};
    memcpy(map_ + 24, at, sizeof at);
    emit(Obj().s("on", "film").s("key", key_).s("path", path_).i("size", int64_t(size)).done());
    told_ = true;
    return true;
}

void Film::show()
{
    waiting_ = false;
    int sw = last_->width, sh = last_->height;
    if (sw < 1 || sh < 1 || sw > 16384 || sh > 16384) return;
    int shown_w = sw;  // pixels that are not square are made so
    if (auto a = last_->sample_aspect_ratio; a.num > 0 && a.den > 0 && a.num != a.den) {
        double k = av_q2d(a);
        if (k > 0.1 && k < 10) shown_w = std::max(1, int(sw * k + 0.5));
    }
    bool side = turned_ % 180 != 0;
    int w, h;
    fit(side ? sh : shown_w, side ? shown_w : sh, want_w_, want_h_, w, h);
    size_t bytes = size_t(w) * size_t(h) * 4;
    if (!grow(bytes)) return;
    auto word = reinterpret_cast<uint32_t*>(map_);
    uint32_t to = word[1] ^ 1;
    uint8_t* pixels = map_ + 4096 + (to ? room_ : 0);

    int tw = side ? h : w, th = side ? w : h;
    auto format = AVPixelFormat(last_->format);
    auto desc = av_pix_fmt_desc_get(format);
    if (!desc) return;
    sws_ = sws_getCachedContext(sws_, sw, sh, format, tw, th, AV_PIX_FMT_RGBA, SWS_BILINEAR | SWS_ACCURATE_RND, nullptr, nullptr, nullptr);
    if (!sws_) return;
    if (!(desc->flags & AV_PIX_FMT_FLAG_RGB)) {
        int space = last_->colorspace == AVCOL_SPC_UNSPECIFIED ? (sh >= 720 ? SWS_CS_ITU709 : SWS_CS_ITU601) : int(last_->colorspace);
        bool full = last_->color_range == AVCOL_RANGE_JPEG;
        sws_setColorspaceDetails(sws_, sws_getCoefficients(space), full, sws_getCoefficients(SWS_CS_DEFAULT), 1, 0, 1 << 16, 1 << 16);
    }
    std::vector<uint8_t> flat;
    if (turned_) flat.resize(bytes);
    uint8_t* out[4] = {turned_ ? flat.data() : pixels};
    int stride[4] = {tw * 4};
    if (sws_scale(sws_, last_->data, last_->linesize, 0, sh, out, stride) <= 0) return;
    if (turned_) {
        auto from = reinterpret_cast<const uint32_t*>(flat.data());
        auto dst = reinterpret_cast<uint32_t*>(pixels);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                dst[y * w + x] = turned_ == 90 ? from[(th - 1 - x) * tw + y]
                    : turned_ == 180 ? from[(th - 1 - y) * tw + (tw - 1 - x)] : from[x * tw + (tw - 1 - y)];
    }
    if (desc->flags & (AV_PIX_FMT_FLAG_ALPHA | AV_PIX_FMT_FLAG_PAL))
        for (size_t i = 3; i < bytes; i += 4) pixels[i] = 255;
    word[2 + 2 * to] = uint32_t(w);
    word[3 + 2 * to] = uint32_t(h);
    __atomic_store_n(&word[1], to, __ATOMIC_RELEASE);
    ready_ = false;
    emit(Obj().s("on", "frame").s("key", key_).i("w", w).i("h", h).done());
}
