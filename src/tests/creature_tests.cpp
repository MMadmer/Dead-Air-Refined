// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The heading and the pitch a creature is drawn with between its updates.
#include "xrCore/xrCore.h"
#include "xrGame/creature/creature_pose.h"

#include "check.h"

#include <bit>
#include <string>

TEST(creature, the_drawn_turn)
{
    tests::Random random;
    std::string text;
    for (int round = 0; round < 40; ++round)
    {
        u32 now = 1000 + random.below(100000), last_update = now;
        float yaw = random(-PI, PI), pitch = 0.f;
        CCreaturePose pose;
        pose.reset(now, yaw, pitch);
        const u32 interval = 100 + random.below(150);
        for (int frame = 0; frame < 80; ++frame)
        {
            now += random.below(20) ? 4 + random.below(30) : 60 + random.below(300);
            if (now - last_update >= interval)
            {
                // The scheduler reaches the creature somewhere within the frame.
                last_update = now;
                yaw = angle_normalize_signed(yaw + random(-1.5f, 1.5f));
                pitch = clampr(pitch + random(-.3f, .3f), -1.f, 1.f);
                pose.add(now + random.below(12), yaw, pitch);
            }
            pose.update(now + random.below(3));
            char line[48];
            snprintf(line, sizeof(line), "%08x %08x\n", std::bit_cast<u32>(pose.yaw()), std::bit_cast<u32>(pose.pitch()));
            text += line;
        }
    }
    tests::golden("creature/drawn_turn.txt", text);
}
