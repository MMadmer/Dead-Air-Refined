// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/xr_types.h"

#include <memory>
#include <string>

namespace Platform
{
// The system's voice that reads a text aloud: SAPI of Windows, Speech Dispatcher of Linux. It speaks while the program goes
// on. A system without one says nothing.
class Speech
{
public:
    Speech();
    ~Speech();

    [[nodiscard]] explicit operator bool() const { return bool(m_voice); }

    // The language by its two letters: the first voice of the system that has it, else the system's own one.
    void language(pcstr letters);
    // -1 to 1, 0 is the voice's own.
    void speed(float value);
    // 0 to 1.
    void volume(float value);

    // UTF-8. `at_once`: what is being said is cut off, else the text comes after it.
    void say(const std::string& text, bool at_once);
    void hush();

private:
    struct Voice;
    std::unique_ptr<Voice> m_voice;
};
} // namespace Platform
