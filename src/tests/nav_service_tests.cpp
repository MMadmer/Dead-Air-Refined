// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The questions of the way (xrNav/Service.h): what becomes of one that is asked anew, given up, failed or left behind.
#include "xrCore/xrCore.h"

#include "check.h"

#include "xrNav/Service.h"

#include <algorithm>
#include <memory>
#include <vector>

namespace
{
using Nav::Outcome;
using Nav::State;
using Nav::Ticket;

std::vector<Nav::Agent*> g_working;

// One frame: the workers do what was asked for, and the game takes it.
void frame(Nav::Service& service, u32 now)
{
    std::vector<Nav::Agent*> agents;
    agents.swap(g_working);
    for (Nav::Agent* agent : agents)
        agent->work();
    service.deliver(now);
}

Nav::Service::Workers workers()
{
    g_working.clear();
    return {[](Nav::Agent& agent, const void*) { g_working.push_back(&agent); },
        [](Nav::Agent& agent) { std::erase(g_working, &agent); }};
}

class Walker final : public Nav::Agent
{
public:
    using Agent::Agent;

    Outcome next{Outcome::Found};
    u32 slices{1}; // of one question
    int done{}, begun{};
    std::vector<Outcome> answers;
    bool asks_again{};

private:
    Outcome solve(bool begins) override
    {
        if (begins)
        {
            done = 0;
            ++begun;
        }
        return u32(++done) < slices ? Outcome::More : next;
    }
    void answer(Outcome outcome) override
    {
        answers.push_back(outcome);
        if (asks_again)
            ask(this, 0);
    }
};
} // namespace

TEST(nav, a_question_is_answered_in_the_frame_it_was_asked_in)
{
    Nav::Service service(workers());
    Walker walker(service, {});
    CHECK(!walker.waits() && service.state(walker.ticket()) == State::None);
    CHECK(walker.ask(&walker, 0));
    const Ticket ticket = walker.ticket();
    CHECK(walker.waits() && service.state(ticket) == State::Queued && walker.answers.empty());
    frame(service, 0);
    CHECK(!walker.waits() && service.state(ticket) == State::Found && walker.answers.size() == 1);
    frame(service, 0);
    CHECK(walker.answers.size() == 1);
}

TEST(nav, the_last_question_counts)
{
    Nav::Service service(workers());
    Walker walker(service, {});
    walker.ask(&walker, 0);
    const Ticket first = walker.ticket();
    walker.ask(&walker, 0);
    CHECK(g_working.size() == 1, "%zu workers for one creature", g_working.size());
    CHECK(service.state(first) == State::None && service.state(walker.ticket()) == State::Queued);
    frame(service, 0);
    CHECK(walker.begun == 1 && walker.answers.size() == 1);

    // A question put in the place of one half answered begins anew.
    walker.slices = 3;
    walker.ask(&walker, 0);
    frame(service, 0);
    CHECK(service.state(walker.ticket()) == State::Running && walker.done == 1);
    walker.ask(&walker, 0);
    CHECK(g_working.size() == 1 && service.state(walker.ticket()) == State::Queued);
    frame(service, 0);
    CHECK(walker.begun == 3 && walker.done == 1);
    frame(service, 0);
    frame(service, 0);
    CHECK(walker.answers.size() == 2 && service.state(walker.ticket()) == State::Found);
}

TEST(nav, a_question_asked_when_the_work_is_done_already_is_worked_on)
{
    Nav::Service service(workers());
    Walker walker(service, {});
    walker.ask(&walker, 0);
    g_working.clear();
    walker.work();
    walker.ask(&walker, 0);
    service.deliver(0);
    CHECK(walker.answers.empty() && walker.waits());
    frame(service, 0);
    CHECK(walker.begun == 2 && walker.answers.size() == 1 && !walker.waits());
}

