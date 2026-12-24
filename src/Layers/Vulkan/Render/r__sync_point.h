#pragma once

namespace xray::render
{
// The end of a frame's commands, for the processor to wait for: an event query of the immediate context.
class R_sync_point
{
    gvk::Query* m_query{};

public:
    void Create();
    void Destroy();

    // False: the card has not come this far in `timeout` milliseconds, or the device is lost. Between two looks the thread
    // sleeps `wait_sleep` milliseconds when no other one is ready to run.
    bool Wait(u32 wait_sleep, u32 timeout);
    void End();
};
} // namespace xray::render
