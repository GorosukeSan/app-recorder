#include "capture/image.h"

#include "core/files.h"

#include <emmintrin.h>
#include <wincodec.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <execution>
#include <numeric>
#include <thread>

using winrt::check_hresult;
using winrt::com_ptr;

void Image::Fill(uint32_t rgb) {
    std::fill_n((uint32_t*)pixels.data(), pixels.size() / 4, rgb | 0xFF000000);
}

namespace {
struct Span { int from, to; };

// The source range that each destination position covers (at least one source position).
std::vector<Span> Coverage(int src, int dst) {
    std::vector<Span> spans(dst);
    for (int i = 0; i < dst; ++i) {
        int from = (int)((int64_t)i * src / dst);
        spans[i] = {from, std::max(from + 1, (int)((int64_t)(i + 1) * src / dst))};
    }
    return spans;
}

template <int Channels>
void ResizeChannels(const uint8_t* src, int srcWidth, int srcHeight, int srcStride, uint8_t* dst, int dstWidth, int dstHeight, int dstStride) {
    const auto columns = Coverage(srcWidth, dstWidth), rows = Coverage(srcHeight, dstHeight);
    std::vector<uint32_t> sums((size_t)dstWidth * Channels);
    for (int y = 0; y < dstHeight; ++y) {
        std::fill(sums.begin(), sums.end(), 0u);
        for (int sy = rows[y].from; sy < rows[y].to; ++sy) {
            const uint8_t* line = src + (ptrdiff_t)sy * srcStride;
            uint32_t* sum = sums.data();
            for (int x = 0; x < dstWidth; ++x, sum += Channels)
                for (int sx = columns[x].from; sx < columns[x].to; ++sx)
                    for (int c = 0; c < Channels; ++c) sum[c] += line[sx * Channels + c];
        }
        uint8_t* out = dst + (ptrdiff_t)y * dstStride;
        for (int x = 0; x < dstWidth; ++x) {
            uint32_t area = (uint32_t)((rows[y].to - rows[y].from) * (columns[x].to - columns[x].from));
            for (int c = 0; c < Channels; ++c) out[x * Channels + c] = (uint8_t)((sums[(size_t)x * Channels + c] + area / 2) / area);
        }
    }
}

void MakeOpaque(Image& image) {
    for (size_t i = 3; i < image.pixels.size(); i += 4) image.pixels[i] = 255;
}

void PutPixel(uint8_t* dst, const uint8_t* src, bool blend) {
    if (!blend || src[3] == 255) {
        dst[0] = src[0]; dst[1] = src[1]; dst[2] = src[2];
        return;
    }
    if (src[3] == 0) return;
    int rest = 255 - src[3];
    for (int c = 0; c < 3; ++c) dst[c] = (uint8_t)std::min(255, src[c] + (dst[c] * rest + 127) / 255);
}

// Source positions that make up one destination position, with weights that add up to kOne. Bilinear; two samples per
// direction when shrinking a lot, so that text stays readable.
constexpr int kWeightBits = 14, kOne = 1 << kWeightBits, kRowBits = 7, kMaxTaps = 4;
struct Taps { int at[kMaxTaps]; int16_t weight[kMaxTaps]; };

std::vector<Taps> FindTaps(int from, int to, double offset, double scale, int size, int samples) {
    std::vector<Taps> taps(to - from);
    for (int i = from; i < to; ++i) {
        Taps& tap = taps[i - from];
        for (int s = 0; s < samples; ++s) {
            double place = std::clamp((i + (s + 0.5) / samples - offset) / scale - 0.5, 0.0, size - 1.0);
            int first = (int)place, second = (int)std::lround((place - first) * kOne / samples);
            tap.at[2 * s] = first;
            tap.at[2 * s + 1] = std::min(first + 1, size - 1);
            tap.weight[2 * s] = (int16_t)(kOne / samples - second);
            tap.weight[2 * s + 1] = (int16_t)second;
        }
    }
    return taps;
}

// Scales in fixed point, first along the rows and then across them. A source row is needed by several destination rows,
// so the newest scaled ones are kept.
class Scaler {
public:
    Scaler(const Image& src, const Placement& at, int left, int right)
        : src_(src), blend_(at.blend), left_(left), width_(right - left), taps_(at.scale < 0.6 ? 4 : 2), columns_(FindTaps(left, right, at.x, at.scale, src.width, taps_ / 2)),
          y_(at.y), scale_(at.scale) {}

