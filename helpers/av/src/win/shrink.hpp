// The graphics card's side of card.hpp, and the pictures a capture leaves on it.
#pragma once
#include "win.hpp"

#include <d3d11.h>

struct AVFrame;
struct AVBufferRef;

// Copies captured pictures into textures of our own that can be handed on. One for each device.
class CardPool {
  public:
    ~CardPool() { close(); }
    CardPool() = default;
    CardPool(const CardPool&) = delete;
    // False: this card cannot, and pictures go through memory.
    bool open(ID3D11Device* device, ID3D11DeviceContext* context);
    void close();
    // The upper left `w` x `h` of a texture, as AV_PIX_FMT_D3D11 with BGRA in it. The caller frees it; null when it failed.
    AVFrame* take(ID3D11Texture2D* texture, int w, int h);

  private:
    Com<ID3D11DeviceContext> context_;
    AVBufferRef* card_ = nullptr;
    AVBufferRef* frames_ = nullptr;
    int w_ = 0, h_ = 0;
};
