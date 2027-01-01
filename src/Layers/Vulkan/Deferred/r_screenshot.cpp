#include "stdafx.h"

#include "Layers/Vulkan/Image/gvk_image.h"
#include "Layers/Vulkan/Render/UIRender.h"
#include "xrCore/Platform/File.h"
#include "xrCore/Platform/System.h"
#include "xrCore/Tuning.h"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrPhoto/Look.h"

#include <array>
#include <condition_variable>
#include <deque>
#include <mutex>

namespace xray::render
{
namespace
{
namespace img = gvk::image;

// The image library's formats are the numbers of gvk::Format.
img::Format to_image_format(gvk::Format format) { return static_cast<img::Format>(static_cast<u32>(format)); }

enum class PictureKind : u8
{
    Thumbnail, // of a save, reduced already (CRenderTarget::phase_save_picture): DDS, BC1 with mips
    Photo,     // JPEG
    Footage,   // JPEG for an editor of films: near-lossless, full chroma
    Lossless,  // TGA
    Square,    // a tile of a level's map or of a cube map: TGA, as wide as it is high
};

struct JpegLook
{
    float quality{};

    void Read(const Tuning::Section& in) { in(quality, "quality", 0.f, 1.f); }
};
const Tuning::Table<JpegLook> g_footage{"engine_footage"};
const Tuning::Table<JpegLook> g_screenshot{"engine_screenshot"};

img::Result encode(const img::ImageView& picture, PictureKind kind, std::vector<u8>& file)
{
    switch (kind)
    {
    case PictureKind::Thumbnail:
    {
        // The whole screen shows it, and a row of a list a sixth of its width: the levels down to that go with it.
        constexpr u32 levels = 4;
        std::array<img::Image, levels> blocks;
        std::vector<img::ImageView> views;
        for (u32 level = 0; level < levels; ++level)
        {
            img::Image smaller;
            if (level)
            {
                if (const img::Result resized = img::resize_box(picture, picture.width >> level, picture.height >> level, smaller); !resized)
                    return resized;
            }
            if (const img::Result compressed = img::compress_bc1(level ? smaller.view() : picture, blocks[level]); !compressed)
                return compressed;
            views.push_back(blocks[level].view());
        }
        const img::DdsWriteInfo info{
            .format = views[0].format, .width = picture.width, .height = picture.height, .mip_count = levels};
        return img::write_dds(info, views, img::DdsHeaderStyle::LegacyOnly, file);
    }
    case PictureKind::Photo: return img::write_jpeg(picture, { g_screenshot->quality, false }, file);
    case PictureKind::Footage: return img::write_jpeg(picture, { g_footage->quality, true }, file);
    case PictureKind::Lossless: return img::write_tga(picture, file);
    case PictureKind::Square:
    {
        img::Image square;
        if (const img::Result resized = img::resize_box(picture, picture.height, picture.height, square); !resized)
            return resized;
        return img::write_tga(square.view(), file);
    }
    }
    NODEFAULT;
}

// A file whole or not at all; the picture of a save outlives a power cut like the save itself.
void write_file(const std::string& path, PictureKind kind, const std::vector<u8>& bytes)
{
    const bool durable = kind == PictureKind::Thumbnail;
    if (const std::error_code error = Platform::replace_file(path.c_str(), Platform::bytes_of(bytes), durable))
        Msg("! '%s' is not written: %s", path.c_str(), Platform::error_text(error.value()).c_str());
}

struct Capture : Noncopyable
{
    ~Capture()
    {
        _RELEASE(copied);
        _RELEASE(staging);
    }

    gvk::Texture2D* staging{};
    gvk::Query* copied{};
    img::ImageView picture; // into the mapped staging texture, once the GPU has copied
    Ivector2 corner{0, 0}; // of the piece of the texture that is the picture
    std::string path;
    PictureKind kind{};
};

// Pictures on their way to the disk. The GPU copies one between two frames, a job encodes it straight out of the mapped
// copy: the thread that draws touches no pixel and waits for neither. Only a recording makes it wait, once there
// are too many pictures on their way (Limit): it may lose no frame.
class ScreenshotQueue final : Noncopyable
{
public:
    ScreenshotQueue() = default;
    ~ScreenshotQueue() { Limit(0); }

    // So many are encoded at once.
    void SetEncoders(size_t count)
    {
        std::lock_guard lock(m_mutex);
        m_encoders = count;
        Send();
    }

