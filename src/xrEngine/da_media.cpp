// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "da_media.h"
#include "VideoTexels.h"
#include "xrTheora_Surface.h"
#include "xrCore/Platform/VideoFile.h"
#include "xrCore/Threading/ThreadUtil.h"
#include "xrSound/Sound.h"
#include "xrSound/SoundFeed.h"

#include <wincodec.h>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <limits>
#include <mutex>
#include <optional>
#include <thread>

namespace
{
template <class T>
void release(T*& p)
{
    if (p)
        p->Release();
    p = nullptr;
}

struct Candidate
{
    pcstr ext;
    DaMediaKind kind;
};

constexpr Candidate candidates[] = {
    { ".ogm", DaMediaKind::Theora },
    { ".avi", DaMediaKind::Avi },
    { ".gif", DaMediaKind::Gif },
    { ".mp4", DaMediaKind::Video },
    { ".webm", DaMediaKind::Video },
    { ".wmv", DaMediaKind::Video },
    { ".seq", DaMediaKind::Sequence },
    { ".dds", DaMediaKind::Image },
};
} // namespace

namespace
{
struct PublishedPicture
{
    u32 width{};
    u32 height{};
    xr_vector<u8> pixels;
    u32 revision{};
};

std::mutex g_pictures_lock;
xr_map<xr_string, PublishedPicture> g_pictures;

class PictureSource final : public CDaMediaSource
{
    xr_string m_id;
    xr_vector<u8> m_copy;
    u32 m_revision{};

    // the picture's pixels when they are newer than the copy and of its size
    bool take(bool first)
    {
        std::lock_guard lock(g_pictures_lock);
        const auto it = g_pictures.find(m_id);
        if (it == g_pictures.end() || it->second.pixels.empty())
            return false;
        const PublishedPicture& picture = it->second;
        if (first)
        {
            m_width = picture.width;
            m_height = picture.height;
        }
        else if (picture.revision == m_revision || picture.width != m_width || picture.height != m_height)
            return false;
        m_copy = picture.pixels;
        m_revision = picture.revision;
        m_pixels = m_copy.data();
        return true;
    }

public:
    explicit PictureSource(pcstr id) : m_id(id) {}
    bool Open() { return take(true); }
    bool Update(u32) override { return take(false); }
};
} // namespace

void da_media_publish(pcstr id, u32 width, u32 height, const u8* rgba)
{
    std::lock_guard lock(g_pictures_lock);
    PublishedPicture& picture = g_pictures[id];
    picture.width = width;
    picture.height = height;
    picture.pixels.assign(rgba, rgba + size_t(width) * height * 4);
    ++picture.revision;
}

void da_media_forget(pcstr id)
{
    std::lock_guard lock(g_pictures_lock);
    g_pictures.erase(id);
}

bool da_media_size(pcstr name, u32& width, u32& height)
{
    string_path fn;
    const DaMediaKind kind = da_media_resolve(name, fn);
    const auto header = [&](pcstr path, u8* to, u32 bytes) {
        IReader* file = FS.r_open(path);
        const bool ok = file && file->length() >= bytes;
        if (ok)
            file->r(to, bytes);
        if (file)
            FS.r_close(file);
        return ok;
    };
    switch (kind)
    {
    case DaMediaKind::None:
    case DaMediaKind::Image:
    {
        u8 dds[20];
        if (kind == DaMediaKind::None && !FS.exist(fn, "$game_textures$", name, ".dds"))
            return false;
        if (!header(fn, dds, sizeof(dds)) || memcmp(dds, "DDS ", 4))
            return false;
        height = *reinterpret_cast<const u32*>(dds + 12);
        width = *reinterpret_cast<const u32*>(dds + 16);
        return true;
    }
    case DaMediaKind::Gif:
    {
        u8 gif[10];
        if (!header(fn, gif, sizeof(gif)))
            return false;
        width = u32(gif[6]) | (u32(gif[7]) << 8);
        height = u32(gif[8]) | (u32(gif[9]) << 8);
        return true;
    }
    case DaMediaKind::Video:
        if (CDaMediaSource* video = CDaMediaSource::Open(kind, fn))
        {
            width = video->Width();
            height = video->Height();
            xr_delete(video);
            return true;
        }
        return false;
    case DaMediaKind::Theora:
    {
        CTheoraSurface theora;
        if (!theora.Load(fn))
            return false;
        width = theora.Width(true);
        height = theora.Height(true);
        return true;
    }
    default: return false;
    }
}

