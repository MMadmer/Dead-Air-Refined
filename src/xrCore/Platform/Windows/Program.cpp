// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Program.h"

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>

#include <cstddef>
#include <string>
#include <vector>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")

namespace Platform
{
namespace
{
HANDLE handle_of(const s64 value) { return reinterpret_cast<HANDLE>(static_cast<intptr_t>(value)); }

// One argument, so that CommandLineToArgvW and the C runtime read back the text that is given here.
std::wstring quoted(const std::wstring& text)
{
    std::wstring said = L"\"";
    size_t slashes = 0;
    for (const wchar_t character : text)
    {
        if (character == L'\\')
        {
            ++slashes;
            continue;
        }
        said.append(character == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        said += character;
    }
    said.append(slashes * 2, L'\\');
    said += L'"';
    return said;
}

// `program` may be null: the line begins with its name. Of the handles the program is given `held` alone, null for none.
bool start_line(const wchar_t* program, std::wstring line, const std::filesystem::path& folder, HANDLE held)
{
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = held ? sizeof(startup) : sizeof(startup.StartupInfo);
    std::vector<std::max_align_t> storage;
    if (held)
    {
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        storage.resize(size / sizeof(std::max_align_t) + 1);
        const auto list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if (!InitializeProcThreadAttributeList(list, 1, 0, &size))
            return false;
        startup.lpAttributeList = list;
        if (!UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &held, sizeof(held), nullptr, nullptr) ||
            !SetHandleInformation(held, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT))
        {
            DeleteProcThreadAttributeList(list);
            return false;
        }
    }

    PROCESS_INFORMATION process{};
    const bool started = CreateProcessW(program, line.data(), nullptr, nullptr, held != nullptr,
        CREATE_NO_WINDOW | (held ? EXTENDED_STARTUPINFO_PRESENT : 0), nullptr, folder.c_str(), &startup.StartupInfo, &process) != FALSE;
    if (held)
    {
        const DWORD error = GetLastError();
        SetHandleInformation(held, HANDLE_FLAG_INHERIT, 0);
        DeleteProcThreadAttributeList(startup.lpAttributeList);
        SetLastError(error);
    }
    if (!started)
        return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}
} // namespace

std::filesystem::path program_folder()
{
    std::wstring name(32768, L'\0');
    name.resize(GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size())));
    return std::filesystem::path(std::move(name)).parent_path();
}

std::filesystem::path::string_type command_line() { return GetCommandLineW(); }

SharedName::SharedName(pcstr name)
{
    const HANDLE taken = CreateMutexA(nullptr, FALSE, name);
    if (!taken)
        return;
    if (GetLastError() == ERROR_ALREADY_EXISTS)
        CloseHandle(taken);
    else
        m_handle = static_cast<s64>(reinterpret_cast<intptr_t>(taken));
}

SharedName::~SharedName()
{
    if (held())
        CloseHandle(handle_of(m_handle));
}

bool start_program(const std::filesystem::path& program, const std::span<const std::filesystem::path> arguments,
    const std::filesystem::path& folder, const SharedName* name)
{
    std::wstring line = quoted(program.native());
    for (const std::filesystem::path& argument : arguments)
        line += L' ' + quoted(argument.native());
    return start_line(program.c_str(), std::move(line), folder, name && name->held() ? handle_of(name->m_handle) : nullptr);
}

bool start_again(const std::filesystem::path& folder) { return start_line(nullptr, command_line(), folder, nullptr); }

bool open_address(const std::string_view address)
{
    const std::filesystem::path wide(std::u8string(address.begin(), address.end()));
    // The browser may stand behind an object of COM: the shell wants the thread in an apartment for that.
    const HRESULT entered = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const auto answer = reinterpret_cast<intptr_t>(ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (SUCCEEDED(entered))
        CoUninitialize();
    return answer > 32;
}
} // namespace Platform
