// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Speech.h"

#include "xrCore/Platform/WideText.h"

#include <windows.h>
#include <sapi.h>
#include <wrl/client.h>

#include <algorithm>

namespace Platform
{
using Microsoft::WRL::ComPtr;

struct Speech::Voice
{
    // The thread may have been given COM already, by the program or by a library: then it stays as it is.
    HRESULT com{ CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED) };
    ComPtr<ISpVoice> voice;

    Voice() { CoCreateInstance(__uuidof(SpVoice), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&voice)); }
    ~Voice()
    {
        voice.Reset();
        if (SUCCEEDED(com))
            CoUninitialize();
    }
};

Speech::Speech() : m_voice(std::make_unique<Voice>())
{
    if (!m_voice->voice)
        m_voice.reset();
}

Speech::~Speech() = default;

void Speech::language(const pcstr letters)
{
    if (!m_voice)
        return;
    wchar_t full[LOCALE_NAME_MAX_LENGTH];
    if (!ResolveLocaleName(Widen(letters).c_str(), full, LOCALE_NAME_MAX_LENGTH))
        return;

    ComPtr<ISpObjectTokenCategory> voices;
    ComPtr<IEnumSpObjectTokens> found;
    ComPtr<ISpObjectToken> token;
    wchar_t wanted[32];
    swprintf_s(wanted, L"Language=%x", LocaleNameToLCID(full, 0));
    if (SUCCEEDED(CoCreateInstance(__uuidof(SpObjectTokenCategory), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&voices))) &&
        SUCCEEDED(voices->SetId(SPCAT_VOICES, FALSE)) && SUCCEEDED(voices->EnumTokens(wanted, nullptr, &found)) &&
        found->Next(1, &token, nullptr) == S_OK)
    {
        m_voice->voice->SetVoice(token.Get());
    }
}

void Speech::speed(const float value)
{
    if (m_voice)
        m_voice->voice->SetRate(std::clamp(long(value * 10.f), -10l, 10l));
}

void Speech::volume(const float value)
{
    if (m_voice)
        m_voice->voice->SetVolume(USHORT(std::clamp(value, 0.f, 1.f) * 100.f));
}

void Speech::say(const std::string& text, const bool at_once)
{
    if (m_voice)
        m_voice->voice->Speak(Widen(text).c_str(), SPF_ASYNC | SPF_IS_NOT_XML | (at_once ? SPF_PURGEBEFORESPEAK : 0), nullptr);
}

void Speech::hush()
{
    if (m_voice)
        m_voice->voice->Speak(nullptr, SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
}
} // namespace Platform