DaMediaKind da_media_resolve(pcstr name, string_path& fn)
{
    if (!strncmp(name, DA_MEDIA_PICTURE, sizeof(DA_MEDIA_PICTURE) - 1))
    {
        xr_strcpy(fn, name + sizeof(DA_MEDIA_PICTURE) - 1);
        return DaMediaKind::Picture;
    }

    DaMediaKind first = DaMediaKind::None;
    DaMediaKind loose = DaMediaKind::None;
    bool firstLoose = false;
    string_path path, loosePath;
    for (const Candidate& c : candidates)
    {
        // most names are a plain picture: the .dds only matters against a moving file of the same name
        if (c.kind == DaMediaKind::Image && first == DaMediaKind::None)
            break;
        if (!FS.exist(path, "$game_textures$", name, c.ext))
            continue;
        // the file system marks a file outside the archives with the largest archive index
        const CLocatorAPI::file* desc = FS.GetFileDesc(path);
        const bool isLoose = desc && desc->vfs == std::numeric_limits<size_t>::max();
        if (first == DaMediaKind::None)
        {
            first = c.kind;
            firstLoose = isLoose;
            xr_strcpy(fn, path);
        }
        if (loose == DaMediaKind::None && isLoose)
        {
            loose = c.kind;
            xr_strcpy(loosePath, path);
        }
    }
    if (loose != DaMediaKind::None && !firstLoose)
    {
        xr_strcpy(fn, loosePath);
        return loose;
    }
    return first;
}

u32 da_media_time() { return Device.TimeContinualNow(); }

DaUIShaderState g_da_ui_shader;

namespace
{
u16 read_u16(IWICMetadataQueryReader* query, LPCWSTR name, u16 fallback)
{
    PROPVARIANT value;
    PropVariantInit(&value);
    u16 result = fallback;
    if (SUCCEEDED(query->GetMetadataByName(name, &value)))
    {
        if (value.vt == VT_UI2)
            result = value.uiVal;
        else if (value.vt == VT_UI1)
            result = value.bVal;
    }
    PropVariantClear(&value);
    return result;
}

// An animated GIF through WIC: each frame composed over the ones before it the way its disposal says,
// at its own delay. The composed frames are kept while they fit in a budget, so only the first loop of
// a small GIF decodes; a large one decodes as it plays.
class GifSource final : public CDaMediaSource
{
    struct Frame
    {
        u32 left, top, width, height;
        u32 start; // ms from the start of a loop
        u8 disposal;
    };

    static constexpr size_t cache_budget = 96u << 20;

    IReader* m_file{};
    IWICImagingFactory* m_factory{};
    IWICStream* m_stream{};
    IWICBitmapDecoder* m_decoder{};
    xr_vector<Frame> m_frames;
    u32 m_loop{}; // ms
    xr_vector<u8> m_canvas;
    xr_vector<u8> m_saved; // the canvas a "restore to previous" frame puts back
    xr_vector<u8> m_scratch;
    xr_vector<xr_vector<u8>> m_cache;
    bool m_caching{};
    int m_shown{ -1 }; // the frame Pixels shows
    int m_composed{ -1 }; // the frame the canvas holds
    u32 m_start{};

    // Composing goes forward from the frame the canvas holds; going back starts it over.
    void compose_to(int target)
    {
        const int from = target < m_composed ? -1 : m_composed;
        for (int i = from + 1; i <= target; ++i)
        {
            compose(i);
            if (m_caching && m_cache[i].empty())
                m_cache[i] = m_canvas;
        }
        m_composed = target;
    }

