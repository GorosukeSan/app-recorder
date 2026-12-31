// Media Foundation helpers used by the writer, the readers and the compressor.
#pragma once
#include "core/win.h"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <cstdint>
#include <optional>
#include <string>

struct MediaRuntime {
    MediaRuntime() { winrt::check_hresult(MFStartup(MF_VERSION, MFSTARTUP_FULL)); }
    ~MediaRuntime() { MFShutdown(); }
};

winrt::com_ptr<IMFMediaType> VideoType(const GUID& subtype);
winrt::com_ptr<IMFMediaType> PcmType();                         // 48 kHz 16-bit stereo
winrt::com_ptr<IMFMediaType> AacType(uint32_t bytesPerSecond);  // 48 kHz stereo

struct MediaStreams {
    std::optional<DWORD> video, audio;  // first stream of each kind
    UINT32 width = 0, height = 0;
    UINT32 rateNumerator = 30, rateDenominator = 1;
    double Fps() const { return (double)rateNumerator / rateDenominator; }
};
winrt::com_ptr<IMFSourceReader> OpenMedia(const std::wstring& path, std::string& error);
MediaStreams FindStreams(IMFSourceReader* reader);
double MediaDuration(IMFSourceReader* reader);  // seconds; 0 when unknown
