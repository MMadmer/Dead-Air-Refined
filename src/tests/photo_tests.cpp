// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The photo mode without a game: how its camera flies, what the rows of its panel do, who holds the time and when the picture
// is taken.
#include "xrCore/xrCore.h"

#include "xrPhoto/Look.h"
#include "xrPhoto/Session.h"

#include "check.h"

namespace
{
using photo::Row;

struct Stage final : photo::World
{
    shared_str weathers[3]{"usual", "rain", "snow"}, poses[2]{"usual", "sits"};
    photo::Eye eye{.place = {1.f, 2.f, 3.f}, .fov = 60.f}, seen;
    float hour{12.f}, pace{-1.f};
    u32 weather{}, shots{};
    bool holds{true}, people{true}, fine_when_shot{};
    bool lamps[photo::Session::LampCount]{};
    photo::Stand stand;
    std::optional<Fvector> wall{Fvector{1.f, 2.f, 13.f}};

    bool Holds() const override { return holds; }
    photo::Eye Start() const override { return eye; }
    float Wide() const override { return 16.f / 9.f; }
    float Reach() const override { return 20.f; }
    Fvector Go(const photo::Eye& from, const Fvector& way, bool) override { return Fvector().add(from.place, way); }
    void Show(const photo::Eye& now) override { seen = now; }
    std::optional<Fvector> Meet(const Fvector&, const Fvector&) const override { return wall; }
    std::span<const shared_str> Weathers() const override { return weathers; }
    std::span<const shared_str> Poses() const override { return poses; }
    float Hour() const override { return hour; }
    void SetHour(float to) override { hour = to; }
    void SetWeather(u32 to) override { weather = to; }
    void SetPace(float to) override { pace = to; }
    void SetShown(photo::Cast who, bool shown) override
    {
        if (who == photo::Cast::People)
            people = shown;
    }
    bool CanPose() const override { return true; }
    void SetStand(const photo::Stand& to) override { stand = to; }
    void SetLamp(u32 lamp, const photo::Lamp* light) override { lamps[lamp] = light; }
    void Shoot() override
    {
        ++shots;
        fine_when_shot = photo::g_look.fine;
    }
};

constexpr float frame = 1.f / 60.f;

void pass(photo::Session& session, const photo::Hands& hands, int frames)
{
    for (int i = 0; i < frames; ++i)
        session.Frame(hands, frame);
}
} // namespace

TEST(photo, the_camera_flies_where_it_looks_and_stops_softly)
{
    photo::Eye eye;
    photo::Flight flight;
    Fvector gone{};
    for (int i = 0; i < 120; ++i)
        gone.add(flight.Fly(eye, {.way = {0.f, 0.f, 1.f}}, 3.f, frame));
    CHECK(gone.z > 5.f && gone.z < 6.f && fis_zero(gone.x) && fis_zero(gone.y), "%f %f %f", VPUSH(gone));
    const float coasting = flight.Fly(eye, {}, 3.f, frame).z;
    CHECK(coasting > 0.f && coasting < 3.f * frame, "%f", coasting);
    for (int i = 0; i < 120; ++i)
        gone = flight.Fly(eye, {}, 3.f, frame);
    CHECK(gone.square_magnitude() == 0.f, "%f", gone.z);
    // Two ways at once are not faster than one.
    for (int i = 0; i < 120; ++i)
        gone = flight.Fly(eye, {.way = {1.f, 1.f, 1.f}}, 3.f, frame);
    CHECK(gone.magnitude() <= 3.f * frame + EPS_L, "%f", gone.magnitude());
}

TEST(photo, the_camera_stays_within_reach_of_the_player)
{
    Stage stage;
    photo::Session session(stage);
    session.Step(Row::Speed, 100);
    pass(session, {.way = {0.f, 0.f, 1.f}, .fast = true}, 300);
    CHECK(fsimilar(stage.seen.place.distance_to(stage.eye.place), 20.f, 0.01f), "%f", stage.seen.place.distance_to(stage.eye.place));
    const Fvector edge = stage.seen.place;
    pass(session, {.way = {1.f, 0.f, 0.f}}, 60);
    CHECK(stage.seen.place.distance_to(stage.eye.place) < 20.01f && stage.seen.place.x > edge.x + 1.f, "%f", stage.seen.place.x);
    pass(session, {.way = {0.f, 0.f, -1.f}}, 60);
    CHECK(stage.seen.place.distance_to(stage.eye.place) < 19.f, "%f", stage.seen.place.distance_to(stage.eye.place));
}

TEST(photo, a_turn_goes_along_the_picture_and_slows_with_the_lens)
{
    const auto turned = [](float roll, float fov, Fvector2 drag)
    {
        photo::Eye eye{.roll = roll, .fov = fov};
        const photo::Eye before = eye;
        (void)photo::Flight().Fly(eye, {.drag = drag}, 1.f, frame);
        // Where what it looks at now was in the picture before.
        const Fmatrix was = before.Frame(), now = eye.Frame();
        return Fvector2{now.k.dotproduct(was.i), now.k.dotproduct(was.j)};
    };
    for (const float roll : {0.f, 0.6f, -1.2f, PI_DIV_2})
    {
        const Fvector2 right = turned(roll, 55.f, {0.1f, 0.f}), up = turned(roll, 55.f, {0.f, 0.1f});
        CHECK(std::abs(right.x - 0.1f) < 0.01f && std::abs(right.y) < 0.01f, "roll %f: right is %f %f", roll, right.x, right.y);
        CHECK(std::abs(up.y - 0.1f) < 0.01f && std::abs(up.x) < 0.01f, "roll %f: up is %f %f", roll, up.x, up.y);
    }
    CHECK(turned(0.f, 10.f, {0.1f, 0.f}).x < 0.02f, "%f", turned(0.f, 10.f, {0.1f, 0.f}).x);
}