    // The picture as it is now; its middle alone when its width to its height is given.
    bool Take(gvk::Resource* source, PictureKind kind, pcstr path, float aspect = 0.f)
    {
        gvk::Texture2D* texture = source->AsTexture2D();
        if (!texture)
            return false;

        gvk::Texture2DDesc desc;
        texture->GetDesc(&desc);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Usage = gvk::USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = gvk::CPU_ACCESS_READ;
        desc.MiscFlags = 0;

        auto capture = std::make_unique<Capture>();
        capture->picture.format = to_image_format(desc.Format);
        capture->picture.width = desc.Width;
        capture->picture.height = desc.Height;
        if (aspect > 0.f)
        {
            const u32 width = std::min(desc.Width, u32(std::lround(float(desc.Height) * aspect)));
            const u32 height = std::min(desc.Height, u32(std::lround(float(desc.Width) / aspect)));
            capture->corner = {int(desc.Width - width) / 2, int(desc.Height - height) / 2};
            capture->picture.width = width;
            capture->picture.height = height;
        }
        capture->path = path;
        capture->kind = kind;

        const gvk::QueryDesc event{ gvk::QUERY_EVENT, 0 };
        if (gvk::Failed(HW.pDevice->CreateTexture2D(&desc, nullptr, &capture->staging)) ||
            gvk::Failed(HW.pDevice->CreateQuery(&event, &capture->copied)))
            return false;

        gvk::Context* context = HW.get_context(CHW::IMM_CTX_ID);
        context->CopyResource(capture->staging, texture);
        context->End(capture->copied);
        m_copying.emplace_back(std::move(capture));
        return true;
    }

    // Every frame: what the GPU has copied is encoded, what is written is let go.
    void Update()
    {
        gvk::Context* context = HW.get_context(CHW::IMM_CTX_ID);
        while (!m_copying.empty() &&
            context->GetData(m_copying.front()->copied, nullptr, 0, gvk::ASYNC_GETDATA_DONOTFLUSH) != gvk::Result::NotReady)
            HandOver(context);

        xr_vector<std::unique_ptr<Capture>> written;
        std::lock_guard lock(m_mutex);
        written.swap(m_written);
    }

    // Waits until no more than so many pictures are on their way.
    void Limit(size_t most)
    {
        if (m_copying.size() > most)
        {
            gvk::Context* context = HW.get_context(CHW::IMM_CTX_ID);
            context->Flush();
            while (m_copying.size() > most)
                HandOver(context);
        }
        const size_t with_encoders = most - m_copying.size();
        std::unique_lock lock(m_mutex);
        m_done.wait(lock, [&] { return m_copied.size() + m_encoding <= with_encoders; });
    }

private:
    void HandOver(gvk::Context* context)
    {
        std::unique_ptr<Capture> capture = std::move(m_copying.front());
        m_copying.pop_front();

        gvk::MappedSubresource mapped;
        if (gvk::Failed(context->Map(capture->staging, 0, gvk::MAP_READ, 0, &mapped)))
        {
            Msg("! '%s' is not written: the picture cannot be read back", capture->path.c_str());
            return;
        }
        capture->picture.row_pitch = mapped.RowPitch;
        capture->picture.pixels = static_cast<const u8*>(mapped.pData) + size_t(capture->corner.y) * mapped.RowPitch +
            size_t(capture->corner.x) * img::bits_per_pixel(capture->picture.format) / 8;
        std::lock_guard lock(m_mutex);
        m_copied.emplace_back(std::move(capture));
        Send();
    }

    // The lock is held.
    void Send()
    {
        for (; !m_copied.empty() && m_encoding < m_encoders; ++m_encoding)
        {
            TaskScheduler->AddJob(JobPriority::High, "screenshot",
                [this, capture = std::move(m_copied.front())]() mutable { Encode(std::move(capture)); });
            m_copied.pop_front();
        }
    }

    void Encode(std::unique_ptr<Capture> capture)
    {
        std::vector<u8> file;
        if (const img::Result encoded = encode(capture->picture, capture->kind, file); !encoded)
            Msg("! '%s' is not written: %s", capture->path.c_str(), encoded.reason);
        else
            write_file(capture->path, capture->kind, file);

        std::lock_guard lock(m_mutex);
        --m_encoding;
        // The device's objects are released by the thread that draws.
        m_written.emplace_back(std::move(capture));
        Send();
        m_done.notify_all();
    }

    std::deque<std::unique_ptr<Capture>> m_copying; // the GPU has the copy to make; the drawing thread's alone