    void Draw(Image& canvas, int top, int bottom) const {
        const auto rows = FindTaps(top, bottom, y_, scale_, src_.height, taps_ / 2);
        std::array<Row, kMaxTaps> kept;
        std::vector<uint32_t> line(width_);
        for (int y = top; y < bottom; ++y) {
            const Taps& tap = rows[y - top];
            const int16_t* scaled[kMaxTaps];
            for (int t = 0; t < taps_; ++t) scaled[t] = Find(kept, tap, t);
            Combine(scaled, tap, line.data());
            uint8_t* to = canvas.At(left_, y);
            if (!blend_) std::memcpy(to, line.data(), line.size() * 4);
            else for (int x = 0; x < width_; ++x) PutPixel(to + 4 * x, (const uint8_t*)&line[x], true);
        }
    }

private:
    struct Row { int y = -1; std::vector<int16_t> values; };

    const int16_t* Find(std::array<Row, kMaxTaps>& kept, const Taps& tap, int index) const {
        const int y = tap.at[index];
        for (auto& row : kept)
            if (row.y == y) return row.values.data();
        for (auto& row : kept) {
            if (std::find(tap.at, tap.at + taps_, row.y) != tap.at + taps_) continue;  // still needed for this destination row
            row.y = y;
            row.values.resize((size_t)width_ * 4);
            ScaleRow(src_.At(0, y), row.values.data());
            return row.values.data();
        }
        return nullptr;  // not reached: there are as many places as taps
    }

    void ScaleRow(const uint8_t* from, int16_t* to) const {
        const __m128i zero = _mm_setzero_si128(), half = _mm_set1_epi32(1 << (kWeightBits - kRowBits - 1));
        auto pixel = [&](int x) {
            int value;
            std::memcpy(&value, from + 4 * (size_t)x, 4);
            return _mm_cvtsi32_si128(value);
        };
        for (int x = 0; x < width_; ++x, to += 4) {
            const Taps& tap = columns_[x];
            __m128i sum = half;
            for (int t = 0; t < taps_; t += 2) {
                __m128i pair = _mm_unpacklo_epi8(_mm_unpacklo_epi8(pixel(tap.at[t]), pixel(tap.at[t + 1])), zero);
                sum = _mm_add_epi32(sum, _mm_madd_epi16(pair, Weights(tap, t)));
            }
            _mm_storel_epi64((__m128i*)to, _mm_packs_epi32(_mm_srai_epi32(sum, kWeightBits - kRowBits), zero));
        }
    }

    void Combine(const int16_t* const* rows, const Taps& tap, uint32_t* out) const {
        const __m128i zero = _mm_setzero_si128(), half = _mm_set1_epi32(1 << (kWeightBits + kRowBits - 1));
        for (int x = 0; x < width_; ++x) {
            __m128i sum = half;
            for (int t = 0; t < taps_; t += 2) {
                auto load = [&](int row) { return _mm_loadl_epi64((const __m128i*)(rows[row] + 4 * (size_t)x)); };
                sum = _mm_add_epi32(sum, _mm_madd_epi16(_mm_unpacklo_epi16(load(t), load(t + 1)), Weights(tap, t)));
            }
            sum = _mm_packs_epi32(_mm_srai_epi32(sum, kWeightBits + kRowBits), zero);
            out[x] = (uint32_t)_mm_cvtsi128_si32(_mm_packus_epi16(sum, zero)) | (blend_ ? 0 : 0xFF000000);
        }
    }

    static __m128i Weights(const Taps& tap, int t) { return _mm_set1_epi32((uint16_t)tap.weight[t] | tap.weight[t + 1] << 16); }

    const Image& src_;
    const bool blend_;
    const int left_, width_, taps_;
    const std::vector<Taps> columns_;
    const double y_, scale_;
};
}  // namespace

void ResizePlane(const uint8_t* src, int srcWidth, int srcHeight, int srcStride, int channels, uint8_t* dst, int dstWidth, int dstHeight, int dstStride) {
    auto resize = channels == 1 ? ResizeChannels<1> : channels == 2 ? ResizeChannels<2> : ResizeChannels<4>;
    resize(src, srcWidth, srcHeight, srcStride, dst, dstWidth, dstHeight, dstStride);
}

