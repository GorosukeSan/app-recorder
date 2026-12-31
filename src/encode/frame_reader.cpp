#include "encode/frame_reader.h"

#include "core/text.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

using winrt::com_ptr;

bool CopyRgbSample(IMFSample* sample, IMFMediaType* type, int width, int height, Image& out) {
    com_ptr<IMFMediaBuffer> buffer;
    if (FAILED(sample->ConvertToContiguousBuffer(buffer.put()))) return false;
    out.Reset(width, height);
    auto copy = [&](const BYTE* top, ptrdiff_t stride) {
        for (int y = 0; y < height; ++y) std::memcpy(out.At(0, y), top + stride * y, (size_t)width * 4);
        for (size_t i = 3; i < out.pixels.size(); i += 4) out.pixels[i] = 255;
    };
    BYTE* data = nullptr;
    if (auto buffer2d = buffer.try_as<IMF2DBuffer>()) {
        LONG pitch = 0;
        if (FAILED(buffer2d->Lock2D(&data, &pitch))) return false;
        copy(data, pitch);
        buffer2d->Unlock2D();
        return true;
    }
    DWORD length = 0;
    if (FAILED(buffer->Lock(&data, nullptr, &length))) return false;
    UINT32 bufferWidth = width, bufferHeight = height;
    MFGetAttributeSize(type, MF_MT_FRAME_SIZE, &bufferWidth, &bufferHeight);
    const LONG typeStride = (LONG)MFGetAttributeUINT32(type, MF_MT_DEFAULT_STRIDE, 0);
    const bool bottomUp = typeStride < 0;
    // The media type does not always tell the padded row length, but the buffer length does, unless it has extra rows.
    ptrdiff_t stride = std::abs(typeStride);
    if (bufferHeight && length % bufferHeight == 0) stride = length / bufferHeight;
    else if (!stride) stride = (ptrdiff_t)bufferWidth * 4;
    bool fits = stride >= (ptrdiff_t)width * 4 && bufferHeight >= (UINT32)height && length >= stride * bufferHeight;
    if (fits) copy(bottomUp ? data + stride * (bufferHeight - 1) : data, bottomUp ? -stride : stride);
    buffer->Unlock();
    return fits;
}

bool FrameReader::Open(const std::wstring& path, std::string& error) {
    reader_ = OpenMedia(path, error);
    if (!reader_) return false;
    MediaStreams streams = FindStreams(reader_.get());
    if (!streams.video || !streams.width || !streams.height) {
        error = "no video stream";
        return false;
    }
    stream_ = *streams.video;
    fps_ = streams.Fps();
    reader_->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    reader_->SetStreamSelection(stream_, TRUE);
    HRESULT hr = reader_->SetCurrentMediaType(stream_, nullptr, VideoType(MFVideoFormat_RGB32).get());
    if (SUCCEEDED(hr)) hr = reader_->GetCurrentMediaType(stream_, type_.put());
    if (FAILED(hr)) {
        error = "video decoder setup failed " + HexCode(hr);
        return false;
    }
    UINT32 decodedWidth = streams.width, decodedHeight = streams.height;
    MFGetAttributeSize(type_.get(), MF_MT_FRAME_SIZE, &decodedWidth, &decodedHeight);
    width_ = (int)std::min(streams.width, decodedWidth);
    height_ = (int)std::min(streams.height, decodedHeight);
    duration_ = MediaDuration(reader_.get());
    if (duration_ <= 0) error = "cannot read the duration";
    return duration_ > 0;
}

void FrameReader::Seek(double seconds) {
    PROPVARIANT position{};
    position.vt = VT_I8;
    position.hVal.QuadPart = (LONGLONG)(std::max(0.0, seconds) * 1e7);
    reader_->SetCurrentPosition(GUID_NULL, position);
}

FrameReader::Result FrameReader::Next(std::string& error) {
    for (;;) {
        DWORD flags = 0;
        LONGLONG time = 0;
        com_ptr<IMFSample> sample;
        HRESULT hr = reader_->ReadSample(stream_, 0, nullptr, &flags, &time, sample.put());
        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ERROR)) {
            error = "cannot decode the video " + HexCode(hr);
            return Result::Failed;
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) return Result::End;
        if (!sample) continue;
        sample_ = sample;
        time_ = time / 1e7;
        return Result::Frame;
    }
}

bool FrameReader::Copy(Image& out) const { return sample_ && CopyRgbSample(sample_.get(), type_.get(), width_, height_, out); }
