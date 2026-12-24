// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The start of the engine's services (xrEngine/Start/EngineServices.h): each after what it needs, ended before it, and the
// engine's own table can be started.

#include "xrCore/xrCore.h"

#include "xrEngine/Start/EngineServices.h"

#include "check.h"

#include <chrono>
#include <thread>

namespace
{
using namespace xray::start;

std::mutex told_lock;
xr_vector<xr_string> told;

template <char Name>
void up()
{
    std::lock_guard guard(told_lock);
    told.push_back(xr_string("+") + Name);
}

template <char Name>
void slowly_up()
{
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    up<Name>();
}

template <char Name>
void down()
{
    std::lock_guard guard(told_lock);
    told.push_back(xr_string("-") + Name);
}

size_t when(pcstr what)
{
    return size_t(std::find(told.begin(), told.end(), what) - told.begin());
}

bool refused_over(const std::span<const Service> services, pcstr words)
{
    Host host;
    const xr_string refusal = host.build(services);
    return refusal.find(words) != xr_string::npos;
}
} // namespace

TEST(start, services_come_up_after_what_they_need_and_go_before_it)
{
    constexpr Service services[]{
        {"d", {"b", "c"}, &up<'d'>, &down<'d'>},
        {"a", {}, &up<'a'>, &down<'a'>},
        {"b", {"a"}, &slowly_up<'b'>, &down<'b'>, Lane::Beside},
        {"c", {"a"}, &up<'c'>, &down<'c'>},
        {"e", {"b"}, &up<'e'>, &down<'e'>, Lane::Beside},
        {"nothing to do", {"e"}},
    };
    for (int round = 0; round < 20; ++round)
    {
        told.clear();
        Host host;
        CHECK(host.build(services).empty());
        host.start();
        CHECK(told.size() == 5);
        CHECK(when("+a") < when("+b") && when("+a") < when("+c"));
        CHECK(when("+b") < when("+d") && when("+c") < when("+d") && when("+b") < when("+e"));

        const xr_vector<xr_string> came = told;
        told.clear();
        host.stop();
        CHECK(told.size() == came.size());
        for (size_t i = 0; i < came.size(); ++i)
            CHECK(told[i].substr(1) == came[came.size() - 1 - i].substr(1));
        host.stop();
        CHECK(told.size() == came.size());
    }
}

TEST(start, what_waits_for_a_service_beside_does_not_hold_the_others)
{
    constexpr Service services[]{
        {"a", {}, &slowly_up<'a'>, nullptr, Lane::Beside},
        {"b", {"a"}, &up<'b'>},
        {"c", {}, &up<'c'>},
        {"d", {"c"}, &up<'d'>},
    };
    told.clear();
    Host host;
    CHECK(host.build(services).empty());
    host.start();
    CHECK(when("+c") < when("+d") && when("+d") < when("+b") && when("+a") < when("+b"));
}

TEST(start, a_table_that_cannot_be_started_is_refused)
{
    constexpr Service twice[]{{"a"}, {"b"}, {"a"}};
    CHECK(refused_over(twice, "two services are called 'a'"));

    constexpr Service unknown[]{{"a"}, {"b", {"a", "x"}}};
    CHECK(refused_over(unknown, "'b' needs 'x', which is no service"));

    constexpr Service circle[]{{"a"}, {"b", {"a", "d"}}, {"c", {"b"}}, {"d", {"c"}}, {"e", {"d"}}};
    CHECK(refused_over(circle, "'b' needs 'd' needs 'c' needs 'b'"));

    constexpr Service itself[]{{"a", {"a"}}};
    CHECK(refused_over(itself, "'a' needs 'a'"));
}

TEST(start, the_engines_own_table_can_be_started)
{
    Host host;
    const xr_string refusal = host.build(engine_services(""));
    CHECK(refusal.empty(), "%s", refusal.c_str());
}
