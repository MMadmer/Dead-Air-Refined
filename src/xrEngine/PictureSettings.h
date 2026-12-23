// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

// What the picture's console settings (r_*, rs_*, vid_*) said when the renderer's targets were last made. The settings
// the game's scripts drive in play do not count: every frame, or the loading of a level, reads them itself.
class PictureSettings
{
public:
    void Remember();

    // The names of those that say something else now; empty when the targets still answer every one of them.
    [[nodiscard]] xr_string Changed() const;

private:
    xr_vector<std::pair<xr_string, xr_string>> m_values; // the name and the value, in the console's order
};
