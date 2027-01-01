// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The data of the engine (xrCore/Tuning.h) for the programs that start no game: what the tree holds in configs\engine.
#pragma once

class CInifile;

namespace tests
{
// Reads every table once and answers whether nothing was missing; what was is printed.
bool read_engine_data();
// The settings the tables were read from.
const CInifile& engine_data();
} // namespace tests