void ResizeImage(const Image& src, Image& dst, int width, int height) {
    dst.Reset(width, height);
    ResizePlane(src.pixels.data(), src.width, src.height, src.width * 4, 4, dst.pixels.data(), width, height, width * 4);
    MakeOpaque(dst);
}

Image FitInside(const Image& src, int maxWidth, int maxHeight) {
    double scale = std::min({1.0, (double)maxWidth / src.width, (double)maxHeight / src.height});
    if (scale >= 1.0) return src;
    Image out;
    ResizeImage(src, out, std::max(1, (int)(src.width * scale)), std::max(1, (int)(src.height * scale)));
    return out;
}

void DrawImage(Image& canvas, const Image& src, const Placement& at) {
    const double x = at.x, y = at.y, scale = at.scale;
    int left = std::max({0, (int)at.clip.left, (int)std::floor(x)}), top = std::max({0, (int)at.clip.top, (int)std::floor(y)});
    int right = std::min({canvas.width, (int)at.clip.right, (int)std::ceil(x + src.width * scale)});
    int bottom = std::min({canvas.height, (int)at.clip.bottom, (int)std::ceil(y + src.height * scale)});
    if (left >= right || top >= bottom) return;

    if (scale == 1.0 && x == std::floor(x) && y == std::floor(y)) {  // the usual case: copy rows without resampling
        for (int cy = top; cy < bottom; ++cy) {
            const uint8_t* from = src.At(left - (int)x, cy - (int)y);
            uint8_t* to = canvas.At(left, cy);
            if (!at.blend) std::memcpy(to, from, (size_t)(right - left) * 4);
            else for (int cx = left; cx < right; ++cx, from += 4, to += 4) PutPixel(to, from, true);
        }
        return;
    }

    const Scaler scaler(src, at, left, right);
    // Bands on several threads: one thread is too slow for 30 large frames per second.
    const int bands = std::clamp((bottom - top) / 64, 1, std::clamp((int)std::thread::hardware_concurrency() / 2, 1, 8));
    std::vector<int> indices(bands);
    std::iota(indices.begin(), indices.end(), 0);
    std::for_each(std::execution::par, indices.begin(), indices.end(), [&](int band) {
        scaler.Draw(canvas, top + (bottom - top) * band / bands, top + (bottom - top) * (band + 1) / bands);
    });
}

// Written under another name first, so that a failed run costs no older file.
static bool WritePng(const std::wstring& path, const Image& image, TemporaryFile& partial) {
    try {
        CreateParentFolders(path);
        if (!partial.Create(path, L".png")) return false;
        auto factory = winrt::create_instance<IWICImagingFactory>(CLSID_WICImagingFactory);
        com_ptr<IWICStream> stream;
        check_hresult(factory->CreateStream(stream.put()));
        check_hresult(stream->InitializeFromFilename(partial.Path().c_str(), GENERIC_WRITE));
        com_ptr<IWICBitmapEncoder> encoder;
        check_hresult(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
        check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
        com_ptr<IWICBitmapFrameEncode> frame;
        check_hresult(encoder->CreateNewFrame(frame.put(), nullptr));
        check_hresult(frame->Initialize(nullptr));
        check_hresult(frame->SetSize(image.width, image.height));
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        check_hresult(frame->SetPixelFormat(&format));
        if (format != GUID_WICPixelFormat32bppBGRA) return false;
        check_hresult(frame->WritePixels(image.height, image.width * 4, (UINT)image.pixels.size(), const_cast<BYTE*>(image.pixels.data())));
        check_hresult(frame->Commit());
        check_hresult(encoder->Commit());
        return true;
    } catch (winrt::hresult_error const&) {
        return false;
    }
}

bool SavePng(const std::wstring& path, const Image& image) {
    TemporaryFile partial;
    return WritePng(path, image, partial) && partial.MoveTo(path);
}

bool SaveNewPng(std::wstring& path, const Image& image) {
    TemporaryFile partial;
    if (!WritePng(path, image, partial)) return false;
    std::wstring name = partial.MoveBeside(path);
    if (name.empty()) return false;
    path = name;
    return true;
}
