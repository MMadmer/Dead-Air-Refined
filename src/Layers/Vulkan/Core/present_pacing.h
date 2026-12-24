// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Vsync pacing of the swap chain through VK_KHR_present_wait (vk_swapchain.cpp).
//
// Why a pacer: a vsync'd flip swap chain is bounded only by its buffers - N buffers accept N - 1 queued presents.
// Behind the NVIDIA Optimus copy to the integrated GPU (hybrid laptops: xrEngine.exe exports NvOptimusEnablement)
// a buffer is free again as soon as it has been copied, so N - 1 presents leave the queue every refresh: three
// buffers ran the game at twice the refresh rate with vsync on, half of the frames never shown. A present queued
// only after the previous one left the queue is one present per refresh on every path.
//
// Why not always that strict: the wait holds the CPU to the display. While frames take longer than a refresh,
// the frame recorded after the wait reached the GPU late and the GPU sat idle for up to a refresh (Vulkan lost
// a fifth of its frame rate at 60-70 fps). Frames that slow never complete two within a refresh, so one present
// may stay queued behind the shown one without any being skipped; as soon as frames keep up with the refresh the
// strict wait caps them again. DOOM Eternal's "triple buffering" is the same queue of one, without the cap.
// -vsync_strict (DeviceCreateInfo::strictVsync) waits for the previous present always.
#pragma once

#include <chrono>

namespace xrpacing
{
// How fast presents come compared with the refresh. One thread at a time.
class PresentClock
{
public:
    // Once per present, before it is queued. `refreshRate` is the display's, in hertz; 0 when nobody knows it: the
    // presents are not told to be slower then.
    void Tick(const std::chrono::steady_clock::time_point now, const double refreshRate)
    {
        if (m_running)
        {
            const double interval = std::chrono::duration<double>(now - m_last).count();
            // A load or a pause is no frame rate.
            if (interval < kLongGap)
                m_average = m_average > 0 ? m_average + (interval - m_average) * kSmoothing : interval;
        }
        m_running = true;
        m_last = now;
        // Hysteresis: a frame rate right at the refresh must not flip the decision every frame.
        m_slower = refreshRate > 0 && m_average > 0 &&
            m_average * refreshRate > (m_slower ? kStaySlower : kTurnSlower);
    }

    // Presents come slower than the display refreshes.
    bool Slower() const { return m_slower; }

    // Forgets the frame rate (presents this clock did not see, a new swap chain).
    void Reset() { *this = {}; }

private:
    static constexpr double kSmoothing = 0.2;
    static constexpr double kLongGap = 0.25;
    static constexpr double kTurnSlower = 1.08;
    static constexpr double kStaySlower = 1.02;

    std::chrono::steady_clock::time_point m_last;
    double m_average = 0;
    bool m_running = false;
    bool m_slower = false;
};

} // namespace xrpacing