    std::mutex m_mutex; // over what follows
    std::condition_variable m_done;
    std::deque<std::unique_ptr<Capture>> m_copied;
    xr_vector<std::unique_ptr<Capture>> m_written;
    size_t m_encoding{};
    size_t m_encoders{ 1 };
};

std::unique_ptr<ScreenshotQueue> s_screenshots;

ScreenshotQueue& screenshots()
{
    if (!s_screenshots)
        s_screenshots = std::make_unique<ScreenshotQueue>();
    return *s_screenshots;
}
}

void CRender::Screenshot(ScreenshotMode mode /*= SM_NORMAL*/, pcstr name /*= nullptr*/)
{
    UIRenderImpl.Flush();

    const auto take = [](gvk::Resource* picture, PictureKind kind, pcstr path) {
        if (!screenshots().Take(picture, kind, path))
            Msg("! '%s' is not written: the picture cannot be copied", path);
    };
    if (mode == SM_FOR_GAMESAVE)
    {
        VERIFY(name);
        take(frame_target()->phase_save_picture(), PictureKind::Thumbnail, name);
        return;
    }

    gvk::Resource* const frame = frame_target()->sdr_picture()->pSurface;
    string_path file, path;
    switch (mode)
    {
    case SM_NORMAL:
    {
        string64 stamp;
        timestamp(stamp);
        const pcstr place = g_pWorld ? g_pWorld->name().c_str() : "mainmenu";
        xr_sprintf(file, "ss_%s_%s_(%s).jpg", Core.UserName, stamp, place);
        take(frame, PictureKind::Photo, FS.update_path(path, "$screenshots$", file));
        if (strstr(Core.Params, "-ss_tga"))
        {
            xr_sprintf(file, "ssq_%s_%s_(%s).tga", Core.UserName, stamp, place);
            take(frame, PictureKind::Lossless, FS.update_path(path, "$screenshots$", file));
        }
        break;
    }
    case SM_PHOTO:
        VERIFY(name);
        if (!screenshots().Take(frame, PictureKind::Footage, FS.update_path(path, "$screenshots$", name), photo::g_look.aspect))
            Msg("! '%s' is not written: the picture cannot be copied", path);
        break;
    case SM_FOR_LEVELMAP:
    case SM_FOR_CUBEMAP:
        VERIFY(name);
        strconcat(file, name, ".tga");
        take(frame, PictureKind::Square, FS.update_path(path, "$screenshots$", file));
        break;
    default: break;
    }
}

void CRender::ProcessScreenshots()
{
    if (s_screenshots)
        s_screenshots->Update();
}

// ---- Frame-sequence video capture (r__capture <seconds> <fps>). ----------------------------
// Dev tool for analysing MOTION (wind, water flow, trampling) that single screenshots cannot
// show. Rides the queue of the screenshots, and frames are paced on GAME time so the sequence is a valid
// timeline even when disk writes momentarily slow the renderer.
extern float ps_r__capture_stop_at;
extern float ps_r__capture_fps;
extern u32 ps_r__capture_cine_frames;

// The capture's clock: game time, and real time while the game stands paused under a menu, so a menu
// records too.
float video_capture_clock()
{
    static float paused = 0.f;
    static u32 counted = 0;
    if (Device.Paused() && counted != Device.dwFrame)
    {
        paused += Device.fTimeDeltaUnscaled;
        counted = Device.dwFrame;
    }
    return Device.fTimeGlobal + paused;
}

void CRender::VideoCaptureTick()
{
    static string_path captureDir{};
    static float nextFrameTime{};
    static u32 frameIndex{};
    static bool filming{}; // the recording under way is a film: the clock and the encoders are its own

    if (ps_r__capture_stop_at <= 0.f)
        return;

    // Cine: every frame is a video frame on the frame clock (g_frame_clock_dt) until the count is met.
    const bool cine = ps_r__capture_cine_frames > 0;
    const bool replaced = captureDir[0] && cine != filming; // by a recording of the other kind
    if (replaced || (cine ? frameIndex >= ps_r__capture_cine_frames : video_capture_clock() >= ps_r__capture_stop_at))
    {
        if (filming)
        {
            screenshots().Limit(0);
            screenshots().SetEncoders(1);
            g_frame_clock_dt = 0.f;
            filming = false;
        }
        Msg("* [capture] finished: %u frame(s) -> %s", frameIndex, captureDir);
        captureDir[0] = 0;
        frameIndex = 0;
        if (!replaced)
        {
            ps_r__capture_stop_at = 0.f;
            ps_r__capture_cine_frames = 0;
            return;
        }
    }

    if (!captureDir[0])
    {
        string64 stamp;
        timestamp(stamp);
        string_path relative;
        xr_sprintf(relative, "capture_%s" DELIMITER, stamp);
        FS.update_path(captureDir, "$screenshots$", relative);
        VerifyPath(captureDir);
        nextFrameTime = video_capture_clock();
        frameIndex = 0;
        Msg("* [capture] recording to %s", captureDir);
        filming = cine;
        if (cine)
            screenshots().SetEncoders(std::clamp<size_t>(TaskScheduler->GetWorkersCount() / 2, 2, 8));
    }

    if (cine)
        g_frame_clock_dt = 1.f / ps_r__capture_fps;
    else
    {
        if (video_capture_clock() < nextFrameTime)
            return;
        nextFrameTime += 1.f / std::max(ps_r__capture_fps, 1.f);
        // If rendering falls behind the requested rate, resync instead of accumulating debt -
        // a burst of back-to-back frames would break the fixed-interval timeline.
        if (nextFrameTime < video_capture_clock())
            nextFrameTime = video_capture_clock();
    }

    gvk::Resource* const source = frame_target()->sdr_picture()->pSurface;
    string_path frameName;
    xr_sprintf(frameName, "%sframe_%05u.jpg", captureDir, frameIndex);
    if (screenshots().Take(source, cine ? PictureKind::Footage : PictureKind::Photo, frameName))
        ++frameIndex;
    screenshots().Limit(16);
}

void flush_screenshots() { s_screenshots.reset(); }
} // namespace xray::render