    void compose(int index)
    {
        if (index == 0)
            std::fill(m_canvas.begin(), m_canvas.end(), u8(0));
        else
        {
            // what the frame before leaves behind
            const Frame& prev = m_frames[index - 1];
            if (prev.disposal == 2)
                clear_rect(prev);
            else if (prev.disposal == 3 && m_saved.size() == m_canvas.size())
                m_canvas = m_saved;
        }

        const Frame& f = m_frames[index];
        if (f.disposal == 3)
            m_saved = m_canvas;

        IWICBitmapFrameDecode* frame = nullptr;
        IWICFormatConverter* converter = nullptr;
        if (SUCCEEDED(m_decoder->GetFrame(index, &frame)) && SUCCEEDED(m_factory->CreateFormatConverter(&converter)) &&
            SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0,
                WICBitmapPaletteTypeCustom)))
        {
            UINT w = 0, h = 0;
            converter->GetSize(&w, &h);
            m_scratch.resize(size_t(w) * h * 4);
            if (SUCCEEDED(converter->CopyPixels(nullptr, w * 4, UINT(m_scratch.size()), m_scratch.data())))
            {
                // a GIF's pixel is there or not: the transparent ones leave the canvas as it is
                const u32 rw = std::min(w, m_width > f.left ? m_width - f.left : 0);
                const u32 rh = std::min(h, m_height > f.top ? m_height - f.top : 0);
                for (u32 y = 0; y < rh; ++y)
                {
                    const u8* src = &m_scratch[size_t(y) * w * 4];
                    u8* dst = &m_canvas[(size_t(f.top + y) * m_width + f.left) * 4];
                    for (u32 x = 0; x < rw; ++x, src += 4, dst += 4)
                        if (src[3])
                            memcpy(dst, src, 4);
                }
            }
        }
        release(converter);
        release(frame);
    }

    void clear_rect(const Frame& f)
    {
        const u32 rw = std::min(f.width, m_width > f.left ? m_width - f.left : 0);
        const u32 rh = std::min(f.height, m_height > f.top ? m_height - f.top : 0);
        for (u32 y = 0; y < rh; ++y)
            memset(&m_canvas[(size_t(f.top + y) * m_width + f.left) * 4], 0, size_t(rw) * 4);
    }

public:
    ~GifSource() override
    {
        release(m_decoder);
        release(m_stream);
        release(m_factory);
        if (m_file)
            FS.r_close(m_file);
    }

    bool Open(pcstr fn)
    {
        // WIC needs COM; a thread that has none joins the process's multithreaded apartment, whichever
        // thread loads the texture, without being initialised for good in one model or the other
        static const bool mta = [] {
            CO_MTA_USAGE_COOKIE cookie{};
            return SUCCEEDED(CoIncrementMTAUsage(&cookie));
        }();
        UNUSED(mta);
        m_file = FS.r_open(fn);
        if (!m_file || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_factory))) ||
            FAILED(m_factory->CreateStream(&m_stream)) ||
            FAILED(m_stream->InitializeFromMemory(static_cast<BYTE*>(m_file->pointer()), DWORD(m_file->length()))) ||
            FAILED(m_factory->CreateDecoderFromStream(m_stream, nullptr, WICDecodeMetadataCacheOnLoad, &m_decoder)))
            return false;

        UINT count = 0;
        if (FAILED(m_decoder->GetFrameCount(&count)) || !count)
            return false;

        IWICMetadataQueryReader* global = nullptr;
        if (SUCCEEDED(m_decoder->GetMetadataQueryReader(&global)))
        {
            m_width = read_u16(global, L"/logscrdesc/Width", 0);
            m_height = read_u16(global, L"/logscrdesc/Height", 0);
            release(global);
        }

        m_frames.resize(count);
        u32 time = 0;
        for (UINT i = 0; i < count; ++i)
        {
            Frame& f = m_frames[i];
            f = {};
            f.start = time;
            IWICBitmapFrameDecode* frame = nullptr;
            if (FAILED(m_decoder->GetFrame(i, &frame)))
                return false;
            UINT w = 0, h = 0;
            frame->GetSize(&w, &h);
            if (w > VideoTexels::LARGEST || h > VideoTexels::LARGEST)
            {
                release(frame);
                return false;
            }
            f.width = w;
            f.height = h;
            u32 delay = 0;
            IWICMetadataQueryReader* query = nullptr;
            if (SUCCEEDED(frame->GetMetadataQueryReader(&query)))
            {
                f.left = read_u16(query, L"/imgdesc/Left", 0);
                f.top = read_u16(query, L"/imgdesc/Top", 0);
                delay = read_u16(query, L"/grctlext/Delay", 0) * 10u;
                f.disposal = u8(read_u16(query, L"/grctlext/Disposal", 0));
                release(query);
            }
            release(frame);
            // as the browsers do: a delay under 20 ms is played at 100 ms
            time += delay < 20 ? 100 : delay;
            if (!m_width || !m_height)
            {
                m_width = std::max(m_width, f.left + f.width);
                m_height = std::max(m_height, f.top + f.height);
            }
        }
        m_loop = std::max(time, 1u);
        if (!m_width || !m_height || m_width > VideoTexels::LARGEST || m_height > VideoTexels::LARGEST)
            return false;

        m_canvas.assign(size_t(m_width) * m_height * 4, 0);
        m_caching = count > 1 && m_canvas.size() * count <= cache_budget;
        if (m_caching)
            m_cache.resize(count);
        compose_to(0);
        m_shown = 0;
        m_pixels = m_canvas.data();
        return true;
    }

    bool Update(u32 time) override
    {
        int target = 0;
        if (!m_started)
        {
            m_started = true;
            m_start = time;
        }
        else if (m_frames.size() > 1)
        {
            const u32 t = (time - m_start) % m_loop;
            // the last frame that has started by t
            const auto it = std::upper_bound(m_frames.begin(), m_frames.end(), t,
                [](u32 value, const Frame& f) { return value < f.start; });
            target = int(it - m_frames.begin()) - 1;
        }
        if (target == m_shown)
            return false;

        if (m_caching && !m_cache[target].empty())
            m_pixels = m_cache[target].data();
        else
        {
            compose_to(target);
            m_pixels = m_canvas.data();
        }
        m_shown = target;
        return true;
    }
};

