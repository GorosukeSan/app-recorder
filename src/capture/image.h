// CPU pixel work. Images are tightly packed, top-down BGRA unless a stride is given.
#pragma once
#include "core/win.h"

#include <cstdint>
#include <string>
#include <vector>

struct Image {
    int width = 0, height = 0;
    std::vector<uint8_t> pixels;

    bool Empty() const { return pixels.empty(); }
    void Reset(int w, int h) { width = w; height = h; pixels.resize((size_t)w * h * 4); }
    void Fill(uint32_t rgb);
    uint8_t* At(int x, int y) { return pixels.data() + ((size_t)y * width + x) * 4; }
    const uint8_t* At(int x, int y) const { return pixels.data() + ((size_t)y * width + x) * 4; }
};

// Area-average resize of an 8-bit plane with 1, 2 or 4 interleaved channels (NV12 luma, NV12 chroma, BGRA).
void ResizePlane(const uint8_t* src, int srcWidth, int srcHeight, int srcStride, int channels, uint8_t* dst, int dstWidth, int dstHeight, int dstStride);
void ResizeImage(const Image& src, Image& dst, int width, int height);  // the result is opaque
Image FitInside(const Image& src, int maxWidth, int maxHeight);         // keeps the aspect, never enlarges

struct Placement {
    double x = 0, y = 0, scale = 1;
    RECT clip{};
    bool blend = false;  // premultiplied alpha; otherwise the source is drawn opaque
};
void DrawImage(Image& canvas, const Image& src, const Placement& at);

bool SavePng(const std::wstring& path, const Image& image);  // replaces an older file
bool SaveNewPng(std::wstring& path, const Image& image);     // keeps it: path becomes a free name such as a\b-2.png
