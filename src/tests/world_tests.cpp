// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrCore/xrCore.h"

#include "Common/world/ControlIntent.h"
#include "Common/world/MotionTarget.h"
#include "Common/world/ObjectHandle.h"

#include "check.h"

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
