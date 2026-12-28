// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <ctime>
#include <span>
#include <string>

// The program in its system: who runs it and where, what the system calls an error, other programs.
namespace Platform
{
// Around everything else the program does: a clock that wakes a sleeper by the millisecond, and the system's object model.
void start();
void stop();

// In the form the engine's file functions take. The program's own file, and the folder it was started in.
[[nodiscard]] std::string program_file();
[[nodiscard]] std::string working_folder();
// Where the program lies in the memory, its libraries apart.
[[nodiscard]] std::span<const u8> program_image() noexcept;
[[nodiscard]] std::string user_name();
[[nodiscard]] std::string computer_name();
// What the program runs on, in words for the log.
[[nodiscard]] pcstr system_name() noexcept;
// The user's system speaks Russian, Ukrainian or Belarusian: what is said before the game knows its own language is said in
// Russian, and in English to everybody else.
[[nodiscard]] bool reads_russian() noexcept;

// What the user has asked of his system for the sake of his sight: a program that reads the screen aloud runs, everything is
// shown in high contrast. False as well where the system has no such setting.
struct Assistance
{
    bool screen_reader{}, high_contrast{};
};
[[nodiscard]] Assistance assistance();

// What tells this computer from every other: the number of its board and the one of its installed system, empty where the system
// says none.
struct Machine
{
    std::string board, system;
};
[[nodiscard]] Machine this_machine();

// The time of the user's clock.
[[nodiscard]] std::tm local_time(std::time_t time);

// The words of the system for the code of an error of its own, and the code of the last one of this thread.
[[nodiscard]] std::string error_text(int code);
[[nodiscard]] int last_error() noexcept;

// May be asked at every step (Linux: the answer is up to a second old).
[[nodiscard]] bool debugger_present() noexcept;
void debugger_print(pcstr text) noexcept;

[[nodiscard]] u32 process_id() noexcept;
// Waits for another program to end. True: it has ended, or there is none.
bool wait_for_process(u32 id, u32 milliseconds);
// Runs a command line through the system's interpreter, adds what it prints to `printed` and answers its exit code; -1 when it
// could not start or did not end by itself.
int run_command(const std::string& command, std::string& printed);
// Ends the program where it stands: no destructor runs.
[[noreturn]] void end_process(int code) noexcept;

// A variable of the environment; empty when there is none.
[[nodiscard]] std::string variable(pcstr name);
// The programs started later inherit it; an empty value takes it out.
void set_variable(pcstr name, pcstr value);

enum class Answer
{
    none, // the window did not open
    ok,
    cancel,
    retry,
    proceed,
};
// A window with a failure's text over everything else. With `choice` it asks how to go on: cancel, retry or proceed.
// `owner` is the program's window in the system's form, or null.
Answer show_failure(void* owner, pcstr title, pcstr text, bool choice);
} // namespace Platform
