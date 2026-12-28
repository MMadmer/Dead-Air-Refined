// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/System.h"

#include <windows.h>
#include <mmsystem.h>
#include <objbase.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <vector>

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")

namespace Platform
{
void start()
{
    timeBeginPeriod(1);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED); // OpenAL expects it of its caller
}

void stop()
{
    CoUninitialize();
    timeEndPeriod(1);
}

std::string program_file()
{
    char name[1024];
    return {name, GetModuleFileNameA(nullptr, name, static_cast<DWORD>(std::size(name)))};
}

std::span<const u8> program_image() noexcept
{
    const auto* const start = reinterpret_cast<const u8*>(GetModuleHandleW(nullptr));
    const auto* const dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(start);
    return {start, reinterpret_cast<const IMAGE_NT_HEADERS*>(start + dos->e_lfanew)->OptionalHeader.SizeOfImage};
}

std::string working_folder()
{
    std::string name(GetCurrentDirectoryA(0, nullptr), '\0');
    name.resize(GetCurrentDirectoryA(static_cast<DWORD>(name.size()), name.data()));
    return name;
}

std::string user_name()
{
    char name[257];
    DWORD size = static_cast<DWORD>(std::size(name));
    return GetUserNameA(name, &size) ? name : "";
}

std::string computer_name()
{
    char name[257];
    DWORD size = static_cast<DWORD>(std::size(name));
    return GetComputerNameA(name, &size) ? name : "";
}

pcstr system_name() noexcept { return "Windows 64-bit"; }

bool reads_russian() noexcept
{
    const LANGID language = PRIMARYLANGID(GetUserDefaultUILanguage());
    return language == LANG_RUSSIAN || language == LANG_UKRAINIAN || language == LANG_BELARUSIAN;
}

Machine this_machine()
{
    Machine machine;

    // The tables of SMBIOS: a head of eight bytes with their size, then structures, each a formatted part of the length it says
    // and strings that end with two zeros. The one of type 1 is the system, its number the sixteen bytes at 8.
    constexpr DWORD tables = 'RSMB';
    std::vector<u8> firmware(GetSystemFirmwareTable(tables, 0, nullptr, 0));
    if (firmware.size() > 8 && GetSystemFirmwareTable(tables, 0, firmware.data(), static_cast<DWORD>(firmware.size())) == firmware.size())
    {
        u32 length = 0;
        std::memcpy(&length, firmware.data() + 4, sizeof(length));
        const u8* at = firmware.data() + 8;
        const u8* const end = at + std::min<size_t>(length, firmware.size() - 8);
        while (end - at >= 4)
        {
            const u8 type = at[0], formatted = at[1];
            if (formatted < 4 || formatted > end - at)
                break;
            if (type == 1 && formatted >= 0x19)
            {
                for (const u8 byte : std::span(at + 8, 16))
                {
                    machine.board += "0123456789abcdef"[byte >> 4];
                    machine.board += "0123456789abcdef"[byte & 15];
                }
                break;
            }
            at += formatted;
            while (end - at > 1 && (at[0] || at[1]))
                ++at;
            at += std::min<ptrdiff_t>(2, end - at);
        }
    }

    char number[128]{};
    DWORD size = static_cast<DWORD>(sizeof(number));
    if (RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", "MachineGuid", RRF_RT_REG_SZ, nullptr, number, &size) ==
        ERROR_SUCCESS)
        machine.system = number;
    return machine;
}

Assistance assistance()
{
    BOOL reader = FALSE;
    SystemParametersInfoW(SPI_GETSCREENREADER, 0, &reader, 0);
    // The one that comes with the system does not say so there.
    DWORD narrator = 0, size = static_cast<DWORD>(sizeof(narrator));
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Narrator\\NoRoam", L"RunningState", RRF_RT_REG_DWORD, nullptr, &narrator, &size);

    HIGHCONTRASTW contrast{.cbSize = static_cast<UINT>(sizeof(contrast))};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, contrast.cbSize, &contrast, 0);
    return {.screen_reader = reader || narrator, .high_contrast = (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0};
}

std::tm local_time(const std::time_t time)
{
    std::tm local{};
    localtime_s(&local, &time);
    return local;
}

std::string error_text(const int code)
{
    char text[1024];
    const DWORD length = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, static_cast<DWORD>(code), 0,
        text, static_cast<DWORD>(std::size(text)), nullptr);
    std::string result(text, length);
    while (!result.empty() && static_cast<unsigned char>(result.back()) <= ' ')
        result.pop_back();
    if (result.empty())
    {
        std::snprintf(text, std::size(text), "error 0x%08X", static_cast<unsigned>(code));
        result = text;
    }
    return result;
}

int last_error() noexcept { return static_cast<int>(GetLastError()); }

bool debugger_present() noexcept { return IsDebuggerPresent() != FALSE; }
void debugger_print(pcstr text) noexcept { OutputDebugStringA(text); }

u32 process_id() noexcept { return GetCurrentProcessId(); }

bool wait_for_process(const u32 id, const u32 milliseconds)
{
    const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, id);
    if (!process)
        return true;
    const bool ended = WaitForSingleObject(process, milliseconds) == WAIT_OBJECT_0;
    CloseHandle(process);
    return ended;
}

int run_command(const std::string& command, std::string& printed)
{
    // (The interpreter takes the outer quotes away.)
    std::FILE* const pipe = _popen(("\"" + command + " 2>&1\"").c_str(), "rt");
    if (!pipe)
        return -1;
    char block[4096];
    while (const size_t size = std::fread(block, 1, sizeof(block), pipe))
        printed.append(block, size);
    return _pclose(pipe);
}

void end_process(const int code) noexcept
{
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(code));
    std::abort();
}

std::string variable(const pcstr name)
{
    size_t size = 0;
    if (getenv_s(&size, nullptr, 0, name) || !size)
        return {};
    std::string value(size, '\0');
    getenv_s(&size, value.data(), value.size(), name);
    value.resize(size - 1);
    return value;
}

void set_variable(pcstr name, pcstr value) { _putenv_s(name, value); }

Answer show_failure(void* owner, pcstr title, pcstr text, const bool choice)
{
    HWND window = static_cast<HWND>(owner);
    UINT style = MB_ICONERROR | MB_SYSTEMMODAL | (choice ? MB_CANCELTRYCONTINUE : MB_OK);
    // A box owned by a window of another thread disables it, which waits for that thread: from a thread that failed
    // while the window's thread waits for it, the box has no owner and stays on top.
    if (window && GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId())
    {
        window = nullptr;
        style |= MB_TOPMOST | MB_SETFOREGROUND;
    }
    switch (MessageBoxA(window, text, title, style))
    {
    case IDOK: return Answer::ok;
    case IDCANCEL: return Answer::cancel;
    case IDTRYAGAIN: return Answer::retry;
    case IDCONTINUE: return Answer::proceed;
    default: return Answer::none;
    }
}
} // namespace Platform
