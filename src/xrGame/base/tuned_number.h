// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

class CInifile;

// A number of a section that a mod may set (docs/dead-air/MODDING.md, "How the player handles"). Without the key it is `usual`,
// as it is for what is no number; what lies outside the range is held at its end. Either is told in the log once.
float tuned_number(const CInifile& ini, pcstr section, pcstr key, float usual, float least, float most);
