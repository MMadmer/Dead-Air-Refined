// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The bench of a technician with nobody at it, for the table of screens: a tree in every state, one of a mod that is
// too large, a thing without upgrades, an empty bench and the questions.
#pragma once

class CUIWindow;

CUIWindow* make_bench();
CUIWindow* make_bench_large();
CUIWindow* make_bench_plain();
CUIWindow* make_bench_empty();
CUIWindow* make_bench_install();
CUIWindow* make_bench_repair();
CUIWindow* make_bench_refusal();
