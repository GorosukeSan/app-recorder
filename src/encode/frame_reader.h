// Decodes the video stream of a file to BGRA images.
#pragma once
#include "capture/image.h"
#include "encode/media.h"

// Copies a decoded RGB32 sample; width and height cut off the rows that decoders add (1080 -> 1088).
bool CopyRgbSample(IMFSample* sample, IMFMediaType* type, int width, int height, Image& out);

class FrameReader {
public:
    bool Open(const std::wstring& path, std::string& error);
    void Seek(double seconds);

    enum class Result { Frame, End, Failed };
    Result Next(std::string& error);      // decodes the next frame
    double Time() const { return time_; } // of the current frame, in seconds
    bool Copy(Image& out) const;          // the current frame

    int Width() const { return width_; }
    int Height() const { return height_; }
    double Fps() const { return fps_; }
    double Duration() const { return duration_; }

private:
    winrt::com_ptr<IMFSourceReader> reader_;
    winrt::com_ptr<IMFMediaType> type_;
    winrt::com_ptr<IMFSample> sample_;
    DWORD stream_ = 0;
    int width_ = 0, height_ = 0;
    double fps_ = 30, duration_ = 0, time_ = 0;
};
