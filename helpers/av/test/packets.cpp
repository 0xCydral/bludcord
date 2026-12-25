// Packs whole pictures of a real stream as they go over the line, takes them apart again and compares: packets FILE...
// ffmpeg makes them: AV1 as x.ivf; H264 and H265 as x.264 and x.265 with a delimiter before each picture (-bsf:v h264_metadata=aud=insert)
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

#include "../src/rtp.hpp"

// Without start codes and AV1's delimiters and sizes, which do not travel.
static Bytes plain(Codec c, const uint8_t* d, size_t n)
{
    Bytes out;
    if (c != Codec::AV1) {
        for (size_t i = 0; i < n; ++i) {
            if (i + 3 < n && !d[i] && !d[i + 1] && !d[i + 2] && d[i + 3] == 1) continue;
            out.push_back(d[i]);
        }
        return out;
    }
    for (size_t i = 0; i < n;) {
        size_t head = d[i] & 4 ? 2 : 1, len = 0, at = i + head;
        for (int k = 0; d[i] & 2; ++k) {
            len |= size_t(d[at] & 127) << 7 * k;
            if (!(d[at++] & 128)) break;
        }
        if (!(d[i] & 2)) len = n - at;
        if ((d[i] >> 3 & 15) != 2) {
            out.push_back(d[i] & ~2);
            out.insert(out.end(), d + at, d + at + len);
        }
        i = at + len;
    }
    return out;
}

int main(int argc, char** argv)
{
    int bad = 0;
    for (int a = 1; a < argc; ++a) {
        std::ifstream in(argv[a], std::ios::binary);
        Bytes b((std::istreambuf_iterator<char>(in)), {});
        std::string name = argv[a];
        Codec c = name.ends_with(".ivf") ? Codec::AV1 : name.ends_with(".264") ? Codec::H264 : Codec::H265;
        std::vector<std::pair<size_t, size_t>> all;  // where each picture is
        if (c == Codec::AV1)
            for (size_t at = 32; at + 12 <= b.size();) {
                uint32_t n;
                memcpy(&n, &b[at], 4);
                all.push_back({at + 12, n});
                at += 12 + size_t(n);
            }
        else
            for (size_t i = 0; i + 5 < b.size(); ++i)
                if (!b[i] && !b[i + 1] && !b[i + 2] && b[i + 3] == 1 && (c == Codec::H264 ? (b[i + 4] & 31) == 9 : (b[i + 4] >> 1 & 63) == 35)) {
                    if (!all.empty()) all.back().second = i - all.back().first;
                    all.push_back({i, b.size() - i});
                }
        int pictures = 0, wrong = 0, large = 0;
        size_t most = 0;
        for (auto [at, n] : all) {
            const uint8_t* p = &b[at];
            bool first = pictures == 0;
            for (size_t limit : {size_t(1100), size_t(300), size_t(1200)}) {
                auto pieces = c == Codec::AV1 ? packetize_av1(p, n, limit, first) : c == Codec::H265 ? packetize_h265(p, n, limit) : packetize_h264(p, n, limit);
                std::vector<Packet> packets;
                for (auto& x : pieces) {
                    large += x.data.size() > limit;
                    most = std::max(most, x.data.size());
                    packets.push_back({0, x.last, x.data});
                }
                std::vector<const Packet*> parts;
                for (auto& x : packets) parts.push_back(&x);
                Frame got;
                bool good = depacketize(c, parts, got) && plain(c, got.data.data(), got.data.size()) == plain(c, p, n);
                // The first picture has to be known for one that stands by itself.
                if (!good || (first && !got.key)) ++wrong;
            }
            ++pictures;
        }
        printf("%s %s: %d pictures, %d wrong, %d packets too large, largest %zu\n", wrong || large || !pictures ? "FAIL" : "ok  ", argv[a], pictures, wrong, large, most);
        bad |= wrong || large || !pictures;
    }
    return bad;
}
