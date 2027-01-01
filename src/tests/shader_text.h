// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The text of the game's own shaders (shaders/r3) and the numbers it states, for what the engine has to compute the same way.
#pragma once

#include "check.h"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace tests
{
inline std::string shader_text(const std::string& name)
{
    std::ifstream file(GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

// The first `count` numbers after `words`, those of names (n01, pos.x) left out.
inline std::vector<float> numbers_after(const std::string& text, const std::string& words, size_t count)
{
    const size_t found = text.find(words);
    CHECK(found != std::string::npos, "%s", words.c_str());
    const auto digit = [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; };
    const auto letter = [](char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_'; };
    std::vector<float> numbers;
    for (const char* at = found == std::string::npos ? "" : text.c_str() + found + words.size(); *at && numbers.size() < count;)
    {
        if (letter(*at))
        {
            while (letter(*at) || digit(*at))
                ++at;
        }
        else if (digit(*at) || (*at == '.' && digit(at[1])))
        {
            char* end{};
            numbers.push_back(std::strtof(at, &end));
            at = end;
        }
        else
            ++at;
    }
    CHECK(numbers.size() == count, "%s: %zu numbers", words.c_str(), numbers.size());
    numbers.resize(count);
    return numbers;
}

// The number of `#define <name>`.
inline float number_of(const std::string& text, const std::string& name)
{
    size_t at = 0;
    for (const std::string words = "#define " + name; (at = text.find(words, at)) != std::string::npos; at += words.size())
    {
        const size_t after = at + words.size();
        if (after < text.size() && std::isspace(static_cast<unsigned char>(text[after])))
            return std::strtof(text.c_str() + after, nullptr);
    }
    CHECK(false, "no #define %s", name.c_str());
    return 0.f;
}
} // namespace tests
