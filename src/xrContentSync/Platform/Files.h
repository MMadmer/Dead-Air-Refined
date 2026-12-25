// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

// What the content system asks of the system's files beside the standard library. It is a layer of its own: the content system
// links without xrCore, whose layer the rest of the engine asks.
namespace ContentFiles
{
// A whole file in memory, read only. Others may rename and delete the file meanwhile.
class Mapping
{
public:
    explicit Mapping(const std::filesystem::path& path);
    ~Mapping();
    Mapping(const Mapping&) = delete;
    Mapping& operator=(const Mapping&) = delete;

    // A file that is there and empty holds no data.
    explicit operator bool() const { return m_open; }
    const std::uint8_t* Data() const { return m_data; }
    std::uint64_t Size() const { return m_size; }

private:
    const std::uint8_t* m_data{};
    std::uint64_t m_size{};
    bool m_open{};
};

class File
{
public:
    enum class Open
    {
        Read,
        Create,  // empty, whatever lies there
        Continue // for writing, what lies there kept
    };

    File() = default;
    File(const std::filesystem::path& path, Open how);
    ~File() { Close(); }
    File(File&& other) noexcept;
    File& operator=(File&& other) noexcept;

    explicit operator bool() const { return m_handle != Closed; }
    void Close();

    // All of it, or false.
    bool Read(void* data, std::size_t size);
    bool Write(const void* data, std::size_t size);
    bool Seek(std::uint64_t offset);
    // Ends the file where the next byte would go.
    bool Cut();
    // Down to the disk.
    bool Flush();

private:
    static constexpr std::intptr_t Closed = -1;
    std::intptr_t m_handle = Closed;
};

// Gives a file another name on the same disk in one step, over a file that has it, and waits until the disk knows it.
bool MoveOver(const std::filesystem::path& from, const std::filesystem::path& to);
// Asked straight after a call that failed: whether another program holds the file, which it may let go of.
bool Busy();
bool SameVolume(const std::filesystem::path& left, const std::filesystem::path& right);

// " (Windows error 32)", or nothing: the message tells "the disk is full" from "another program holds the file" only by the
// system's number. Asked straight after the call that failed.
std::string LastError();
// The name the system knows a file by, of a path in UTF-8: two paths of one file have the same.
std::string Key(std::string_view path);
// A variable of the environment; empty when there is none.
std::string Variable(const char* name);
} // namespace ContentFiles
