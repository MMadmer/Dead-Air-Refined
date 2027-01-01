// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "FileLayers.h"

namespace
{
FileLayers s_game_alone;
FileLayers* s_layers = &s_game_alone;
} // namespace

FileLayers& file_layers() { return *s_layers; }
void set_file_layers(FileLayers& layers) { s_layers = &layers; }
