// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "renderer_required.h"
#include "device.h"

#include "xrCore/Platform/System.h"
#include "xrCore/Text/CodePage.h"
#include "xrEngine/Platform/Window.h"

namespace
{
// What the engine says of a failure is in its code page.
std::u8string utf8(pcstr text)
{
    const xr_string converted = PageToUtf8(text);
    return {converted.begin(), converted.end()};
}

[[noreturn]] void show_and_exit(const std::u8string& text)
{
    FlushLog();
    // The device fails after the game's window is up: the message must not stand over a black window.
    if (Device.m_sdlWnd)
        SDL_HideWindow(Device.m_sdlWnd);
    if (!xrDebug::Unattended())
        Platform::show_note("Dead Air: Refined", reinterpret_cast<pcstr>(text.c_str()));
    Platform::end_process(1);
}
} // namespace

void renderer_vulkan_required(pcstr details)
{
    Msg("! The renderer cannot start: Vulkan 1.3 is not available (%s)", details);
    const bool ru = Platform::reads_russian();
    const std::string cards = Platform::graphics_cards();
    std::u8string card(cards.begin(), cards.end());
    const bool several = card.find(u8", ") != std::u8string::npos;
    if (card.empty())
        card = ru ? u8"не определена" : u8"unknown";
    std::u8string text = ru ?
        std::u8string(u8"Для Dead Air: Refined нужна видеокарта с поддержкой Vulkan 1.3.\n\n") +
        (several ? u8"Видеокарты: " : u8"Видеокарта: ") + card + u8"\nПодробности: " + utf8(details) + u8"\n\n"
        u8"Обновите драйвер видеокарты с сайта её производителя и запустите игру снова.\n\n"
        u8"Если игра не запускается и с новым драйвером, видеокарта не поддерживает Vulkan 1.3. Подходят NVIDIA "
        u8"GeForce GTX 750 и новее, AMD Radeon RX 400 и новее, Intel HD Graphics 500 (Core 6-го поколения) и новее. "
        u8"Через удалённый рабочий стол и в виртуальной машине Vulkan обычно недоступен." :
        std::u8string(u8"Dead Air: Refined requires a graphics card that supports Vulkan 1.3.\n\n") +
        (several ? u8"Graphics cards: " : u8"Graphics card: ") + card + u8"\nDetails: " + utf8(details) + u8"\n\n"
        u8"Update the graphics driver from the card maker's website and start the game again.\n\n"
        u8"If the game does not start with the latest driver either, the card does not support Vulkan 1.3. "
        u8"NVIDIA GeForce GTX 750 and newer, AMD Radeon RX 400 and newer, and Intel HD Graphics 500 (6th generation "
        u8"Core) and newer are supported. Remote desktop sessions and virtual machines usually provide no Vulkan.";
    show_and_exit(text);
}

void renderer_files_damaged(pcstr details)
{
    Msg("! The renderer cannot start: %s", details);
    const bool ru = Platform::reads_russian();
    const std::u8string text = ru ?
        u8"Файлы игры повреждены, рендер не запускается.\n\nПодробности: " + utf8(details) +
        u8"\n\nПереустановите игру." :
        u8"The game files are damaged, the renderer cannot start.\n\nDetails: " + utf8(details) +
        u8"\n\nReinstall the game.";
    show_and_exit(text);
}