// The sound of a film on its way into the mixer. A loop of it takes as long as the file says, like those of the picture:
// silence stands for what the track lacks.
class FilmSound final : Noncopyable
{
    static constexpr double SLIP = .02; // seconds its samples may be off before they are moved to where they are due
    static constexpr float FADE = .25f; // seconds it goes out over with its film

    Platform::VideoSound m_track;
    std::shared_ptr<SoundFeed> m_feed;
    u32 m_rate{}, m_channels{};
    // In frames: a loop, how far it is in it, and the silence that comes before the samples.
    s64 m_loop{}, m_at{}, m_silence{};
    std::span<const float> m_samples; // that are read and not given yet
    bool m_lasts{};                   // the track has more of this loop

    // The track has other samples now.
    void take()
    {
        m_samples = m_track.samples();
        m_silence = std::llround(m_track.time() * m_rate) - m_at;
        if (std::abs(m_silence) <= s64(SLIP * m_rate))
            m_silence = 0;
        if (m_silence < 0)
            m_samples = m_samples.subspan(std::min(size_t(-m_silence) * m_channels, m_samples.size()));
        m_silence = std::max<s64>(m_silence, 0);
    }

public:
    ~FilmSound()
    {
        if (m_feed)
            m_feed->leave(FADE);
    }

    // None when the file has no sound, or nobody plays it.
    std::shared_ptr<SoundFeed> open(const Platform::FileBytes& file, double length)
    {
        // The first samples may tell another format than the file does.
        if (length <= 0. || !m_track.open(file) || m_track.next() != Platform::VideoStep::Next)
            return nullptr;
        m_rate = m_track.rate();
        m_channels = m_track.channels();
        m_loop = std::max<s64>(std::llround(length * m_rate), 1);
        m_lasts = true;
        take();
        m_feed = GEnv.Sound->play_film(m_rate, m_channels, m_track.speakers());
        return m_feed;
    }

