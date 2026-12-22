#include "stdafx.h"

#include "Event.hpp"

Event::Event(std::nullptr_t) noexcept { handle = nullptr; }
Event::Event(void* event) noexcept { handle = event; }
Event::Event() noexcept { handle = (void*)CreateEvent(nullptr, FALSE, FALSE, nullptr); }
Event::~Event() noexcept { CloseHandle(handle); }
void Event::Reset() noexcept { ResetEvent(handle); }
void Event::Set() noexcept { SetEvent(handle); }
void Event::Wait() noexcept { WaitForSingleObject(handle, INFINITE); }
bool Event::Wait(u32 millisecondsTimeout) noexcept
{
    return WaitForSingleObject(handle, millisecondsTimeout) != WAIT_TIMEOUT;
}