TEST(photo, the_ray_of_the_middle_is_the_way_it_looks)
{
    const photo::Eye eye{.heading = 0.7f, .pitch = -0.3f, .roll = 0.4f, .fov = 40.f};
    CHECK(eye.Ray({0.5f, 0.5f}, 1.7f).similar(eye.Frame().k, 1e-4f), "");
    const Fvector right = eye.Ray({1.f, 0.5f}, 1.7f);
    const float across = right.dotproduct(eye.Frame().i) / right.dotproduct(eye.Frame().k);
    CHECK(std::abs(across - std::tan(deg2rad(20.f)) * 1.7f) < 1e-3f, "%f", across);
}

TEST(photo, the_time_stands_until_it_is_told_to_go)
{
    Stage stage;
    photo::Session session{stage};
    CHECK(stage.pace == 0.f, "%f", stage.pace);
    session.RunOrStop();
    CHECK(stage.pace == 1.f, "%f", stage.pace);
    session.Hasten(-1);
    CHECK(stage.pace == 0.5f, "%f", stage.pace);
    session.RunOrStop();
    CHECK(stage.pace == 0.f, "%f", stage.pace);
    // It goes on as it went last.
    session.RunOrStop();
    CHECK(stage.pace == 0.5f, "%f", stage.pace);
    session.NextPace();
    session.NextPace();
    CHECK(stage.pace == 0.1f, "round to the slowest, not to a stop: %f", stage.pace);
    session.Hasten(-1);
    session.Hasten(-1);
    CHECK(stage.pace == 0.f, "%f", stage.pace);

    session.Act(Row::Moment);
    CHECK(stage.pace == 1.f, "%f", stage.pace);
    pass(session, {}, 12);
    CHECK(stage.pace == 0.f, "a moment is over: %f", stage.pace);
}

TEST(photo, the_rows_step_wrap_and_say_what_they_hold)
{
    Stage stage;
    photo::Session session{stage};
    for (size_t i = 0; i < size_t(Row::Count); ++i)
    {
        const Row row = Row(i);
        const photo::RowInfo& about = photo::info(row);
        CHECK(about.id && *about.id, "row %zu", i);
        if (about.kind != photo::Kind::Scale)
            continue;
        session.SetShare(row, 1.f);
        CHECK(std::abs(session.ShareOf(row) - 1.f) < 1e-3f, "%s: %f", about.id, session.ShareOf(row));
        session.Step(row, 1);
        CHECK(session.ValueOf(row) <= about.most * 1.0001f, "%s: %f", about.id, session.ValueOf(row));
        session.SetShare(row, 0.5f);
        const float middle = session.ValueOf(row);
        session.Step(row, 1);
        session.Step(row, -1);
        CHECK(std::abs(session.ValueOf(row) - middle) < 1e-2f * std::max(1.f, std::abs(middle)), "%s: %f, %f", about.id, session.ValueOf(row), middle);
        CHECK(!session.WordsOf(row).text.empty(), "%s", about.id);
    }
    session.Reset();

    session.Step(Row::Weather, -1);
    CHECK(stage.weather == 2 && session.WordsOf(Row::Weather).text == "snow", "%u", stage.weather);
    session.Step(Row::Weather, 1);
    CHECK(stage.weather == 0, "%u", stage.weather);
    session.Step(Row::People, 1);
    CHECK(!stage.people, "");

    // The values of a lamp are its own.
    session.Step(Row::LampOn, 1);
    session.Step(Row::Lamp, 1);
    CHECK(stage.lamps[0] && !stage.lamps[1] && session.ValueOf(Row::LampOn) == 0.f, "");

    session.Reset();
    CHECK(stage.weather == 0 && stage.people && !stage.lamps[0], "");
}

TEST(photo, the_focus_is_taken_from_what_lies_at_the_point)
{
    Stage stage;
    photo::Session session{stage};
    CHECK(!session.Serves(Row::Focus), "everything is sharp");
    session.FocusAt({0.5f, 0.5f});
    CHECK(photo::g_look.aperture > 0.f && std::abs(photo::g_look.focus - 10.f) < 1e-3f, "%f", photo::g_look.focus);
    CHECK(session.Serves(Row::Focus), "");
    stage.wall.reset();
    session.FocusAt({0.5f, 0.2f});
    CHECK(photo::g_look.focus == photo::info(Row::Focus).most, "the sky: %f", photo::g_look.focus);
}

TEST(photo, a_picture_is_taken_once_from_a_camera_that_stands)
{
    Stage stage;
    {
        photo::Session session{stage};
        const photo::Hands forward{.way = {0.f, 0.f, 1.f}};
        pass(session, forward, 30);
        session.Shoot();
        session.Shoot();
        const Fvector place = session.Camera().place;
        int frames = 0;
        for (; session.Shooting() && frames < 60; ++frames)
            session.Frame(forward, frame);
        CHECK(stage.shots == 1 && session.Shots() == 1, "%u", stage.shots);
        CHECK(stage.fine_when_shot && !photo::g_look.fine, "");
        CHECK(frames > 3 && frames < 20, "%d frames", frames);
        CHECK(session.Camera().place.similar(place), "");
        pass(session, forward, 5);
        CHECK(!session.Camera().place.similar(place), "");
        stage.holds = false;
        CHECK(!session.Frame({}, frame), "nothing to photograph");
    }
    CHECK(!photo::g_look.on && photo::g_look.aperture == 0.f, "the look goes with the mode");
}
