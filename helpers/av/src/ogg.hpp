// Writes Opus packets into an Ogg file, as Discord's voice messages want them.
#pragma once
#include <cstdio>
#include <string>

#include "util.hpp"

class OggOpus {
  public:
    ~OggOpus();
    bool open(const std::string& path, int skip);
    void packet(const uint8_t* data, size_t size, int samples);
    // `total` samples were really recorded; the rest of the last packet is padding.
    bool finish(int64_t total);

  private:
    void page(int flags, int64_t position);
    void put(const uint8_t* data, size_t size);
    FILE* f_ = nullptr;
    Bytes body_, sizes_;
    uint32_t number_ = 0, serial_ = 0;
    int64_t position_ = 0;
    int skip_ = 0;
    int packets_ = 0;
    bool ok_ = true;
};
