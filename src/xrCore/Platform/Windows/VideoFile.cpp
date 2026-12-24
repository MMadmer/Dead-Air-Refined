// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/VideoFile.h"

#include "xrCore/Platform/Library.h"

#include <windows.h>
// The identifiers of Media Foundation this file names are defined in it.
#include <initguid.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace Platform
{
namespace
{
using Microsoft::WRL::ComPtr;

// Media Foundation is loaded with the first video: a Windows N without its Media Feature Pack has none.
struct MediaFoundation
{
    Library platform{ "mfplat.dll" };
    Library readers{ "mfreadwrite.dll" };

    decltype(&MFStartup) startup = platform.find<decltype(&MFStartup)>("MFStartup");
    decltype(&MFShutdown) shutdown = platform.find<decltype(&MFShutdown)>("MFShutdown");
    decltype(&MFCreateAttributes) create_attributes =
        platform.find<decltype(&MFCreateAttributes)>("MFCreateAttributes");
    decltype(&MFCreateMediaType) create_type = platform.find<decltype(&MFCreateMediaType)>("MFCreateMediaType");
    decltype(&MFCreateMFByteStreamOnStream) create_bytes =
        platform.find<decltype(&MFCreateMFByteStreamOnStream)>("MFCreateMFByteStreamOnStream");
    decltype(&MFCreateSourceReaderFromByteStream) create_reader =
        readers.find<decltype(&MFCreateSourceReaderFromByteStream)>("MFCreateSourceReaderFromByteStream");

    [[nodiscard]] explicit operator bool() const
    {
        return startup && shutdown && create_attributes && create_type && create_bytes && create_reader;
    }

    // Never let go: threads of its own may outlive the last reader.
    [[nodiscard]] static const MediaFoundation& get()
    {
        static const MediaFoundation& library = *new MediaFoundation;
        return library;
    }
};

// The bytes of a file as the stream Media Foundation reads.
class BytesStream final : public IStream
{
    std::atomic<ULONG> m_references{ 1 };
    const FileBytes m_file;
    u64 m_at{};

public:
    explicit BytesStream(const FileBytes& file) : m_file(file) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override
    {
        if (!out)
            return E_POINTER;
        *out = nullptr;
        if (id != __uuidof(IUnknown) && id != __uuidof(ISequentialStream) && id != __uuidof(IStream))
            return E_NOINTERFACE;
        *out = static_cast<IStream*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_references; }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG left = --m_references;
        if (!left)
            delete this;
        return left;
    }

    HRESULT STDMETHODCALLTYPE Read(void* to, ULONG wanted, ULONG* read) override
    {
        const u64 size = m_file.data.size();
        const auto count = size_t(std::min<u64>(wanted, m_at < size ? size - m_at : 0));
        if (count)
            std::memcpy(to, m_file.data.data() + m_at, count);
        m_at += count;
        if (read)
            *read = ULONG(count);
        return count == wanted ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER move, DWORD origin, ULARGE_INTEGER* at) override
    {
        const u64 from = origin == STREAM_SEEK_CUR ? m_at : origin == STREAM_SEEK_END ? m_file.data.size() : 0;
        const s64 to = s64(from) + move.QuadPart;
        if (origin > STREAM_SEEK_END || to < 0)
            return STG_E_INVALIDFUNCTION;
        m_at = u64(to);
        if (at)
            at->QuadPart = m_at;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Stat(STATSTG* stat, DWORD) override
    {
        if (!stat)
            return E_POINTER;
        *stat = {};
        stat->type = STGTY_STREAM;
        stat->cbSize.QuadPart = m_file.data.size();
        stat->grfMode = STGM_READ;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Commit(DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Write(const void*, ULONG, ULONG*) override { return STG_E_ACCESSDENIED; }
    HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CopyTo(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) override
    {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE Revert() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override
    {
        return STG_E_INVALIDFUNCTION;
    }
    HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override
    {
        return STG_E_INVALIDFUNCTION;
    }
    HRESULT STDMETHODCALLTYPE Clone(IStream**) override { return E_NOTIMPL; }
};

constexpr double TICK = 1e-7; // seconds, of the times of Media Foundation

// One stream of a file, decoded by a reader of its own.
class StreamReader final : Noncopyable
{
    DWORD m_stream{};
    bool m_joined{}, m_started{}; // the thread the apartment, and Media Foundation
    ComPtr<IMFSourceReader> m_reader;

public:
    ComPtr<IMFSample> sample; // that was read last
    double time{};            // of it, in seconds

    ~StreamReader()
    {
        sample.Reset();
        m_reader.Reset();
        if (m_started)
            MediaFoundation::get().shutdown();
        if (m_joined)
            CoUninitialize();
    }

    bool open(const FileBytes& file, DWORD stream)
    {
        const MediaFoundation& mf = MediaFoundation::get();
        if (!mf)
            return false;
        m_stream = stream;
        m_joined = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        m_started = SUCCEEDED(mf.startup(MF_VERSION, MFSTARTUP_LITE));
        if (!m_started)
            return false;

        ComPtr<IStream> source;
        source.Attach(new BytesStream(file));
        ComPtr<IMFByteStream> bytes;
        ComPtr<IMFAttributes> attributes;
        return SUCCEEDED(mf.create_bytes(source.Get(), &bytes)) && SUCCEEDED(mf.create_attributes(&attributes, 1)) &&
            SUCCEEDED(attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE)) &&
            SUCCEEDED(mf.create_reader(bytes.Get(), attributes.Get(), &m_reader)) &&
            SUCCEEDED(m_reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE)) &&
            SUCCEEDED(m_reader->SetStreamSelection(stream, TRUE));
    }

    bool decode_to(const GUID& kind, const GUID& format)
    {
        ComPtr<IMFMediaType> type;
        return SUCCEEDED(MediaFoundation::get().create_type(&type)) &&
            SUCCEEDED(type->SetGUID(MF_MT_MAJOR_TYPE, kind)) && SUCCEEDED(type->SetGUID(MF_MT_SUBTYPE, format)) &&
            SUCCEEDED(m_reader->SetCurrentMediaType(m_stream, nullptr, type.Get()));
    }

    // Of what comes out of the decoder; none when it does not tell.
    [[nodiscard]] ComPtr<IMFMediaType> format() const
    {
        ComPtr<IMFMediaType> type;
        if (FAILED(m_reader->GetCurrentMediaType(m_stream, &type)))
            type.Reset();
        return type;
    }

    [[nodiscard]] double length() const
    {
        PROPVARIANT value;
        PropVariantInit(&value);
        const bool told = SUCCEEDED(m_reader->GetPresentationAttribute(
                              DWORD(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &value)) &&
            value.vt == VT_UI8;
        const double seconds = told ? double(value.uhVal.QuadPart) * TICK : 0.;
        PropVariantClear(&value);
        return seconds;
    }

    // `changed`: another format begins with this sample.
    VideoStep next(bool& changed)
    {
        changed = false;
        while (true)
        {
            DWORD flags = 0;
            LONGLONG stamp = 0;
            sample.Reset();
            if (FAILED(m_reader->ReadSample(m_stream, 0, nullptr, &flags, &stamp, &sample)) ||
                flags & MF_SOURCE_READERF_ERROR)
                return VideoStep::Failed;
            changed = changed || flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED;
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
                return VideoStep::End;
            if (!sample)
                continue;
            time = double(stamp) * TICK;
            return VideoStep::Next;
        }
    }

    bool rewind()
    {
        PROPVARIANT start;
        PropVariantInit(&start);
        start.vt = VT_I8;
        start.hVal.QuadPart = 0;
        return SUCCEEDED(m_reader->SetCurrentPosition(GUID{}, start));
    }
};

// Little-endian, signed but for a single byte.
float sample_value(const u8* at, u32 bytes)
{
    if (bytes == 1)
        return float(at[0] - 128) / 128.f;
    u32 bits = 0;
    for (u32 i = 0; i < bytes; ++i)
        bits |= u32(at[i]) << (32 - 8 * (bytes - i));
    return float(double(s32(bits)) / 2147483648.);
}
} // namespace

struct VideoPicture::State
{
    StreamReader reader;
    u32 width{}, height{};
    u32 left{}, top{}; // of the picture in a decoded frame: a decoder pads 1080 rows to 1088
    u32 rows{};        // of the frame
    LONG pitch{};

    bool read_format()
    {
        const ComPtr<IMFMediaType> type = reader.format();
        UINT32 frame_width = 0;
        if (!type || FAILED(MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &frame_width, &rows)))
            return false;
        width = frame_width;
        height = rows;
        left = top = 0;
        pitch = LONG(MFGetAttributeUINT32(type.Get(), MF_MT_DEFAULT_STRIDE, frame_width * 4));

        MFVideoArea shown{};
        UINT32 size = 0;
        if (SUCCEEDED(type->GetBlob(
                MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&shown), sizeof(shown), &size)) &&
            size == sizeof(shown) && shown.Area.cx > 0 && shown.Area.cy > 0 && shown.OffsetX.value >= 0 &&
            shown.OffsetY.value >= 0)
        {
            left = std::min(u32(shown.OffsetX.value), frame_width);
            top = std::min(u32(shown.OffsetY.value), rows);
            width = std::min(u32(shown.Area.cx), frame_width - left);
            height = std::min(u32(shown.Area.cy), rows - top);
        }
        return width && height;
    }

    void copy_rows(const BYTE* first, LONG step, u32* pixels) const
    {
        for (u32 y = 0; y < height; ++y)
        {
            const auto* from = reinterpret_cast<const u32*>(first + s64(y + top) * step) + left;
            for (u32 x = 0; x < width; ++x)
                pixels[x] = 0xff000000 | (from[x] & 0xff00) | (from[x] & 0xff) << 16 | (from[x] >> 16 & 0xff);
            pixels += width;
        }
    }
};

VideoPicture::VideoPicture() = default;
VideoPicture::~VideoPicture() = default;

bool VideoPicture::open(const FileBytes& file)
{
    m_state = std::make_unique<State>();
    if (m_state->reader.open(file, DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM)) &&
        m_state->reader.decode_to(MFMediaType_Video, MFVideoFormat_RGB32) && m_state->read_format())
        return true;
    m_state.reset();
    return false;
}

