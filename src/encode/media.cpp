#include "encode/media.h"

#include "audio/process_loopback.h"
#include "core/files.h"
#include "core/text.h"

#include <mferror.h>

using winrt::check_hresult;
using winrt::com_ptr;

namespace {
com_ptr<IMFMediaType> MediaType(const GUID& major, const GUID& subtype) {
    com_ptr<IMFMediaType> type;
    check_hresult(MFCreateMediaType(type.put()));
    check_hresult(type->SetGUID(MF_MT_MAJOR_TYPE, major));
    check_hresult(type->SetGUID(MF_MT_SUBTYPE, subtype));
    return type;
}

com_ptr<IMFMediaType> AudioType(const GUID& subtype, uint32_t bytesPerSecond) {
    auto type = MediaType(MFMediaType_Audio, subtype);
    type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kAudioRate);
    type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, kAudioChannels);
    type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, bytesPerSecond);
    return type;
}
}  // namespace

com_ptr<IMFMediaType> VideoType(const GUID& subtype) { return MediaType(MFMediaType_Video, subtype); }

com_ptr<IMFMediaType> PcmType() {
    auto type = AudioType(MFAudioFormat_PCM, kAudioRate * kAudioFrameBytes);
    type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, kAudioFrameBytes);
    return type;
}

com_ptr<IMFMediaType> AacType(uint32_t bytesPerSecond) {
    auto type = AudioType(MFAudioFormat_AAC, bytesPerSecond);
    type->SetUINT32(MF_MT_AAC_PAYLOAD_TYPE, 0);
    return type;
}

com_ptr<IMFSourceReader> OpenMedia(const std::wstring& path, std::string& error) {
    com_ptr<IMFSourceReader> reader;
    if (!PathExists(path)) {
        error = "file not found: " + Utf8(path);
        return reader;
    }
    com_ptr<IMFAttributes> attributes;
    check_hresult(MFCreateAttributes(attributes.put(), 1));
    attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);  // allows RGB32 output
    HRESULT hr = MFCreateSourceReaderFromURL(path.c_str(), attributes.get(), reader.put());
    if (FAILED(hr)) error = "cannot open the video " + HexCode(hr);
    return reader;
}

MediaStreams FindStreams(IMFSourceReader* reader) {
    MediaStreams streams;
    for (DWORD i = 0;; ++i) {
        com_ptr<IMFMediaType> type;
        if (FAILED(reader->GetNativeMediaType(i, 0, type.put()))) return streams;
        GUID major{};
        type->GetGUID(MF_MT_MAJOR_TYPE, &major);
        if (major == MFMediaType_Video && !streams.video) {
            streams.video = i;
            MFGetAttributeSize(type.get(), MF_MT_FRAME_SIZE, &streams.width, &streams.height);
            UINT32 numerator = 0, denominator = 0;
            MFGetAttributeRatio(type.get(), MF_MT_FRAME_RATE, &numerator, &denominator);
            if (numerator && denominator) {
                streams.rateNumerator = numerator;
                streams.rateDenominator = denominator;
            }
        } else if (major == MFMediaType_Audio && !streams.audio) {
            streams.audio = i;
        }
    }
}

double MediaDuration(IMFSourceReader* reader) {
    PROPVARIANT value;
    PropVariantInit(&value);
    double seconds = 0;
    if (SUCCEEDED(reader->GetPresentationAttribute((DWORD)MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &value))) seconds = value.uhVal.QuadPart / 1e7;
    PropVariantClear(&value);
    return seconds;
}
