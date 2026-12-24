// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Which name a module may go by (docs/dead-air/XMS_ARCHITECTURE.md) and what the next start does with the staged ones: a
// removal or an update touches the folders of its own module alone.
#include "xrCore/xrCore.h"
#include "xrCore/XMS/xms_core.h"

#include "check.h"

#include <filesystem>
#include <fstream>
#include <string>

namespace
{
namespace fs = std::filesystem;

fs::path modules() { return tests::scratch_path() / "modules"; }

void write(const fs::path& path, const std::string& text)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

std::string manifest(const std::string& id, const std::string& version = "1.0.0")
{
    return "[module]\nid = " + id + "\nname = " + id + "\nversion = " + version + "\n";
}

void stage(const std::string& id, const std::string& folder, const std::string& action)
{
    write(modules() / ".staged" / id / "ready.ltx", "[staged]\nid = " + id + "\nversion = 2.0.0\nroot = modules\nfolder = " + folder + "\naction = " + action + "\n");
}

// The start of a game with modules and what is staged for them.
void start()
{
    [[maybe_unused]] static const bool once = [] {
        write(modules() / "kept" / "mod.ltx", manifest("kept"));
        write(modules() / "updated" / "mod.ltx", manifest("updated"));
        write(modules() / "dots" / "mod.ltx", manifest(".."));
        write(modules() / "ending" / "mod.ltx", manifest("ending."));
        write(modules() / "Broken Id" / "mod.ltx", manifest("Broken Id!"));
        write(modules() / "replaced" / "mod.ltx", manifest("another"));

        write(modules() / ".staged" / "updated" / "payload" / "mod.ltx", manifest("updated", "2.0.0"));
        stage("updated", "updated", "update");
        stage("broken id", "Broken Id", "remove");
        stage("replaced", "replaced", "remove");
        write(modules() / ".staged" / "ending" / "payload" / "mod.ltx", manifest("ending", "2.0.0"));
        for (const char* folder : {"gamedata", "appdata"})
            fs::create_directories(tests::scratch_path() / folder);
        tests::start_file_system();
        return true;
    }();
}
} // namespace

TEST(staging, an_id_is_no_path)
{
    for (const char* id : {"a", "author.mod", "under_score-dash.2", "_x", "x-", ".hidden", "ending."})
        CHECK(XMS::ValidModuleId(id), "%s", id);
    for (const char* id : {"", ".", "..", "...", "xms.save", "Upper", "a b", "a/b", "a\\b", "..\\a", "a:b"})
        CHECK(!XMS::ValidModuleId(id), "%s", id);
    for (const char* name : {"a", "author.mod", ".hidden", "Broken Id"})
        CHECK(XMS::ValidFolderName(name), "%s", name);
    for (const char* name : {"", ".", "..", "...", "ending.", "ending ", "a/b", "a\\b", "a:b", "a;b"})
        CHECK(!XMS::ValidFolderName(name), "%s", name);
}

TEST(staging, the_next_start_moves_what_is_staged)
{
    start();
    const XMS::Module* updated = XMS::FindModule("updated");
    CHECK(updated && updated->version == "2.0.0" && !updated->disabled);
    CHECK(!fs::exists(modules() / ".staged" / "updated"));
    CHECK(!fs::exists(modules() / "Broken Id") && !XMS::FindModule("broken id"), "a module without a valid id is removed by its folder");
    CHECK(fs::exists(modules() / "replaced" / "mod.ltx") && XMS::FindModule("another"), "another module in the folder stays");
    CHECK(!fs::exists(modules() / ".staged" / "replaced"));
}

TEST(staging, a_module_whose_id_names_no_folder_is_left_where_it_is)
{
    start();
    const XMS::Module* dots = XMS::FindModule("dots");
    CHECK(dots && dots->disabled && !XMS::FindModule(".."), "dots are no id: the module goes by its folder and stays off");
    const XMS::Module* ending = XMS::FindModule("ending.");
    CHECK(ending && !ending->disabled);

    xr_string error;
    CHECK(!XMS::StageRemoval("ending.", error) && !error.empty());
    CHECK(!XMS::MarkStagedReady("ending.", "2.0.0", error));
    CHECK(!XMS::MarkStagedInstall("other.", "1.0.0", error) && !XMS::MarkStagedInstall("..", "1.0.0", error));
    XMS::DiscardStaged("ending.");
    XMS::DiscardStaged("..");
    CHECK(fs::exists(modules() / ".staged" / "ending" / "payload" / "mod.ltx"), "what is staged for another module stays");
    CHECK(fs::exists(modules() / "kept" / "mod.ltx"));
}

TEST(staging, a_removal_waits_and_is_taken_back)
{
    start();
    xr_string error;
    for (const char* id : {"kept", "dots"})
    {
        CHECK(XMS::StageRemoval(id, error), "%s: %s", id, error.c_str());
        CHECK(XMS::StagedAction(id) == "remove", "%s", id);
        XMS::DiscardStaged(id);
        CHECK(XMS::StagedAction(id).empty() && fs::exists(modules() / id / "mod.ltx"), "%s", id);
    }
}
