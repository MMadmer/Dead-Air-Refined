// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The sound engine at a desk (docs/dead-air/SOUND.md, "The check without a device"): scenes written as text are played
// into WAVE files and numbers, and the sounds of a game or a folder are measured one by one.

#include "xrCore/xrCore.h"
#include "xrCore/Platform/System.h"

#include "Audit.h"

#include "Include/xrAPI/xrAPI.h"
#include "tests/engine_data.h"
#include "tests/sound/SoundScene.h"
#include "xrEngine/EngineAPI.h"
#include "xrSound/Sound.h"
#include "xrSound/SoundCatalog.h"
#include "xrSound/SoundFile.h"

#include <filesystem>

// The engine's own is the program's, which this one is not.
EngineGlobalEnvironment GEnv{};

namespace
{
namespace fs = std::filesystem;
using namespace sound_check;

int usage()
{
    puts("GrizzlySound - the sound engine without a device\n"
         "\n"
         "  GrizzlySound play <scene.ltx>... [--output headphones|stereo|quad|5.1|7.1] [--wave <folder>]\n"
         "      plays scenes and prints what they sound like\n"
         "  GrizzlySound listen <scene.ltx>...\n"
         "      plays scenes aloud, on the system's device and with the mixer's thread\n"
         "  GrizzlySound check <folder>\n"
         "      plays every scene of a folder twice: both must be the same and what the scene expects\n"
         "  GrizzlySound list [<part of a name>]\n"
         "      every sound with its length, parameters and loudness, a row of tab-separated values each\n"
         "  GrizzlySound audit [<part of a name>]\n"
         "      every sound as it is heard beside the listener, at its distance and far away, held to its rule: a row each\n"
         "\n"
         "  --sounds <folder>   the .ogg files the scenes name; without it the folder of the first scene\n"
         "  --game <fsgame.ltx> the sounds of an installed game instead; nothing is written there\n"
         "  --share <i>/<n>     of an audit every n-th sound, from the i-th on, for n programs at a time\n"
         "  --tables <folder>   the game's tables of the mix and of the rules, when they are not the installed game's");
    return 2;
}

int play_scenes(const std::vector<std::string>& scenes, const std::string& output, const std::string& wave)
{
    int failed = 0;
    for (const std::string& scene : scenes)
    {
        Recording recording;
        Cost cost;
        if (!play(scene.c_str(), recording, cost, output))
        {
            printf("%s: cannot be played\n", scene.c_str());
            ++failed;
            continue;
        }
        const std::string name = fs::path(scene).stem().string();
        printf("%s: %s", name.c_str(), text(measure(recording), recording).c_str());
        printf("a second takes the engine %.2f ms, %.2f ms its longest update, %u rays, and the mixer %.2f ms; %u voices at "
               "most\n\n",
            cost.engine_ms, cost.longest_ms, cost.rays, cost.mixer_ms, cost.voices);
        if (wave.empty())
            continue;
        fs::create_directories(wave);
        const std::string path = (fs::path(wave) / (name + (output.empty() ? "" : "_" + output) + ".wav")).string();
        if (!write_wave(path, recording))
        {
            printf("%s cannot be written\n", path.c_str());
            ++failed;
        }
    }
    return failed ? 1 : 0;
}

int listen_to_scenes(const std::vector<std::string>& scenes)
{
    int failed = 0;
    for (const std::string& scene : scenes)
    {
        CSound_stats stats{};
        if (listen(scene.c_str(), stats))
            printf("%s: at the end %u voices, %u of them from streams; %u streams ran dry, %u voices were cut off; a look "
                   "of the mixer took %.2f ms at most\n",
                scene.c_str(), stats._rendered, stats._streams, stats._dry, stats._cut, stats._mixer_longest);
        else
        {
            printf("%s: cannot be played\n", scene.c_str());
            ++failed;
        }
    }
    return failed ? 1 : 0;
}

int check(const std::string& folder)
{
    std::vector<fs::path> scenes;
    for (const auto& entry : fs::directory_iterator(folder))
        if (entry.path().extension() == ".ltx")
            scenes.push_back(entry.path());
    std::ranges::sort(scenes);
    int failed = 0;
    for (const fs::path& scene : scenes)
    {
        const std::string path = scene.string(), name = scene.stem().string();
        Recording first, second;
        Cost cost;
        std::vector<std::string> wrong;
        if (!play(path.c_str(), first, cost) || !play(path.c_str(), second, cost))
            wrong.push_back("cannot be played");
        else
        {
            wrong = unmet(path.c_str(), first, measure(first));
            if (first.samples != second.samples)
                wrong.push_back("the second time it sounds different");
        }
        printf("%s %s\n", wrong.empty() ? "  ok    " : "  FAILED", name.c_str());
        for (const std::string& line : wrong)
            printf("           %s\n", line.c_str());
        failed += wrong.empty() ? 0 : 1;
    }
    printf("%zu scenes, %d failed\n", scenes.size(), failed);
    return failed || scenes.empty() ? 1 : 0;
}

int list(const std::string& part)
{
    SoundCatalog catalog;
    FS_FileSet files;
    FS.file_list(files, "$game_sounds$", FS_ListFiles, "*.ogg");
    double describing = 0.;
    puts("sound\tseconds\trate\tchannels\tloudness\tloudest\ttrue peak\tvolume\tnear\tfar\theard by npc\ttype");
    for (const FS_File& file : files)
    {
        if (!part.empty() && file.name.find(part.c_str()) == xr_string::npos)
            continue;
        string_path path;
        FS.update_path(path, "$game_sounds$", file.name.c_str());
        SoundHeader header;
        SoundFile sound;
        CTimer timer;
        timer.Start();
        const bool described = catalog.describe(path, header);
        describing += timer.GetElapsed_sec();
        if (!described || !sound.open(path))
        {
            printf("%s\tcannot be played\n", file.name.c_str());
            continue;
        }
        Recording recording{ header.rate, header.channels };
        recording.samples.resize(size_t(header.frames) * header.channels);
        recording.samples.resize(size_t(sound.read(recording.samples.data(), header.frames)) * header.channels);
        // One shorter than the 400 ms loudness is told of is as loud as with silence after it.
        recording.samples.resize(std::max(recording.samples.size(), size_t(header.rate / 2) * header.channels));
        const Measurement m = measure(recording);
        printf("%s\t%.2f\t%u\t%u\t%.1f\t%.1f\t%.1f\t%.2f\t%.1f\t%.1f\t%.1f\t%08x\n", file.name.c_str(),
            double(header.frames) / header.rate, header.rate, header.channels, m.loudness, m.loudest, m.true_peak,
            header.base_volume, header.min_distance, header.max_distance, header.max_ai_distance, header.game_type);
    }
    fprintf(stderr, "%zu sounds, their headers read in %.0f ms\n", catalog.size(), describing * 1000.);
    return 0;
}
} // namespace

