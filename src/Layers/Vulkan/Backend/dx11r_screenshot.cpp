#include "stdafx.h"

//#include "xr_effgamma.h"

#include "xrCore/Media/Image.hpp"
#include "xrEngine/xrImage_Resampler.h"

#include "Layers/Vulkan/Image/gvk_image.h"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace xray::render::RENDER_NAMESPACE
{
#define GAMESAVE_SIZE 128

namespace
{
namespace img = gvk::image;

// The image library's formats are the numbers of gvk::Format.
inline img::Format to_image_format(gvk::Format format) { return static_cast<img::Format>(static_cast<u32>(format)); }

// JPEG of a picture of any colour format. The encoder takes 8-bit colour; WIC converted any other format itself, a
// float one from linear light, so a float picture goes to sRGB and the rest keep their values.
img::Result encode_jpeg(const img::Image& image, const img::JpegOptions& options, std::vector<u8>& out)
{
    const img::Result direct = img::write_jpeg(image.view(), options, out);
    if (direct.status != img::Status::Unsupported)
        return direct;
    const bool floating = image.format == img::Format::R16G16B16A16_Float ||
        image.format == img::Format::R32G32B32A32_Float || image.format == img::Format::R11G11B10_Float;
    img::Image converted;
    if (const img::Result result = img::convert_image(image.view(),
            floating ? img::Format::R8G8B8A8_Unorm_Srgb : img::Format::R8G8B8A8_Unorm, converted);
        !result)
        return result;
    return img::write_jpeg(converted.view(), options, out);
}

// The top level of a 2D texture read back at once (a multisampled one is resolved first).
bool read_back_texture(gvk::Texture2D* sourceTexture, img::Image& out)
{
    gvk::Texture2DDesc sourceDescription;
    sourceTexture->GetDesc(&sourceDescription);
    gvk::Texture2DDesc stagingDescription = sourceDescription;
    stagingDescription.MipLevels = 1;
    stagingDescription.ArraySize = 1;
    stagingDescription.SampleDesc.Count = 1;
    stagingDescription.SampleDesc.Quality = 0;
    stagingDescription.Usage = gvk::USAGE_STAGING;
    stagingDescription.BindFlags = 0;
    stagingDescription.CPUAccessFlags = gvk::CPU_ACCESS_READ;
    stagingDescription.MiscFlags = 0;

    gvk::Texture2D* staging = nullptr;
    gvk::Texture2D* resolved = nullptr;
    HRESULT result = HW.pDevice->CreateTexture2D(&stagingDescription, nullptr, &staging);
    if (SUCCEEDED(result) && sourceDescription.SampleDesc.Count > 1)
    {
        gvk::Texture2DDesc resolvedDescription = stagingDescription;
        resolvedDescription.Usage = gvk::USAGE_DEFAULT;
        resolvedDescription.CPUAccessFlags = 0;
        result = HW.pDevice->CreateTexture2D(&resolvedDescription, nullptr, &resolved);
    }

    bool copied = false;
    if (SUCCEEDED(result))
    {
        gvk::Context* context = HW.get_context(CHW::IMM_CTX_ID);
        if (resolved)
        {
            context->ResolveSubresource(resolved, 0, sourceTexture, 0, sourceDescription.Format);
            context->CopyResource(staging, resolved);
        }
        else
            context->CopyResource(staging, sourceTexture);

        gvk::MappedSubresource mapped;
        if (SUCCEEDED(context->Map(staging, 0, gvk::MAP_READ, 0, &mapped)))
        {
            const img::ImageView view{ to_image_format(sourceDescription.Format), sourceDescription.Width,
                sourceDescription.Height, mapped.RowPitch, static_cast<const u8*>(mapped.pData) };
            copied = img::copy_image(view, out).ok();
            context->Unmap(staging, 0);
        }
    }

    _RELEASE(resolved);
    _RELEASE(staging);
    return copied;
}

struct GamesaveScreenshotJob
{
    img::Image image;
    std::string name;
    u64 id{};
    // Video-capture frames reuse the same async pipeline but save a full-size JPEG to an
    // absolute path instead of the 128px BC1 gamesave thumbnail.
    bool videoFrame{};
    // A cine frame: near-lossless JPEG (quality 0.96, no chroma subsampling) for editing.
    bool cine{};
};

struct GamesaveGpuCapture
{
    ~GamesaveGpuCapture()
    {
        _RELEASE(ready);
        _RELEASE(staging);
    }

    gvk::Texture2D* staging{};
    gvk::Query* ready{};
    std::string name;
    gvk::Format format{gvk::FORMAT_UNKNOWN};
    u32 width{};
    u32 height{};
    bool videoFrame{};
    bool cine{};
};

class GamesaveScreenshotQueue
{
public:
    GamesaveScreenshotQueue() : worker(&GamesaveScreenshotQueue::run, this) {}

    ~GamesaveScreenshotQueue()
    {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        condition.notify_all();
        worker.join();
        for (std::thread& extra : extraWorkers)
            extra.join();
    }

    void enqueue(img::Image&& image, pcstr name, bool videoFrame = false, bool cine = false)
    {
        {
            std::lock_guard lock(mutex);
            jobs.push_back({std::move(image), name, nextId++, videoFrame, cine});
        }
        condition.notify_one();
    }

    // A cine capture encodes on several threads; the frame waits while too many frames are queued.
    void ensure_workers(size_t count)
    {
        while (extraWorkers.size() + 1 < count)
            extraWorkers.emplace_back(&GamesaveScreenshotQueue::run, this);
    }

    void wait_backlog(size_t most)
    {
        std::unique_lock lock(mutex);
        drained.wait(lock, [&] { return jobs.size() + encoding <= most; });
    }

    bool enqueue_gpu_capture(gvk::Resource* source, pcstr name, bool videoFrame = false, bool cine = false)
    {
        gvk::Texture2D* sourceTexture = nullptr;
        if (FAILED(source->QueryInterface(__uuidof(gvk::Texture2D), reinterpret_cast<void**>(&sourceTexture))))
            return false;

        gvk::Texture2DDesc sourceDescription;
        sourceTexture->GetDesc(&sourceDescription);

        auto capture = std::make_unique<GamesaveGpuCapture>();
        capture->name = name;
        capture->format = sourceDescription.Format;
        capture->width = sourceDescription.Width;
        capture->height = sourceDescription.Height;
        capture->videoFrame = videoFrame;
        capture->cine = cine;

        gvk::Texture2DDesc stagingDescription = sourceDescription;
        stagingDescription.MipLevels = 1;
        stagingDescription.ArraySize = 1;
        stagingDescription.SampleDesc.Count = 1;
        stagingDescription.SampleDesc.Quality = 0;
        stagingDescription.Usage = gvk::USAGE_STAGING;
        stagingDescription.BindFlags = 0;
        stagingDescription.CPUAccessFlags = gvk::CPU_ACCESS_READ;
        stagingDescription.MiscFlags = 0;

        HRESULT result = HW.pDevice->CreateTexture2D(&stagingDescription, nullptr, &capture->staging);
        gvk::Texture2D* resolvedTexture = nullptr;
        if (SUCCEEDED(result) && sourceDescription.SampleDesc.Count > 1)
        {
            gvk::Texture2DDesc resolvedDescription = stagingDescription;
            resolvedDescription.Usage = gvk::USAGE_DEFAULT;
            resolvedDescription.CPUAccessFlags = 0;
            result = HW.pDevice->CreateTexture2D(&resolvedDescription, nullptr, &resolvedTexture);
        }

        gvk::QueryDesc queryDescription{gvk::QUERY_EVENT, 0};
        if (SUCCEEDED(result))
            result = HW.pDevice->CreateQuery(&queryDescription, &capture->ready);

        gvk::Context* context = HW.get_context(CHW::IMM_CTX_ID);
        if (SUCCEEDED(result))
        {
            if (resolvedTexture)
            {
                context->ResolveSubresource(resolvedTexture, 0, sourceTexture, 0, sourceDescription.Format);
                context->CopyResource(capture->staging, resolvedTexture);
            }
            else
                context->CopyResource(capture->staging, sourceTexture);

            // The event completes only after the staging copy reaches the GPU command stream.
            context->End(capture->ready);
            gpuCaptures.emplace_back(std::move(capture));
        }

        _RELEASE(resolvedTexture);
        _RELEASE(sourceTexture);
        return SUCCEEDED(result);
    }

    void process_gpu_captures()
    {
        if (gpuCaptures.empty())
            return;

        gvk::Context* context = HW.get_context(CHW::IMM_CTX_ID);
        GamesaveGpuCapture& capture = *gpuCaptures.front();
        const HRESULT state =
            context->GetData(capture.ready, nullptr, 0, gvk::ASYNC_GETDATA_DONOTFLUSH);
        if (state == S_FALSE)
            return;
        if (FAILED(state))
        {
            gpuCaptures.pop_front();
            return;
        }

        complete_front_gpu_capture(context);
    }

    void flush_gpu_captures()
    {
        if (gpuCaptures.empty())
            return;

        gvk::Context* context = HW.get_context(CHW::IMM_CTX_ID);
        context->Flush();
        while (!gpuCaptures.empty())
            complete_front_gpu_capture(context);
    }

private:
    void complete_front_gpu_capture(gvk::Context* context)
    {
        GamesaveGpuCapture& capture = *gpuCaptures.front();

        gvk::MappedSubresource mapped;
        if (FAILED(context->Map(capture.staging, 0, gvk::MAP_READ, 0, &mapped)))
        {
            gpuCaptures.pop_front();
            return;
        }

        img::Image image;
        const img::ImageView view{ to_image_format(capture.format), capture.width, capture.height, mapped.RowPitch,
            static_cast<const u8*>(mapped.pData) };
        const bool copied = img::copy_image(view, image).ok();
        context->Unmap(capture.staging, 0);

        if (copied)
            enqueue(std::move(image), capture.name.c_str(), capture.videoFrame, capture.cine);
        gpuCaptures.pop_front();
    }

    static bool write_file(pcstr name, const void* data, size_t size)
    {
        const HANDLE file = CreateFileA(name, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;

        const auto* cursor = static_cast<const u8*>(data);
        size_t remaining = size;
        bool succeeded = true;
        while (remaining)
        {
            const DWORD blockSize =
                static_cast<DWORD>(std::min<size_t>(remaining, std::numeric_limits<DWORD>::max()));
            DWORD written = 0;
            if (!WriteFile(file, cursor, blockSize, &written, nullptr) || written != blockSize)
            {
                succeeded = false;
                break;
            }
            cursor += written;
            remaining -= written;
        }

        succeeded = succeeded && FlushFileBuffers(file) != FALSE;
        CloseHandle(file);
        return succeeded;
    }

    static void execute(GamesaveScreenshotJob&& job)
    {
        if (job.videoFrame)
        {
            // Full-size JPEG straight to the absolute path prepared by the capture tick.
            // A cine frame: quality 0.96 with full chroma; the rest at the encoder's defaults.
            const img::JpegOptions options = job.cine ? img::JpegOptions{ 0.96f, true } : img::JpegOptions{};
            std::vector<u8> saved;
            if (encode_jpeg(job.image, options, saved))
                write_file(job.name.c_str(), saved.data(), saved.size());
            return;
        }

        img::Image resized;
        if (!img::resize_box(job.image.view(), GAMESAVE_SIZE, GAMESAVE_SIZE, resized))
            return;

        img::Image compressed;
        if (!img::compress_bc1(resized.view(), compressed))
            return;

        const img::DdsWriteInfo info{ compressed.format, img::Dimension::Tex2D, compressed.width, compressed.height };
        std::vector<u8> saved;
        if (!img::write_dds(info, { compressed.view() }, img::DdsHeaderStyle::LegacyOnly, saved))
            return;

        const std::string temporaryName =
            job.name + "." + std::to_string(GetCurrentProcessId()) + "." + std::to_string(job.id) + ".tmp";
        if (!write_file(temporaryName.c_str(), saved.data(), saved.size()) ||
            !MoveFileExA(temporaryName.c_str(), job.name.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            DeleteFileA(temporaryName.c_str());
        }
    }

    void run()
    {
        for (;;)
        {
            GamesaveScreenshotJob job;
            {
                std::unique_lock lock(mutex);
                condition.wait(lock, [this] { return stopping || !jobs.empty(); });
                if (jobs.empty())
                    break;
                job = std::move(jobs.front());
                jobs.pop_front();
                ++encoding;
            }
            execute(std::move(job));
            {
                std::lock_guard lock(mutex);
                --encoding;
            }
            drained.notify_all();
        }
    }

    std::mutex mutex;
    std::condition_variable condition;
    std::condition_variable drained;
    std::deque<GamesaveScreenshotJob> jobs;
    std::deque<std::unique_ptr<GamesaveGpuCapture>> gpuCaptures;
    size_t encoding{};
    std::thread worker;
    xr_vector<std::thread> extraWorkers;
    u64 nextId{};
    bool stopping{};
};

std::unique_ptr<GamesaveScreenshotQueue> gamesaveScreenshotQueue;

GamesaveScreenshotQueue& gamesave_screenshot_queue()
{
    if (!gamesaveScreenshotQueue)
        gamesaveScreenshotQueue = std::make_unique<GamesaveScreenshotQueue>();
    return *gamesaveScreenshotQueue;
}
}

void CRender::Screenshot(ScreenshotMode mode /*= SM_NORMAL*/, pcstr name /*= nullptr*/)
{
    gvk::Resource* pSrcTexture;
    Target->get_base_rt()->GetResource(&pSrcTexture);

    if (!pSrcTexture)
    {
        Log("! Failed to make a screenshot: couldn't obtain base RT resource");
        return;
    }

    if (mode == IRender::SM_FOR_GAMESAVE)
    {
        VERIFY(name);
        if (!gamesave_screenshot_queue().enqueue_gpu_capture(pSrcTexture, name))
            Log("! Failed to queue the gamesave screenshot");
        _RELEASE(pSrcTexture);
        return;
    }

    // Load source texture
    img::Image image;
    if (!read_back_texture(Target->rt_Base[HW.CurrentBackBuffer]->pSurface, image))
    {
        Log("! Failed to make a screenshot: couldn't capture texture");
        _RELEASE(pSrcTexture);
        return;
    }

    // Save
    switch (mode)
    {
    case IRender::SM_FOR_GAMESAVE:
        break;
    case IRender::SM_NORMAL:
    {
        string64 t_stemp;
        string_path buf;
        xr_sprintf(buf, "ss_%s_%s_(%s).jpg", Core.UserName, timestamp(t_stemp), g_pGameLevel ? g_pGameLevel->name().c_str() : "mainmenu");

        std::vector<u8> saved;
        const img::Result encoded = encode_jpeg(image, img::JpegOptions{}, saved);
        if (encoded)
        {
            if (IWriter* fs = FS.w_open("$screenshots$", buf))
            {
                fs->w(saved.data(), saved.size());
                FS.w_close(fs);
            }
            else
                Msg("! Failed to make a screenshot: couldn't open %s", buf);
        }
        else
            Msg("! Failed to make a screenshot: JPEG encoding of format %u failed (%s)", u32(image.format),
                encoded.reason);

        // hq
        if (strstr(Core.Params, "-ss_tga"))
        {
            xr_sprintf(buf, "ssq_%s_%s_(%s).tga", Core.UserName, timestamp(t_stemp), g_pGameLevel ? g_pGameLevel->name().c_str() : "mainmenu");

            if (!img::write_tga(image.view(), saved))
                goto _end_;

            if (IWriter* fs = FS.w_open("$screenshots$", buf))
            {
                fs->w(saved.data(), saved.size());
                FS.w_close(fs);
            }
        }
        break;
    }
    case IRender::SM_FOR_LEVELMAP:
    case IRender::SM_FOR_CUBEMAP:
    {
        string_path buf;
        VERIFY(name);
        strconcat(sizeof(buf), buf, name, ".tga");

        gvk::Texture2D* pTex = Target->t_ss_async;
        HW.get_context(CHW::IMM_CTX_ID)->CopyResource(pTex, pSrcTexture);

        gvk::MappedSubresource MappedData;
        if (FAILED(HW.get_context(CHW::IMM_CTX_ID)->Map(pTex, 0, gvk::MAP_READ, 0, &MappedData)))
        {
            Log("! Failed to make a screenshot: couldn't map the capture texture");
            goto _end_;
        }
        // Mapped rows are RowPitch apart (a Direct3D 12 readback aligns them to 256 bytes): repack them
        // tightly for the resampler. Swap r and b, but don't kill alpha
        u32* pixels = (u32*)xr_malloc(Device.dwWidth * Device.dwHeight * 4);
        for (u32 y = 0; y < Device.dwHeight; ++y)
        {
            const u32* source = (const u32*)((const u8*)MappedData.pData + size_t(y) * MappedData.RowPitch);
            u32* target = pixels + size_t(y) * Device.dwWidth;
            for (u32 x = 0; x < Device.dwWidth; ++x)
            {
                const u32 p = source[x];
                target[x] = color_argb(color_get_A(p), color_get_B(p), color_get_G(p), color_get_R(p));
            }
        }
        HW.get_context(CHW::IMM_CTX_ID)->Unmap(pTex, 0);
        // save
        u32* data = (u32*)xr_malloc(Device.dwHeight * Device.dwHeight * 4);
        imf_Process(data, Device.dwHeight, Device.dwHeight, pixels, Device.dwWidth, Device.dwHeight, imf_lanczos3);
        xr_free(pixels);

        if (IWriter* fs = FS.w_open("$screenshots$", buf))
        {
            XRay::Media::Image img{ Device.dwHeight, Device.dwHeight, data, XRay::Media::ImageDataFormat::RGBA8 };
            img.SaveTGA(*fs, true);
            FS.w_close(fs);
        }
        xr_free(data);
        break;
    }
    } // switch (mode)

_end_:
    _RELEASE(pSrcTexture);
}

void CRender::ProcessGamesaveScreenshots()
{
    if (gamesaveScreenshotQueue)
        gamesaveScreenshotQueue->process_gpu_captures();
}

// ---- Frame-sequence video capture (r__capture <seconds> <fps>). ----------------------------
// Dev tool for analysing MOTION (wind, water flow, trampling) that single screenshots cannot
// show. Rides the async gamesave queue: the GPU copy never stalls the frame, JPEG encoding
// happens on the worker thread, and frames are paced on GAME time so the sequence is a valid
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

    if (ps_r__capture_stop_at <= 0.f)
        return;

    // Cine: every frame is a video frame on the frame clock (g_frame_clock_dt) until the count is met.
    const bool cine = ps_r__capture_cine_frames > 0;
    if (cine ? frameIndex >= ps_r__capture_cine_frames : video_capture_clock() >= ps_r__capture_stop_at)
    {
        if (cine)
        {
            gamesave_screenshot_queue().wait_backlog(0);
            g_frame_clock_dt = 0.f;
            ps_r__capture_cine_frames = 0;
        }
        Msg("* [capture] finished: %u frame(s) -> %s", frameIndex, captureDir);
        ps_r__capture_stop_at = 0.f;
        captureDir[0] = 0;
        frameIndex = 0;
        return;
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
        if (cine)
            gamesave_screenshot_queue().ensure_workers(std::clamp<size_t>(std::thread::hardware_concurrency() / 2, 2, 8));
    }

    if (!cine)
    {
        if (video_capture_clock() < nextFrameTime)
            return;
        nextFrameTime += 1.f / std::max(ps_r__capture_fps, 1.f);
        // If rendering falls behind the requested rate, resync instead of accumulating debt -
        // a burst of back-to-back frames would break the fixed-interval timeline.
        if (nextFrameTime < video_capture_clock())
            nextFrameTime = video_capture_clock();
    }

    gvk::Resource* source;
    Target->get_base_rt()->GetResource(&source);
    if (!source)
        return;

    string_path frameName;
    xr_sprintf(frameName, "%sframe_%05u.jpg", captureDir, frameIndex);
    if (gamesave_screenshot_queue().enqueue_gpu_capture(source, frameName, /*videoFrame=*/true, cine))
        ++frameIndex;
    _RELEASE(source);
    if (cine)
    {
        // No frame may be lost: read this one back now and keep the encoders' queue short.
        gamesave_screenshot_queue().flush_gpu_captures();
        gamesave_screenshot_queue().wait_backlog(16);
    }
}

void flush_gamesave_screenshots()
{
    if (!gamesaveScreenshotQueue)
        return;

    gamesaveScreenshotQueue->flush_gpu_captures();
    gamesaveScreenshotQueue.reset();
}
} // namespace xray::render::RENDER_NAMESPACE