u32 VideoPicture::width() const { return m_state->width; }
u32 VideoPicture::height() const { return m_state->height; }
double VideoPicture::length() const { return m_state->reader.length(); }
double VideoPicture::time() const { return m_state->reader.time; }
bool VideoPicture::rewind() { return m_state->reader.rewind(); }

VideoStep VideoPicture::next()
{
    bool changed;
    const VideoStep step = m_state->reader.next(changed);
    return changed && !m_state->read_format() ? VideoStep::Failed : step;
}

bool VideoPicture::copy(u32* pixels) const
{
    const State& state = *m_state;
    ComPtr<IMFMediaBuffer> buffer;
    if (!state.reader.sample || FAILED(state.reader.sample->ConvertToContiguousBuffer(&buffer)))
        return false;

    BYTE* data = nullptr;
    ComPtr<IMF2DBuffer> plane;
    if (LONG step = 0; SUCCEEDED(buffer.As(&plane)) && SUCCEEDED(plane->Lock2D(&data, &step)))
    {
        state.copy_rows(data, step, pixels);
        plane->Unlock2D();
        return true;
    }

    DWORD size = 0;
    if (FAILED(buffer->Lock(&data, nullptr, &size)))
        return false;
    const auto row = size_t(std::abs(state.pitch));
    const bool whole = row * state.rows <= size && size_t(state.left + state.width) * 4 <= row;
    // The first row of a picture that stands bottom up is the last one in memory.
    if (whole)
        state.copy_rows(state.pitch < 0 ? data + row * (state.rows - 1) : data, state.pitch, pixels);
    buffer->Unlock();
    return whole;
}

