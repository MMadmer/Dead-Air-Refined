// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// image_check: runs the image library of the Vulkan renderer against DirectXTex and WIC.
//
//   image_check [--verbose] [--only dds|ktx2|pixels|writers] [--sample N] <DDS file or folder>...
//
// ktx2: every .ktx2 file of the folders with a .dds file of the same name beside it (tools/graphics/ktx2.py wrap).
//
// The DDS files of the given folders (and a corpus the tool makes itself) are described and decoded by both
// readers and compared; the pixel services and the writers run on pictures the tool makes. Exit code 0 when
// nothing differs, 1 when something does, 2 on a bad command line.
#include "check.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <objbase.h>

namespace fs = std::filesystem;

namespace check
{
void Report::compared(const std::string& check, bool same, const std::string& detail)
{
    Counter& counter = counters[check];
    ++counter.compared;
    if (same)
        return;
    ++counter.different;
    if (differences.size() < 300)
        differences.push_back("[" + check + "] " + detail);
    else
        ++suppressed;
}

void Report::known(const std::string& check, const std::string& detail)
{
    Counter& counter = counters[check];
    ++counter.compared;
    ++counter.known;
    if (notes.size() < 400)
        notes.push_back("(known) [" + check + "] " + detail);
}

void Report::note(const std::string& line)
{
    if (notes.size() < 400)
        notes.push_back(line);
}
}  // namespace check

namespace
{
std::vector<uint8_t> read_file(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
}

bool is_dds(const fs::path& path)
{
    std::string ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return ext == ".dds";
}
}  // namespace

int main(int argc, char** argv)
{
    using namespace check;

    bool verbose = false;
    std::string only;
    size_t sample = 0;
    std::vector<fs::path> roots;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--verbose")
            verbose = true;
        else if (arg == "--only" && i + 1 < argc)
            only = argv[++i];
        else if (arg == "--sample" && i + 1 < argc)
            sample = static_cast<size_t>(std::atoi(argv[++i]));
        else if (arg.rfind("--", 0) == 0)
        {
            std::fprintf(stderr, "unknown option %s\n", arg.c_str());
            return 2;
        }
        else
            roots.emplace_back(arg);
    }

    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
    {
        std::fprintf(stderr, "COM could not be initialised\n");
        return 2;
    }

    Report report;
    report.verbose = verbose;
    const auto started = std::chrono::steady_clock::now();
    const auto want = [&](const char* part) { return only.empty() || only == part; };

    size_t real_files = 0;
    size_t synthetic_files = 0;
    if (want("dds"))
    {
        std::vector<fs::path> files;
        for (const fs::path& root : roots)
        {
            std::error_code error;
            if (fs::is_regular_file(root, error))
                files.push_back(root);
            else
                for (const auto& entry : fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, error))
                    if (entry.is_regular_file() && is_dds(entry.path()))
                        files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());
        if (sample && files.size() > sample)
        {
            // Evenly spread, so the sample covers every folder.
            std::vector<fs::path> picked;
            for (size_t i = 0; i < sample; ++i)
                picked.push_back(files[i * files.size() / sample]);
            files.swap(picked);
        }

        for (const fs::path& file : files)
        {
            DdsCase item{ file.generic_string(), read_file(file), true };
            const size_t before = report.differences.size();
            compare_dds(item, report);
            ++real_files;
            if (verbose)
                std::printf("file %s: %s\n", item.name.c_str(), report.differences.size() == before ? "same" : "DIFFERENT");
        }

        const std::vector<DdsCase> corpus = synthetic_corpus();
        for (const DdsCase& item : corpus)
            compare_dds(item, report);
        synthetic_files = corpus.size();
    }
    size_t ktx2_files = 0;
    if (want("ktx2"))
        for (const fs::path& root : roots)
        {
            std::error_code error;
            for (const auto& entry : fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, error))
            {
                fs::path dds = entry.path();
                if (!entry.is_regular_file() || dds.extension() != ".ktx2" || !fs::exists(dds.replace_extension(".dds")))
                    continue;
                compare_ktx2(entry.path().generic_string(), read_file(dds), read_file(entry.path()), report);
                ++ktx2_files;
            }
        }
    if (want("pixels"))
        check_pixels(report);
    if (want("writers"))
        check_writers(report);

    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    std::printf("image_check: %zu real DDS files, %zu made ones, %zu KTX2 pairs, %.1f s\n", real_files, synthetic_files,
        ktx2_files, seconds);
    size_t different = 0;
    for (const auto& [name, counter] : report.counters)
    {
        std::printf("  %-18s compared %7zu  different %5zu  documented %5zu\n", name.c_str(), counter.compared, counter.different,
            counter.known);
        different += counter.different;
    }
    if (!report.formats.empty())
    {
        std::printf("formats met (%zu):", report.formats.size());
        for (const auto& [name, count] : report.formats)
            std::printf(" %s=%zu", name.c_str(), count);
        std::printf("\n");
    }
    size_t shown = 0;
    for (const std::string& line : report.notes)
        if (verbose || shown++ < 60)
            std::printf("  note: %s\n", line.c_str());
    for (const std::string& line : report.differences)
        std::printf("  DIFF: %s\n", line.c_str());
    if (report.suppressed)
        std::printf("  ... and %zu more differences\n", report.suppressed);
    std::printf("result: %s (%zu differences)\n", different ? "DIFFERENCES FOUND" : "no differences", different);

    CoUninitialize();
    return different ? 1 : 0;
}
