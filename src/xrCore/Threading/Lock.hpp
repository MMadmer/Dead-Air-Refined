#pragma once
#include <atomic>

#include "Common/Noncopyable.hpp"

class XRCORE_API Lock
{
    struct LockImpl* impl{};

public:
    Lock();
    ~Lock();

    Lock(Lock& other) = delete;
    Lock& operator=(Lock& other) = delete;

    Lock(Lock&& other) noexcept(false);
    Lock& operator=(Lock&& other) noexcept(false);

    void Enter();

    bool TryEnter();

    void Leave();

    bool IsLocked() const { return !!lockCounter; }

private:
    std::atomic_int lockCounter;
};