struct VideoSound::State
{
    StreamReader reader;
    u32 rate{}, channels{}, speakers{};
    u32 bytes{}; // of a sample of one channel
    bool real{}; // its samples are floating-point numbers
    std::vector<float> samples;

    bool read_format()
    {
        const ComPtr<IMFMediaType> type = reader.format();
        GUID format{};
        if (!type || FAILED(type->GetGUID(MF_MT_SUBTYPE, &format)))
            return false;
        real = format == MFAudioFormat_Float;
        rate = MFGetAttributeUINT32(type.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 0);
        channels = MFGetAttributeUINT32(type.Get(), MF_MT_AUDIO_NUM_CHANNELS, 0);
        speakers = MFGetAttributeUINT32(type.Get(), MF_MT_AUDIO_CHANNEL_MASK, 0);
        bytes = channels ? MFGetAttributeUINT32(type.Get(), MF_MT_AUDIO_BLOCK_ALIGNMENT, 0) / channels : 0;
        return rate && (real ? bytes == sizeof(float) : bytes >= 1 && bytes <= 4);
    }

    bool read_samples()
    {
        ComPtr<IMFMediaBuffer> buffer;
        BYTE* data = nullptr;
        DWORD size = 0;
        if (FAILED(reader.sample->ConvertToContiguousBuffer(&buffer)) || FAILED(buffer->Lock(&data, nullptr, &size)))
            return false;
        samples.resize(size_t(size) / (bytes * channels) * channels);
        if (real)
            std::memcpy(samples.data(), data, samples.size() * sizeof(float));
        else
            for (size_t i = 0; i < samples.size(); ++i)
                samples[i] = sample_value(data + i * bytes, bytes);
        buffer->Unlock();
        return true;
    }
};

VideoSound::VideoSound() = default;
VideoSound::~VideoSound() = default;

bool VideoSound::open(const FileBytes& file)
{
    m_state = std::make_unique<State>();
    StreamReader& reader = m_state->reader;
    if (reader.open(file, DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM)) &&
        (reader.decode_to(MFMediaType_Audio, MFAudioFormat_Float) ||
            reader.decode_to(MFMediaType_Audio, MFAudioFormat_PCM)) &&
        m_state->read_format())
        return true;
    m_state.reset();
    return false;
}

u32 VideoSound::rate() const { return m_state->rate; }
u32 VideoSound::channels() const { return m_state->channels; }
u32 VideoSound::speakers() const { return m_state->speakers; }
std::span<const float> VideoSound::samples() const { return m_state->samples; }
double VideoSound::time() const { return m_state->reader.time; }
bool VideoSound::rewind() { return m_state->reader.rewind(); }

VideoStep VideoSound::next()
{
    bool changed;
    const VideoStep step = m_state->reader.next(changed);
    if (changed && !m_state->read_format())
        return VideoStep::Failed;
    return step == VideoStep::Next && !m_state->read_samples() ? VideoStep::Failed : step;
}
} // namespace Platform
