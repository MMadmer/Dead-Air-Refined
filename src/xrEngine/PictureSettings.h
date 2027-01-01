// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

// What the settings the window and the renderer are made from said when they were last made. Every other setting of the picture
// is read by the frame itself and needs no reset.
class PictureSettings
{
public:
    // The renderer names its own (IRender::SettingsMadeFrom).
    void Remember(const xr_vector<pcstr>& of_renderer);

    // The names of those that say something else now; empty when the targets still answer every one of them.
    [[nodiscard]] xr_string Changed() const;

private:
    struct Setting
    {
        pcstr name;
        xr_string value; // empty for a command there is none of
    };
    xr_vector<Setting> m_made_from;
};
