#include "encode/mp4_writer.h"

#include <codecapi.h>
#include <strmif.h>

#include <cstring>

using winrt::check_hresult;
using winrt::com_ptr;

static void SetFrameFormat(IMFMediaType* type, const VideoSettings& video) {
    check_hresult(type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
    check_hresult(MFSetAttributeSize(type, MF_MT_FRAME_SIZE, video.width, video.height));
    check_hresult(MFSetAttributeRatio(type, MF_MT_FRAME_RATE, video.rateNumerator, video.rateDenominator));
    check_hresult(MFSetAttributeRatio(type, MF_MT_PIXEL_ASPECT_RATIO, 1, 1));
}

HRESULT Mp4Writer::Open(const std::wstring& path, const VideoSettings& video, UINT32 audioBytesPerSecond) try {
    writer_ = nullptr;
    com_ptr<IMFAttributes> attributes;
    check_hresult(MFCreateAttributes(attributes.put(), 1));
    attributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, video.hardware);
    com_ptr<IMFSinkWriter> writer;
    check_hresult(MFCreateSinkWriterFromURL(path.c_str(), nullptr, attributes.get(), writer.put()));

    auto output = VideoType(MFVideoFormat_H264);
    SetFrameFormat(output.get(), video);
    output->SetUINT32(MF_MT_AVG_BITRATE, video.bitrate);
    output->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
    check_hresult(writer->AddStream(output.get(), &video_));
    auto input = VideoType(video.input);
    SetFrameFormat(input.get(), video);
    input->SetUINT32(MF_MT_DEFAULT_STRIDE, (UINT32)(video.input == MFVideoFormat_NV12 ? video.width : video.width * 4));
    input->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
    check_hresult(writer->SetInputMediaType(video_, input.get(), nullptr));

    if (audioBytesPerSecond) {
        check_hresult(writer->AddStream(AacType(audioBytesPerSecond).get(), &audio_));
        check_hresult(writer->SetInputMediaType(audio_, PcmType().get(), nullptr));
    }
    com_ptr<ICodecAPI> codec;
    if (video.constantBitrate && SUCCEEDED(writer->GetServiceForStream(video_, GUID_NULL, IID_PPV_ARGS(codec.put())))) {
        VARIANT value{};
        value.vt = VT_UI4;
        value.ulVal = eAVEncCommonRateControlMode_CBR;
        codec->SetValue(&CODECAPI_AVEncCommonRateControlMode, &value);
        value.ulVal = video.bitrate;
        codec->SetValue(&CODECAPI_AVEncCommonMeanBitRate, &value);
    }
    check_hresult(writer->BeginWriting());
    writer_ = writer;
    return S_OK;
} catch (winrt::hresult_error const& e) {
    return e.code();
}

HRESULT Mp4Writer::Write(DWORD stream, const void* data, size_t bytes, int64_t time, int64_t duration) try {
    com_ptr<IMFMediaBuffer> buffer;
    check_hresult(MFCreateMemoryBuffer((DWORD)bytes, buffer.put()));
    BYTE* target = nullptr;
    check_hresult(buffer->Lock(&target, nullptr, nullptr));
    if (data) std::memcpy(target, data, bytes);
    else std::memset(target, 0, bytes);
    check_hresult(buffer->Unlock());
    check_hresult(buffer->SetCurrentLength((DWORD)bytes));
    com_ptr<IMFSample> sample;
    check_hresult(MFCreateSample(sample.put()));
    check_hresult(sample->AddBuffer(buffer.get()));
    check_hresult(sample->SetSampleTime(time));
    check_hresult(sample->SetSampleDuration(duration));
    std::lock_guard lock(mutex_);
    return writer_->WriteSample(stream, sample.get());
} catch (winrt::hresult_error const& e) {
    return e.code();
}

HRESULT Mp4Writer::WriteAudioSample(IMFSample* sample) {
    std::lock_guard lock(mutex_);
    return writer_->WriteSample(audio_, sample);
}

HRESULT Mp4Writer::Finalize() {
    std::lock_guard lock(mutex_);
    HRESULT hr = writer_->Finalize();
    writer_ = nullptr;
    return hr;
}
