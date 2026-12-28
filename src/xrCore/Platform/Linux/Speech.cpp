// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Speech.h"

#include "xrCore/Platform/Library.h"

#include <algorithm>

namespace Platform
{
// Speech Dispatcher's client (libspeechd.h), taken while the program runs: few systems without a screen reader have it.
struct Speech::Voice
{
    struct Connection;
    enum Mode { Single = 0 };
    enum Priority { Message = 2 };

    Library library{ "libspeechd.so.2" };
    Connection* connection{};

    Connection* (*open)(const char* client, const char* name, const char* user, int mode){};
    void (*close)(Connection*){};
    int (*speak)(Connection*, int priority, const char* text){};
    int (*cancel)(Connection*){};
    int (*set_language)(Connection*, const char* language){};
    int (*set_rate)(Connection*, int rate){};
    int (*set_volume)(Connection*, int volume){};

    Voice()
    {
        if (!library)
            return;
        open = library.find<decltype(open)>("spd_open");
        close = library.find<decltype(close)>("spd_close");
        speak = library.find<decltype(speak)>("spd_say");
        cancel = library.find<decltype(cancel)>("spd_cancel");
        set_language = library.find<decltype(set_language)>("spd_set_language");
        set_rate = library.find<decltype(set_rate)>("spd_set_voice_rate");
        set_volume = library.find<decltype(set_volume)>("spd_set_volume");
        if (open && close && speak && cancel && set_language && set_rate && set_volume)
            connection = open("dead-air", "main", nullptr, Single);
    }
    ~Voice()
    {
        if (connection)
            close(connection);
    }
};

Speech::Speech() : m_voice(std::make_unique<Voice>())
{
    if (!m_voice->connection)
        m_voice.reset();
}

Speech::~Speech() = default;

void Speech::language(const pcstr letters)
{
    if (m_voice)
        m_voice->set_language(m_voice->connection, letters);
}

void Speech::speed(const float value)
{
    if (m_voice)
        m_voice->set_rate(m_voice->connection, std::clamp(int(value * 100.f), -100, 100));
}

void Speech::volume(const float value)
{
    if (m_voice)
        m_voice->set_volume(m_voice->connection, int(std::clamp(value, 0.f, 1.f) * 200.f) - 100);
}

void Speech::say(const std::string& text, const bool at_once)
{
    if (!m_voice)
        return;
    if (at_once)
        m_voice->cancel(m_voice->connection);
    m_voice->speak(m_voice->connection, Voice::Message, text.c_str());
}

void Speech::hush()
{
    if (m_voice)
        m_voice->cancel(m_voice->connection);
}
} // namespace Platform
