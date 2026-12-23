#pragma once

namespace xray::render
{
class R_sync_point
{
    void* q_sync_point{};

public:
    void Create();
    void Destroy();

    bool Wait(u32 wait_sleep, u64 timeout);
    void End();
};
} // namespace xray::render