int main(int argc, char** argv)
{
    std::vector<std::string> words;
    std::string output, wave, sounds, game, tables, share;
    for (int i = 1; i < argc; ++i)
    {
        const std::string word = argv[i];
        std::string* option = word == "--output" ? &output :
            word == "--wave"                     ? &wave :
            word == "--sounds"                   ? &sounds :
            word == "--game"                     ? &game :
            word == "--tables"                   ? &tables :
            word == "--share"                    ? &share :
                                                   nullptr;
        if (!option)
            words.push_back(word);
        else if (++i < argc)
            *option = argv[i];
        else
            return usage();
    }
    const bool of_a_game = !words.empty() && (words[0] == "list" || words[0] == "audit");
    if (words.empty() || (!of_a_game && words.size() < 2))
        return usage();

    // (The engine takes a path with one kind of slash.)
    game = fs::path(game).make_preferred().string();

    // Nobody sits before it: a fatal error prints and ends the program.
    Platform::set_variable("GRIZZLY_UNATTENDED", "1");
    xrDebug::Initialize("-nodialogs");
    Core.Initialize("GrizzlySound", "-nodialogs -nolog -no_xms", !game.empty(), game.empty() ? nullptr : game.c_str());
    if (!tests::read_engine_data())
    {
        Core._destroy();
        return 1;
    }
    if (sounds.empty() && !of_a_game)
        sounds = words[0] == "check" ? words[1] : fs::path(words[1]).parent_path().string();
    use_sounds_of(sounds.c_str());
    use_tables_of(tables.c_str());

    const std::vector<std::string> rest(words.begin() + 1, words.end());
    const int code = words[0] == "play" ? play_scenes(rest, output, wave) :
        words[0] == "listen"            ? listen_to_scenes(rest) :
        words[0] == "check"             ? check(rest[0]) :
        words[0] == "list"              ? list(rest.empty() ? "" : rest[0]) :
        words[0] == "audit"             ? audit(rest.empty() ? "" : rest[0], share) :
                                          usage();
    Core._destroy();
    return code;
}