    // As much as the mixer has room for.
    void feed()
    {
        while (const u32 room = m_feed->room())
        {
            if (m_at == m_loop)
            {
                m_at = m_silence = 0;
                m_samples = {};
                m_lasts = m_track.rewind();
            }
            if (!m_silence && m_samples.empty())
            {
                m_lasts = m_lasts && m_track.next() == Platform::VideoStep::Next && m_track.rate() == m_rate &&
                    m_track.channels() == m_channels;
                if (m_lasts)
                    take();
                else
                    m_silence = m_loop - m_at;
                continue;
            }
            const s64 ready = m_silence ? m_silence : s64(m_samples.size() / m_channels);
            const u32 frames = u32(std::min({ s64(room), m_loop - m_at, ready }));
            m_feed->put(m_silence ? nullptr : m_samples.data(), frames);
            if (m_silence)
                m_silence -= frames;
            else
                m_samples = m_samples.subspan(size_t(frames) * m_channels);
            m_at += frames;
        }
    }
};

// A video decoded on a thread of its own a few frames ahead of the clock; at its end it starts over. One that is heard
// goes by its sound.
class VideoSource final : public CDaMediaSource
{
public:
    enum class Use : u8
    {
        Texture,
        SilentFilm,
        Film,
    };

private:
    struct Frame
    {
        double time{}; // seconds from the start of the playback, across loops
        xr_vector<u32> pixels;
    };

    static constexpr size_t QUEUE = 3;
    static constexpr auto FEEDING = std::chrono::milliseconds(100); // the mixer takes the sound without a word
    static constexpr double FAR_BEHIND = .25;                       // seconds

    const xr_string m_path;
    const Use m_use;
    std::thread m_thread;

    // Under the lock.
    std::mutex m_lock;
    std::condition_variable m_wake;
    std::deque<Frame> m_queue;
    xr_vector<xr_vector<u32>> m_free;
    u32 m_frame_width{}, m_frame_height{};
    std::shared_ptr<SoundFeed> m_feed;
    bool m_opened{}, m_failed{}, m_stop{};

    xr_vector<u32> m_shown;
    u32 m_start{};

    // The thread's: when the loop begins, the last frame in it, and how long one is shown, in seconds.
    double m_loop{}, m_last{ -1. }, m_step{ .033 };

    void decode(const Platform::FileBytes& file)
    {
        // A loading keeps every core busy.
        if (m_use != Use::Texture)
            Platform::set_thread_priority(Platform::ThreadPriority::above_normal);
        Platform::VideoPicture picture;
        const bool opened =
            picture.open(file) && picture.width() <= VideoTexels::LARGEST && picture.height() <= VideoTexels::LARGEST;
        {
            std::lock_guard guard(m_lock);
            m_opened = true;
            m_failed = !opened;
            if (opened)
            {
                m_frame_width = picture.width();
                m_frame_height = picture.height();
            }
        }
        m_wake.notify_all();
        if (!opened)
        {
            Msg("! [media] %s: the system cannot play this video (its codec may be missing)", m_path.c_str());
            return;
        }

        // The sound begins when there is a picture to it.
        std::optional<FilmSound> sound;
        bool goes = next(picture, nullptr);
        if (goes && m_use == Use::Film)
        {
            sound.emplace();
            if (std::shared_ptr<SoundFeed> feed = sound->open(file, picture.length()))
            {
                std::lock_guard guard(m_lock);
                m_feed = std::move(feed);
            }
            else
                sound.reset();
        }
        while (goes)
        {
            if (sound)
                sound->feed();
            {
                std::unique_lock guard(m_lock);
                const auto ready = [this] { return m_stop || m_queue.size() < QUEUE; };
                if (!sound)
                    m_wake.wait(guard, ready);
                else if (!m_wake.wait_for(guard, FEEDING, ready))
                    continue;
                if (m_stop)
                    return;
            }
            goes = next(picture, sound ? &*sound : nullptr);
        }
        Msg("! [media] %s: the video stopped playing", m_path.c_str());
    }

