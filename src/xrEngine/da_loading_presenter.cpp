// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "da_loading_presenter.h"

#include <atomic>
#include <mutex>

int psLoadingScreenAsync = 1;
int psLoadingScreenCapture = 0;

namespace
{
// The backend the active renderer registered, and the one it made (the first publish makes it).
std::mutex presenter_lock;
std::atomic<DaLoadingBackendFactory> presenter_factory{};
DaLoadingBackend* presenter = nullptr;
bool presenter_failed = false;
string_path capture_dir{};

DaLoadingBackend* get_presenter()
{
    std::lock_guard guard(presenter_lock);
    const DaLoadingBackendFactory factory = presenter_factory.load();
    if (!presenter && !presenter_failed && factory)
    {
        presenter = factory();
        if (!presenter || !presenter->start(Device.GetApplicationWindowHandle()))
        {
            if (presenter)
                presenter->stop();
            xr_delete(presenter);
            presenter_failed = true;
        }
    }
    return presenter;
}
} // namespace

void da_loading_presenter_register(DaLoadingBackendFactory factory)
{
    presenter_factory.store(factory);
}

void da_loading_presenter_prepare()
{
    if (da_loading_presenter_usable())
        get_presenter();
}

float da_loading_presenter_volume()
{
    return std::clamp(psSoundVFactor * psSoundVMusic, 0.f, 1.f);
}

bool da_loading_presenter_usable()
{
    const DaLoadingBackend* p = presenter;
    return psLoadingScreenAsync &&
        psDeviceMode.WindowStyle != rsFullscreen &&
        !presenter_failed &&
        !(p && p->failed()) &&
        presenter_factory.load() &&
        Device.GetApplicationWindowHandle();
}

void da_loading_presenter_publish(const DaLoadingScene& scene)
{
    DaLoadingBackend* p = get_presenter();
    if (!p)
        return;
    if (psLoadingScreenCapture && !capture_dir[0])
    {
        string64 stamp;
        timestamp(stamp);
        string_path folder;
        xr_sprintf(folder, "loading_%s" DELIMITER, stamp);
        FS.update_path(capture_dir, "$screenshots$", folder);
        VerifyPath(capture_dir);
    }
    p->publish(scene, capture_dir[0] ? capture_dir : nullptr);
}

void da_loading_presenter_progress(float progress)
{
    if (DaLoadingBackend* p = presenter)
        p->progress(std::clamp(progress, 0.f, 1.f));
}

void da_loading_presenter_hide()
{
    if (DaLoadingBackend* p = presenter)
        p->hide();
}

bool da_loading_presenter_shown()
{
    DaLoadingBackend* p = presenter;
    return p && p->shown();
}

void da_loading_presenter_shutdown()
{
    da_thread_music_shutdown();
    std::lock_guard guard(presenter_lock);
    if (presenter)
    {
        presenter->stop();
        xr_delete(presenter);
    }
}