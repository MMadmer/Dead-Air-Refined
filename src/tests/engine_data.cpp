// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrCore/xrCore.h"
#include "xrCore/Tuning.h"

#include "engine_data.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <vector>

namespace tests
{
const CInifile& engine_data()
{
    static const CInifile* data = [] {
        namespace fs = std::filesystem;
        std::vector<fs::path> files;
        for (const fs::directory_entry& entry :
            fs::directory_iterator(GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/configs/engine"))
            if (entry.path().extension() == ".ltx")
                files.push_back(entry.path());
        std::ranges::sort(files);
        IReader nothing(const_cast<char*>(""), 0);
        CInifile* settings = xr_new<CInifile>(&nothing);
        for (const fs::path& file : files)
            settings->xms_load_overlay(file.string().c_str());
        return settings;
    }();
    return *data;
}

bool read_engine_data()
{
    const xr_string troubles = Tuning::ReadAll(engine_data());
    if (!troubles.empty())
        printf("    the data of the engine are not whole:%s\n", troubles.c_str()), fflush(stdout);
    return troubles.empty();
}
} // namespace tests