    // One more frame; false when there is none.
    bool next(Platform::VideoPicture& picture, const FilmSound* sound)
    {
        Platform::VideoStep step = picture.next();
        if (step == Platform::VideoStep::End)
        {
            // A single picture is shown for good, unless there is something to hear with it.
            if (m_last < 0. || (!sound && m_last <= 0.) || !picture.rewind())
                return false;
            m_loop += sound ? picture.length() : m_last + m_step;
            m_last = -1.;
            step = picture.next();
        }
        // Whoever shows it has a texture of the size it began with.
        if (step != Platform::VideoStep::Next || picture.width() != m_frame_width || picture.height() != m_frame_height)
            return false;
        const double time = std::max(picture.time(), 0.);
        if (time > m_last && m_last >= 0.)
            m_step = std::clamp(time - m_last, .001, .2);
        m_last = time;

        Frame frame{ m_loop + time };
        {
            std::lock_guard guard(m_lock);
            if (!m_free.empty())
            {
                frame.pixels = std::move(m_free.back());
                m_free.pop_back();
            }
        }
        frame.pixels.resize(size_t(m_frame_width) * m_frame_height);
        if (!picture.copy(frame.pixels.data()))
            return false;
        std::lock_guard guard(m_lock);
        m_queue.push_back(std::move(frame));
        return true;
    }

public:
    VideoSource(pcstr fn, Use use) : m_path(fn), m_use(use) {}

    ~VideoSource() override
    {
        {
            std::lock_guard guard(m_lock);
            m_stop = true;
        }
        m_wake.notify_all();
        if (m_thread.joinable())
            m_thread.join();
    }

    bool Start()
    {
        IReader* file = FS.r_open(m_path.c_str());
        if (!file)
        {
            Msg("! [media] %s: the video cannot be read", m_path.c_str());
            return false;
        }
        const auto* data = static_cast<const u8*>(file->pointer());
        Platform::FileBytes bytes{ { data, size_t(file->length()) },
            { data, [file](const u8*) mutable { FS.r_close(file); } } };
        m_thread = Threading::RunThread("Video", [this, bytes = std::move(bytes)] { decode(bytes); });
        return true;
    }

    // Until its size is known: black until the first frame. False when it cannot be played.
    bool Wait()
    {
        std::unique_lock guard(m_lock);
        m_wake.wait(guard, [this] { return m_opened; });
        if (m_failed)
            return false;
        m_shown.assign(size_t(m_frame_width) * m_frame_height, 0xff000000);
        show();
        return true;
    }

    bool Update(u32 time) override
    {
        std::lock_guard guard(m_lock);
        if (!m_started)
        {
            if (m_queue.empty())
                return false;
            m_started = true;
            m_start = time - u32(m_queue.front().time * 1000.);
        }
        const double clock = m_feed ? m_feed->heard() : double(time - m_start) * .001;
        double shown = -1.;
        while (!m_queue.empty() && m_queue.front().time <= clock)
        {
            if (!m_shown.empty())
                m_free.push_back(std::move(m_shown));
            shown = m_queue.front().time;
            m_shown = std::move(m_queue.front().pixels);
            m_queue.pop_front();
        }
        if (shown < 0.)
            return false;
        // A texture nobody drew for a while finds its decoder waiting far behind the clock: the video
        // goes on from there instead of racing to catch up.
        if (clock - shown > FAR_BEHIND)
            m_start = time - u32(shown * 1000.);
        m_wake.notify_all();
        show();
        return true;
    }

private:
    void show()
    {
        m_width = m_frame_width;
        m_height = m_frame_height;
        m_pixels = reinterpret_cast<const u8*>(m_shown.data());
    }
};
} // namespace

CDaMediaSource* CDaMediaSource::Open(DaMediaKind kind, pcstr fn)
{
    if (kind == DaMediaKind::Picture)
    {
        auto* picture = xr_new<PictureSource>(fn);
        if (picture->Open())
            return picture;
        xr_delete(picture);
        Msg("! [media] picture %s: nothing published under it", fn);
    }
    else if (kind == DaMediaKind::Gif)
    {
        auto* gif = xr_new<GifSource>();
        if (gif->Open(fn))
            return gif;
        xr_delete(gif);
        Msg("! [media] %s: not a GIF the game can play", fn);
    }
    else if (kind == DaMediaKind::Video)
    {
        auto* video = xr_new<VideoSource>(fn, VideoSource::Use::Texture);
        if (video->Start() && video->Wait())
            return video;
        xr_delete(video);
    }
    return nullptr;
}

CDaMediaSource* CDaMediaSource::OpenFilm(pcstr fn, bool silent)
{
    auto* film = xr_new<VideoSource>(fn, silent ? VideoSource::Use::SilentFilm : VideoSource::Use::Film);
    if (film->Start())
        return film;
    xr_delete(film);
    return nullptr;
}
