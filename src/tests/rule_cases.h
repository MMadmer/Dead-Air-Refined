// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The cases of a rule every side implements for itself (src/tests/data/rules, tools/check/contracts.ini): the engine is held to
// them here, another program reads the same files.
#pragma once

#include "check.h"

#include "xrNet/Json.h"

#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace tests
{
inline std::string data_folder() { return GRIZZLY_TESTS_FOLDER "/data"; }

// The cases of data/rules/<name>.json. None of them is a failure of the test that asked.
inline std::vector<Net::Json> rule_cases(const char* name)
{
    std::ifstream file(data_folder() + "/rules/" + name + ".json", std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    const std::optional<Net::Json> read = Net::Json::Parse(text);
    const Net::Json* const cases = read ? read->Find("cases") : nullptr;
    const bool found = cases && !cases->Items().empty();
    CHECK(found, "the cases of %s", name);
    return found ? cases->Items() : std::vector<Net::Json>{};
}

// The numbers of an array.
inline std::vector<float> numbers(const Net::Json* array)
{
    std::vector<float> out;
    if (array)
        for (const Net::Json& item : array->Items())
            out.push_back(static_cast<float>(item.Number().value_or(0.)));
    return out;
}
} // namespace tests
