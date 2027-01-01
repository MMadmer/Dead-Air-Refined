// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The small types the world and the program speak through: a body's frame, a file's place in an archive, the settings of the
// picture.

#include "xrCore/xrCore.h"

#include "Common/world/ControlIntent.h"
#include "Common/world/MotionTarget.h"
#include "Common/world/ObjectHandle.h"

#include "xrEngine/device.h"
#include "xrEngine/EventAPI.h"
#include "xrEngine/IInputReceiver.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/PictureSettings.h"
#include "xrEngine/xr_ioc_cmd.h"

#include "check.h"

#include <filesystem>
#include <fstream>

TEST(world, body_frame_keeps_its_axes_square)
{
    tests::Random random;
    for (int i = 0; i < 1000; ++i)
    {
        BodyFrame frame;
        for (int turn = 0; turn < 5; ++turn)
        {
            Fvector up{random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f)};
            if (up.square_magnitude() < 0.01f)
                continue;
            frame.turn_to(up.normalize());
            CHECK_NEAR(frame.up.dotproduct(frame.forward), 0.f, 1e-4f);
            CHECK_NEAR(frame.right().magnitude(), 1.f, 1e-3f);
            const Fvector v{random(-9.f, 9.f), random(-9.f, 9.f), random(-9.f, 9.f)};
            CHECK_NEAR(frame.height(frame.flat(v)), 0.f, 1e-3f);
        }
    }
    // On the ground the frame is the world's.
    const BodyFrame ground;
    const Fvector v{1.f, 2.f, 3.f};
    CHECK(ground.height(v) == 2.f && ground.flat(v).similar(Fvector{1.f, 0.f, 3.f}));
    CHECK(ground.right().similar(Fvector{1.f, 0.f, 0.f}));
}

TEST(world, the_index_of_an_archive_goes_with_the_archive)
{
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / "grizzly_tests_indices";
    fs::remove_all(folder);
    fs::create_directories(folder);
    const auto index = [&](pcstr name, u32 version, const fs::path& archive) {
        const u32 head[2]{ 0x31494656, version };
        std::ofstream(folder / name, std::ios::binary).write(reinterpret_cast<pcstr>(head), sizeof(head))
            << archive.string() << '\0' << "entries";
    };
    const fs::path archive = folder / "there.xdb0";
    std::ofstream(archive) << "archive";
    index("vfs-index-00000001.cache", 6, archive);
    index("vfs-index-00000002.cache", 6, folder / "gone.xdb0");
    index("vfs-index-00000003.cache", 5, archive); // no path in it
    std::ofstream(folder / "vfs-index-00000004.cache") << "?";
    std::ofstream(folder / "user.ltx") << "vfs-index-";

    CLocatorAPI::delete_orphan_indices((folder / "").string().c_str());

    CHECK(fs::exists(folder / "vfs-index-00000001.cache"));
    CHECK(!fs::exists(folder / "vfs-index-00000002.cache"));
    CHECK(!fs::exists(folder / "vfs-index-00000003.cache"));
    CHECK(!fs::exists(folder / "vfs-index-00000004.cache"));
    CHECK(fs::exists(folder / "user.ltx") && fs::exists(archive));
    fs::remove_all(folder);
    CLocatorAPI::delete_orphan_indices(folder.string().c_str()); // of no folder at all
}

TEST(world, a_changed_setting_of_the_picture_is_named)
{
    CConsole* const engines = std::exchange(Console, xr_new<CConsole>());
    {
        int quality = 1, occlusion = 1, density = 3, volume = 5;
        CCC_Integer commands[]{
            {"r2_sun_quality", &quality, 0, 9},
            {"r__rtao", &occlusion, 0, 9},
            {"r__detail_density", &density, 0, 9}, // the grass follows it by itself
            {"snd_volume", &volume, 0, 9}, // no setting of the picture
        };
        for (CCC_Integer& command : commands)
            Console->AddCommand(&command);

        const xr_vector<pcstr> of_renderer{"r__rtao", "r2_sun_quality"};
        PictureSettings settings;
        CHECK(!settings.Changed().empty());
        settings.Remember(of_renderer);
        CHECK(settings.Changed().empty());

        density = 4;
        volume = 0;
        CHECK(settings.Changed().empty());

        occlusion = 2;
        CHECK(settings.Changed() == "r__rtao");
        quality = 2;
        CHECK(settings.Changed() == "r__rtao, r2_sun_quality");

        occlusion = 1;
        quality = 1;
        CHECK(settings.Changed().empty());

        quality = 2;
        settings.Remember(of_renderer);
        CHECK(settings.Changed().empty());
    }
    xr_delete(Console);
    Console = engines;
}