// Begun on the game thread, which had no time for all of it.
TEST(nav, a_question_begun_elsewhere_is_gone_on_with)
{
    Nav::Service service(workers());
    Walker walker(service, {.failures = 1, .rest = 1000});
    walker.slices = 3;
    walker.done = walker.begun = 1;
    walker.count(false, 0);
    CHECK(!walker.ask(&walker, 0));
    walker.carry_on(&walker);
    CHECK(walker.waits() && walker.is_under_way() && service.state(walker.ticket()) == State::Running);
    frame(service, 0);
    CHECK(walker.is_under_way() && walker.answers.empty());
    frame(service, 0);
    CHECK(walker.begun == 1 && walker.answers.size() == 1 && !walker.is_under_way() && !walker.waits());

    // In the place of one that is waiting, which is not answered any more.
    walker.slices = 1;
    walker.ask(&walker, 0);
    CHECK(!walker.is_under_way());
    walker.slices = 2;
    walker.done = 1;
    walker.carry_on(&walker);
    CHECK(g_working.size() == 1, "%zu workers for one creature", g_working.size());
    frame(service, 0);
    CHECK(walker.begun == 1 && walker.answers.size() == 2 && g_working.empty());
}

TEST(nav, a_question_given_up_is_never_answered)
{
    Nav::Service service(workers());
    Walker walker(service, {});
    walker.ask(&walker, 0);
    walker.give_up();
    CHECK(g_working.empty() && !walker.waits());
    frame(service, 0);
    CHECK(walker.answers.empty());

    walker.slices = 2;
    walker.ask(&walker, 0);
    frame(service, 0);
    walker.give_up();
    CHECK(g_working.empty() && !walker.waits());
    frame(service, 0);
    CHECK(walker.answers.empty());
    CHECK(walker.ask(&walker, 0));
    frame(service, 0);
    frame(service, 0);
    CHECK(walker.answers.size() == 1);
}

TEST(nav, who_goes_away_takes_the_question_along)
{
    Nav::Service service(workers());
    auto walker = std::make_unique<Walker>(service, Nav::Patience{});
    walker->slices = 2;
    walker->ask(walker.get(), 0);
    const Ticket queued = walker->ticket();
    frame(service, 0);
    CHECK(service.state(queued) == State::Running);
    walker.reset();
    CHECK(g_working.empty() && service.state(queued) == State::None);
    // Its place goes to another, its ticket does not.
    Walker other(service, {});
    CHECK(other.ticket().slot == queued.slot && !(other.ticket() == queued));
    other.ask(&other, 0);
    CHECK(service.state(queued) == State::None && service.state(other.ticket()) == State::Queued);
    frame(service, 0);
    CHECK(other.answers.size() == 1);
}

TEST(nav, who_fails_rests_and_is_heard_again)
{
    Nav::Service service(workers());
    Walker walker(service, {.failures = 1, .rest = 2000});
    walker.next = Outcome::NoWay;
    walker.ask(&walker, 100);
    frame(service, 100);
    CHECK(service.state(walker.ticket()) == State::Failed && walker.answers.back() == Outcome::NoWay);
    CHECK(!walker.ask(&walker, 100) && !walker.ask(&walker, 2099) && !walker.waits());
    walker.forget_failures(); // whatever it asks for
    CHECK(!walker.ask(&walker, 2099));
    CHECK(walker.ask(&walker, 2100) && walker.waits());
    walker.next = Outcome::Found;
    frame(service, 2100);
    CHECK(walker.ask(&walker, 2100));

    // A way that does not fit is no failed search.
    walker.next = Outcome::Unfit;
    frame(service, 2100);
    CHECK(service.state(walker.ticket()) == State::Failed && walker.ask(&walker, 2100));
}

TEST(nav, failures_are_of_the_question)
{
    Nav::Service service(workers());
    Walker walker(service, {.failures = 3, .rest = 500, .of_the_question = true});
    walker.next = Outcome::NoWay;
    // The clock of a long session runs over.
    const u32 start = u32(-200);
    for (int i = 0; i < 3; ++i)
    {
        CHECK(walker.ask(&walker, start));
        frame(service, start);
    }
    CHECK(!walker.ask(&walker, start) && !walker.ask(&walker, start + 499));
    CHECK(walker.ask(&walker, start + 500));
    frame(service, start + 500);
    CHECK(!walker.ask(&walker, start + 501));
    walker.forget_failures();
    CHECK(walker.ask(&walker, start + 501));
}

TEST(nav, an_answer_may_ask_the_next_question)
{
    Nav::Service service(workers());
    Walker one(service, {}), other(service, {});
    one.asks_again = true;
    one.ask(&one, 0);
    other.ask(&other, 0);
    frame(service, 0);
    CHECK(one.answers.size() == 1 && other.answers.size() == 1 && one.waits() && !other.waits());
    one.asks_again = false;
    frame(service, 0);
    CHECK(one.answers.size() == 2 && !one.waits());
}
