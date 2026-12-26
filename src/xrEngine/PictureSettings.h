// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

// What the settings the window, the swap chain and the renderer's targets are made from said when they were last made.
// Every other setting of the picture is read by the frame itself and needs no reset.
class PictureSettings
{
public:
    void Remember();

    // The names of those that say something else now; empty when the targets still answer every one of them.
    [[nodiscard]] xr_string Changed() const;

private:
    xr_vector<xr_string> m_values; // in the order of the list, empty for a command there is none of
};
