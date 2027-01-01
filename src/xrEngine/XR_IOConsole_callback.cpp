////////////////////////////////////////////////////////////////////////////
// Module : XR_IOConsole_callback.cpp
// Created : 17.05.2008
// Author : Evgeniy Sokolov
// Description : Console`s callback functions class implementation
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "XR_IOConsole.h"
#include "ConsoleLists.h"

#include "xr_ioc_cmd.h"

int CConsole::InputCallback(ImGuiInputTextCallbackData* data)
{
    switch (data->EventFlag)
    {
    case ImGuiInputTextFlags_CallbackCompletion:
    {
        // Shift + Tab doesn't result in the callback call :(
        {
            shared_str out_str;

            IConsole_Command* cc = find_next_cmd(m_edit_string, out_str);
            if (cc && out_str.size())
            {
                data->CursorPos = 0;
                data->BufTextLen = 0;
                data->InsertChars(0, out_str.c_str(), out_str.c_str() + out_str.size());
            }
        }
        data->ClearSelection();
        break;
    }
    case ImGuiInputTextFlags_CallbackHistory:
    {
        const bool ctrl = ImGui::IsKeyDown(ImGuiMod_Ctrl);
        const bool alt = ImGui::IsKeyDown(ImGuiMod_Alt);

        if (ctrl && alt)
        {
            if (data->EventKey == ImGuiKey_UpArrow)
                Begin_tips();
            else if (data->EventKey == ImGuiKey_DownArrow)
                End_tips();
        }
        else if (alt)
        {
            if (data->EventKey == ImGuiKey_UpArrow)
                PageUp_tips();
            else if (data->EventKey == ImGuiKey_DownArrow)
                PageDown_tips();
        }
        else if (ctrl)
        {
            if (data->EventKey == ImGuiKey_UpArrow)
                Prev_cmd();
            else if (data->EventKey == ImGuiKey_DownArrow)
                Next_cmd();

            data->CursorPos = 0;
            data->BufTextLen = 0;
            data->InsertChars(0, m_edit_string);
        }
        else
        {
            if (data->EventKey == ImGuiKey_UpArrow)
                Prev_tip();
            else if (data->EventKey == ImGuiKey_DownArrow)
                Next_tip();

            data->CursorPos = 0;
            data->BufTextLen = 0;
            data->InsertChars(0, m_edit_string);
        }
        data->ClearSelection();
        break;
    }
    } // switch (data->EventFlag)
    return 0;
}

void CConsole::Prev_cmd() // SDL_SCANCODE_UP + Ctrl
{
    prev_cmd_history_idx();
    SelectCommand();
}

void CConsole::Next_cmd() // SDL_SCANCODE_DOWN + Ctrl
{
    next_cmd_history_idx();
    SelectCommand();
}

void CConsole::Prev_tip() // SDL_SCANCODE_UP
{
    if (xr_strlen(m_edit_string) == 0 || m_disable_tips)
    {
        prev_cmd_history_idx();
        SelectCommand();
        return;
    }
    prev_selected_tip();
}

void CConsole::Next_tip() // SDL_SCANCODE_DOWN + Ctrl
{
    if (xr_strlen(m_edit_string) == 0 || m_disable_tips)
    {
        next_cmd_history_idx();
        SelectCommand();
        return;
    }
    next_selected_tip();
}

void CConsole::Begin_tips()
{
    m_select_tip = 0;
    m_start_tip = 0;
}

void CConsole::End_tips()
{
    m_select_tip = int(m_tips.size()) - 1;
    m_start_tip = m_select_tip - g_console_lists->shown + 1;
    check_next_selected_tip();
}

void CConsole::PageUp_tips()
{
    m_select_tip -= g_console_lists->shown;
    check_prev_selected_tip();
}

void CConsole::PageDown_tips()
{
    m_select_tip += g_console_lists->shown;
    check_next_selected_tip();
}
