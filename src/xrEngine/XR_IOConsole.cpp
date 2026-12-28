// XR_IOConsole.cpp: implementation of the CConsole class.
// modify 15.05.2008 sea

#include "stdafx.h"
#include "XR_IOConsole.h"

#include "IGame_Level.h"
#include "IGame_Persistent.h"

#include "xr_input.h"
#include "xr_ioc_cmd.h"

#include "xrCore/Text/CodePage.h"
#include "xrCore/XMS/xms_catalog.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrScriptEngine/script_protect.hpp"

#include <imgui_internal.h>

static u32 const cmd_history_max = 64;

CConsole* Console = nullptr;
int g_dar_debug_menu = 0;

CConsole::Look CConsole::look;

extern char const* const ioc_prompt;
char const* const ioc_prompt = ">>>";

u32 CConsole::get_mark_color(Console_mark type)
{
    switch (type)
    {
    case mark1: return look.negative;
    case mark0:
    case mark7:
    case mark11: return look.warn;
    case mark6:
    case mark9:
    case mark10: return look.good;
    case mark3:
    case mark4:
    case mark5:
    case mark8:
    case mark12: return look.text_dim;
    default: return look.text;
    }
}

namespace
{
ImVec4 shade(u32 color, float alpha = 1.f)
{
    const Fcolor c(color);
    return {c.r, c.g, c.b, c.a * alpha};
}

// The letters of the interface, for as long as the program runs; where its files lack them, ImGui's own.
ImFont* load_face(pcstr file)
{
    string_path path;
    IReader* reader = FS.exist(path, "$game_data$", file) ? FS.r_open(path) : nullptr;
    if (!reader)
        return ImGui::GetDefaultFont();
    const size_t size = reader->length();
    void* data = ImGui::MemAlloc(size); // the atlas frees it
    reader->r(data, size);
    FS.r_close(reader);
    ImFont* face = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(data, int(size));
    return face ? face : ImGui::GetDefaultFont();
}

struct ConsoleFaces
{
    ImFont* text = load_face("fonts" DELIMITER "letterica.ttf");
    ImFont* bold = load_face("fonts" DELIMITER "letterica_bold.ttf");
};

const ConsoleFaces& faces()
{
    static const ConsoleFaces loaded;
    return loaded;
}

float width_of(ImFont* face, float size, const xr_string& words)
{
    return face->CalcTextSizeA(size, FLT_MAX, 0.f, words.data(), words.data() + words.size()).x;
}

// What a command holds and between what a number of it may be set.
void read_command(IConsole_Command* command, string256& value, string256& limits)
{
    value[0] = limits[0] = '\0';
    if (const auto* real = smart_cast<CCC_Float*>(command))
    {
        float low, high;
        real->GetBounds(low, high);
        xr_sprintf(value, "%.7g", real->GetValue());
        xr_sprintf(limits, "[%.7g; %.7g]", low, high);
    }
    else if (const auto* whole = smart_cast<CCC_Integer*>(command))
    {
        int low, high;
        whole->GetBounds(low, high);
        xr_sprintf(value, "%d", whole->GetValue());
        xr_sprintf(limits, "[%d; %d]", low, high);
    }
    else if (command)
        command->GetStatus(value);
}
} // namespace

////////////////////////////////////////////////////////////////////////////////////////////////////

CConsole::CConsole()
{
    m_cmd_history_max = cmd_history_max;
    m_disable_tips = false;
}

void CConsole::Initialize()
{
    m_cmd_history.reserve(m_cmd_history_max + 2);
    m_cmd_history.clear();
    reset_cmd_history_idx();

    m_tips.reserve(MAX_TIPS_COUNT + 1);
    m_tips.clear();
    m_temp_tips.reserve(MAX_TIPS_COUNT + 1);
    m_temp_tips.clear();

    reset_selected_tip();

    eConsole = Engine.Event.Handler_Attach("KERNEL:console", this);

    // Commands
    extern void CCC_Register();
    CCC_Register();
}

CConsole::~CConsole()
{
    Destroy();
}

void CConsole::Destroy()
{
    Commands.clear();
    Engine.Event.Handler_Detach(eConsole, this);
}

void CConsole::AddCommand(IConsole_Command* cc) { Commands[cc->Name()] = cc; }
void CConsole::RemoveCommand(IConsole_Command* cc)
{
    const auto it = Commands.find(cc->Name());
    if (Commands.end() != it)
    {
        Commands.erase(it);
    }
}

void CConsole::OnFrame()
{
    if (Device.dwFrame % 10 == 0)
    {
        update_tips();
    }

    if (!Device.editor().IsActiveState())
    {
        Device.editor().UpdateTextInput();

        // Activate console input after hiding the editor
        // XXX: not really great I'd say
        if (pInput->CurrentIR() != this)
            IR_Capture();
    }

    bool bGame = false;
    if ((g_pGameLevel && g_pGameLevel->bReady) ||
        (g_pGamePersistent && g_pGamePersistent->m_pMainMenu && g_pGamePersistent->m_pMainMenu->IsActive()))
    {
        bGame = true;
    }

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    // Places and sizes are in lines of a screen of 1080, as the whole interface is designed.
    const float unit = viewport->WorkSize.y / 1080.f;
    const float width = viewport->WorkSize.x / unit;
    const float height = bGame ? 546.f : 1080.f;
    const auto at = [unit, origin = viewport->WorkPos](float x, float y) { return origin + ImVec2(x, y) * unit; };
    const ConsoleFaces& face = faces();

    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2());
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2());
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2());
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 10.f * unit);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 0.f);
    constexpr int style_vars = 8;

    ImGui::PushStyleColor(ImGuiCol_WindowBg, shade(look.panel));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, {});
    ImGui::PushStyleColor(ImGuiCol_FrameBg, {});
    ImGui::PushStyleColor(ImGuiCol_NavCursor, {});
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, shade(look.edge, 0.4f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, shade(look.text_muted));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, shade(look.text_dim));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, shade(look.text));
    ImGui::PushStyleColor(ImGuiCol_InputTextCursor, shade(look.accent));
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, shade(look.accent, 0.35f));
    constexpr int style_colors = 10;

    // Console window
    ImGui::SetNextWindowSize({width * unit, height * unit});
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowViewport(viewport->ID);
    constexpr ImGuiWindowFlags console_window_flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;

    if (ImGui::Begin("Console", nullptr, console_window_flags))
    {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImU32 edge = ImGui::GetColorU32(shade(look.edge));
        draw->AddRectFilled(at(0.f, 0.f), at(14.f, height), edge);
        draw->AddRectFilled(at(width - 14.f, 0.f), at(width, height), edge);
        draw->AddRectFilled(at(0.f, height - 14.f), at(width, height), edge);
        draw->AddRectFilled(at(14.f, height - 76.f), at(width - 14.f, height - 68.f), edge);

        const size_t amount = LogLineCount();
        static float prev_scroll_max = 0.f;

        // Log subwindow
        ImGui::PushFont(face.text, 20.f * unit);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.f, 13.f * unit});
        ImGui::SetCursorScreenPos(at(24.f, 16.f));
        if (ImGui::BeginChild("Log", {(width - 42.f) * unit, (height - 92.f) * unit}))
        {
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(amount));
            static xr_vector<xr_string> lines;
            while (clipper.Step())
            {
                ReadLogLines(clipper.DisplayStart, clipper.DisplayEnd - clipper.DisplayStart, lines);
                for (const xr_string& line : lines)
                {
                    // What the player typed is known by its colour and needs no mark.
                    std::string_view words = line;
                    if (words.starts_with("@ "))
                        words.remove_prefix(2);
                    const xr_string shown = PageToUtf8(words);
                    ImGui::PushStyleColor(ImGuiCol_Text, shade(get_mark_color(static_cast<Console_mark>(line[0]))));
                    ImGui::TextUnformatted(shown.data(), shown.data() + shown.size());
                    ImGui::PopStyleColor();
                }
            }
            if (ImGui::GetScrollY() >= prev_scroll_max)
                ImGui::SetScrollHereY();
            prev_scroll_max = ImGui::GetScrollMaxY();
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(); // ImGuiStyleVar_ItemSpacing
        ImGui::PopFont();

        // Command input
        const float input_y = height - 53.f;
        draw->AddText(face.bold, 22.f * unit, at(28.f, input_y), ImGui::GetColorU32(shade(look.accent)), ioc_prompt);

        ImGui::PushFont(face.text, 22.f * unit);
        ImGui::PushStyleColor(ImGuiCol_Text, shade(look.text));
        ImGui::SetCursorScreenPos(at(84.f, input_y));
        ImGui::SetNextItemWidth((width - 250.f) * unit);

        constexpr ImGuiInputTextFlags input_text_flags =
            ImGuiInputTextFlags_CallbackCompletion | ImGuiInputTextFlags_CallbackHistory |
            ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_EscapeClearsAll;

        constexpr auto callback = [](ImGuiInputTextCallbackData* data)
        {
            return static_cast<CConsole*>(data->UserData)->InputCallback(data);
        };

        if (Device.editor().GetState() != xray::editor::ide::visible_state::full)
            ImGui::SetKeyboardFocusHere(0);

        if (ImGui::InputText("##input", m_edit_string, std::size(m_edit_string), input_text_flags, callback, this))
        {
            if (m_select_tip < 0 || m_select_tip >= static_cast<int>(m_tips.size()))
            {
                XMS::Protect::OriginScope scope(XMS::Protect::Origin::Player);
                ExecuteCommand(Utf8ToPage(m_edit_string).c_str());
            }
            else
            {
                shared_str const& str = m_tips[m_select_tip].text;
                take_tip(str.c_str());
                reset_selected_tip();

                if (ImGuiInputTextState* state = ImGui::GetInputTextState(ImGui::GetItemID()))
                    state->ReloadUserBufAndMoveToEnd();
            }
            m_disable_tips = false;
            ImGui::SetKeyboardFocusHere(-1);
        }
        ImGui::SetItemDefaultFocus();
        ImGui::PopStyleColor(); // ImGuiCol_Text
        ImGui::PopFont();

        // Amount of log lines
        string32 count;
        xr_sprintf(count, "%zu", amount);
        const float count_width = face.text->CalcTextSizeA(19.f * unit, FLT_MAX, 0.f, count).x;
        draw->AddText(face.text, 19.f * unit, at(width - 38.f, input_y + 1.f) - ImVec2(count_width, 0.f),
            ImGui::GetColorU32(shade(look.text_muted)), count);
    }
    ImGui::End();

    if (bGame && !m_disable_tips && !m_tips.empty())
        draw_tips(at(70.f, height + 6.f), unit);

    ImGui::PopStyleColor(style_colors);
    ImGui::PopStyleVar(style_vars);
}

void CConsole::draw_tips(const ImVec2& corner, float unit)
{
    constexpr float width = 620.f, row = 40.f, inside = 6.f;
    constexpr ImGuiWindowFlags tips_window_flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoDocking;

    const int total = static_cast<int>(m_tips.size());
    ImGui::PushStyleColor(ImGuiCol_WindowBg, shade(look.tips));
    ImGui::PushStyleColor(ImGuiCol_Border, shade(look.edge));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(inside, inside) * unit);
    ImGui::SetNextWindowPos(corner);
    ImGui::SetNextWindowViewport(ImGui::GetMainViewport()->ID);
    ImGui::SetNextWindowSize(ImVec2(width, std::min<int>(total, VIEW_TIPS_COUNT) * row + 2.f * inside) * unit);
    if (ImGui::Begin("##tooltip", nullptr, tips_window_flags))
    {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        ImFont* const face = faces().text;
        const float letters = 20.f * unit, small_letters = 18.f * unit;
        const auto tint = [](u32 color, float alpha = 1.f) { return ImGui::GetColorU32(shade(color, alpha)); };

        // The chosen one comes into view once, and the wheel may take it away.
        static int itm_scroll_to = -1;
        ImGuiListClipper clipper;
        clipper.Begin(total, row * unit);
        if (itm_scroll_to != m_select_tip && m_select_tip >= 0)
            clipper.IncludeItemByIndex(m_select_tip);

        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
            {
                const TipString& tip = m_tips[i];
                const ImVec2 from = ImGui::GetCursorScreenPos();
                const ImVec2 to = from + ImVec2(ImGui::GetContentRegionAvail().x, row * unit);

                ImGui::PushID(i);
                const bool taken = ImGui::InvisibleButton("##tip", to - from);
                ImGui::PopID();
                const bool chosen = i == m_select_tip;
                if (chosen || ImGui::IsItemHovered())
                    draw->AddRectFilled(from, to, tint(look.accent, chosen ? 0.14f : 0.08f));
                if (chosen)
                    draw->AddRect(from, to, tint(look.text), 0.f, 2.f * unit);
                if (chosen && itm_scroll_to != m_select_tip)
                {
                    ImGui::SetScrollHereY();
                    itm_scroll_to = m_select_tip;
                }
                if (tip.text.empty())
                    continue;

                const std::string_view text = tip.text.c_str();
                const ImVec2 words = from + ImVec2(19.f, (row - 20.f) / 2.f) * unit;
                if (tip.HL_start >= 0 && tip.HL_start < tip.HL_finish && tip.HL_finish <= static_cast<int>(text.size()))
                {
                    const float before = width_of(face, letters, PageToUtf8(text.substr(0, tip.HL_start)));
                    const float after = width_of(face, letters, PageToUtf8(text.substr(0, tip.HL_finish)));
                    draw->AddRectFilled({words.x + before - 3.f * unit, from.y + 7.f * unit},
                        {words.x + after + 3.f * unit, from.y + 33.f * unit}, tint(look.accent, 0.2f));
                }
                const xr_string name = PageToUtf8(text);
                draw->AddText(face, letters, words, tint(chosen ? look.text : look.text_dim),
                    name.data(), name.data() + name.size());

                if (m_tips_mode == 1)
                {
                    string256 value, limits;
                    read_command(GetCommand(tip.text.c_str()), value, limits);

                    // The value ends at the column of the limits; a longer one is cut there.
                    const xr_string shown = PageToUtf8(value);
                    const float name_end = words.x + width_of(face, letters, name) + 16.f * unit;
                    const float value_end = from.x + (limits[0] ? 430.f : 584.f) * unit;
                    const float value_start = std::max(name_end, value_end - width_of(face, letters, shown));
                    if (value_start < value_end)
                    {
                        const ImVec4 room(value_start, from.y, value_end + 1.f, to.y);
                        draw->AddText(face, letters, {value_start, words.y}, tint(look.text),
                            shown.data(), shown.data() + shown.size(), 0.f, &room);
                    }
                    const float limits_width = face->CalcTextSizeA(small_letters, FLT_MAX, 0.f, limits).x;
                    draw->AddText(face, small_letters, {from.x + 584.f * unit - limits_width, words.y + unit},
                        tint(look.text_muted), limits);
                }

                if (taken)
                    take_tip(tip.text.c_str());
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

void CConsole::OnEvent(EVENT E, u64 P1, u64 P2)
{
    pstr command = (pstr)P1;
    ExecuteCommand(command, false);
    xr_free(command);
}

void CConsole::IR_OnKeyboardPress(int key)
{
    switch (GetBindedAction(key))
    {
    case kQUIT:
        if (0 <= m_select_tip && m_select_tip < (int)m_tips.size())
        {
            m_disable_tips = true;
            return;
        }
        [[fallthrough]];

    case kCONSOLE:
    {
        Hide();
        return;
    }
    default: break;
    } // switch (GetBindedAction(key))

    Device.editor().IR_OnKeyboardPress(key);
}

void CConsole::IR_OnKeyboardRelease(int key)
{
    Device.editor().IR_OnKeyboardRelease(key);
}

void CConsole::IR_OnKeyboardHold(int key)
{
    Device.editor().IR_OnKeyboardHold(key);
}

void CConsole::IR_OnTextInput(pcstr text)
{
    Device.editor().IR_OnTextInput(text);
}

void CConsole::ExecuteCommand(pcstr cmd_str, bool record_cmd)
{
    xr_string line = cmd_str;

    reset_cmd_history_idx();
    reset_selected_tip();

    _Trim(line);
    if (line.empty())
    {
        return;
    }
    // protected mode (MOD_CATALOG 9.2): what the player did not type is checked, cfg_load's lines too
    if (xr_string why; !XMS::Protect::AllowConsole(line.c_str(), why))
    {
        ScriptProtect::Refused(GEnv.ScriptEngine ? GEnv.ScriptEngine->lua() : nullptr, line.c_str(), why.c_str());
        return;
    }
    if (record_cmd)
    {
        char c[2];
        c[0] = mark2;
        c[1] = 0;

        if (!m_last_cmd.c_str() || xr_strcmp(m_last_cmd.c_str(), line.c_str()) != 0)
        {
            Log(c, line.c_str());
            add_cmd_history(line.c_str());
            m_last_cmd = line.c_str();
        }
    }

    // the name, and what stands behind it
    xr_string arguments;
    if (const size_t space = line.find(' '); space != xr_string::npos)
    {
        arguments = line.substr(space + 1);
        line.resize(space);
    }

    // search
    const auto it = Commands.find(line.c_str());
    if (it != Commands.end())
    {
        IConsole_Command* cc = it->second;
        if (cc && cc->bEnabled)
        {
            if (cc->bLowerCaseArgs)
            {
                xr_strlwr(arguments.data());
            }
            if (arguments.empty())
            {
                if (cc->bEmptyArgsHandled)
                {
                    cc->Execute(arguments.c_str());
                }
                else
                {
                    IConsole_Command::TStatus stat;
                    cc->GetStatus(stat);
                    Msg("- %s %s", cc->Name(), stat);
                }
            }
            else
            {
                cc->Execute(arguments.c_str());
                if (record_cmd)
                {
                    cc->add_to_LRU(arguments.c_str());
                }
            }
        }
        else
        {
            Log("! Command disabled.");
        }
    }
    else
    {
        Log("! Unknown command: ", line.c_str());
    }

    if (record_cmd)
    {
        m_edit_string[0] = '\0';
    }
}

void CConsole::Show()
{
    if (bVisible)
    {
        return;
    }
    bVisible = true;

    m_edit_string[0] = '\0';
    reset_cmd_history_idx();
    reset_selected_tip();
    update_tips();

    if (!Device.editor().IsActiveState())
        IR_Capture();
}

extern CInput* pInput;

void CConsole::Hide()
{
    if (!bVisible)
        return;

    bVisible = false;
    reset_selected_tip();
    update_tips();

    IR_Release();
    if (!Device.editor().IsActiveState())
        Device.editor().UpdateTextInput(true);
}

void CConsole::SelectCommand()
{
    if (m_cmd_history.empty())
    {
        return;
    }
    VERIFY(0 <= m_cmd_history_idx && m_cmd_history_idx < (int)m_cmd_history.size());

    const auto it_rb = m_cmd_history.rbegin() + m_cmd_history_idx;
    xr_strcpy(m_edit_string, PageToUtf8(it_rb->c_str()).c_str());
    reset_selected_tip();
}

void CConsole::Execute(pcstr cmd) { ExecuteCommand(cmd, false); }
void CConsole::ExecuteScript(pcstr str)
{
    Execute((xr_string("cfg_load ") + str).c_str());
}

// -------------------------------------------------------------------------------------------------

IConsole_Command* CConsole::find_next_cmd(pcstr in_str, shared_str& out_str)
{
    constexpr std::string_view radmin_cmd_name = "ra ";
    const std::string_view text = in_str;
    const bool b_ra = text.starts_with(radmin_cmd_name);

    xr_string sought(b_ra ? text.substr(radmin_cmd_name.size()) : text);
    sought += ' ';

    const auto it = Commands.lower_bound(sought.c_str());
    if (it != Commands.end())
    {
        IConsole_Command* cc = it->second;
        xr_string name(b_ra ? radmin_cmd_name : std::string_view());
        name += cc->Name();
        out_str._set(name.c_str());
        return cc;
    }
    return nullptr;
}

bool CConsole::add_internal_cmds(pcstr in_str, vecTipsEx& out_v)
{
    if (out_v.size() >= MAX_TIPS_COUNT)
    {
        return false;
    }
    const int in_sz = int(xr_strlen(in_str));

    bool res = false;
    // word in begin
    xr_string name2;

    for (const auto [name, command] : Console->Commands)
    {
        if (int(xr_strlen(name)) >= in_sz)
        {
            name2.assign(name, in_sz);
            if (!xr_stricmp(name2.c_str(), in_str))
            {
                shared_str temp;
                temp._set(name);
                bool dup = (std::find(out_v.begin(), out_v.end(), temp) != out_v.end());
                if (!dup)
                {
                    out_v.emplace_back(temp, 0, in_sz);
                    res = true;
                }
            }
        }

        if (out_v.size() >= MAX_TIPS_COUNT)
        {
            return res;
        }
    } // for

    // word in internal
    for (const auto [name, command] : Console->Commands)
    {
        if (cpcstr fd_str = strstr(name, in_str))
        {
            shared_str temp;
            temp._set(name);
            const bool dup = (std::find(out_v.begin(), out_v.end(), temp) != out_v.end());
            if (!dup)
            {
                const int fd_sz = int(xr_strlen(name) - xr_strlen(fd_str));
                out_v.emplace_back(temp, fd_sz, fd_sz + in_sz);
                res = true;
            }
        }
        if (out_v.size() >= MAX_TIPS_COUNT)
        {
            return res;
        }
    } // for

    return res;
}

void CConsole::take_tip(pcstr tip)
{
    const xr_string words = PageToUtf8(tip);
    if (m_tips_mode == 1)
        xr_sprintf(m_edit_string, "%s ", words.c_str());
    else if (m_tips_mode == 2)
        xr_sprintf(m_edit_string, "%s %s", m_cur_cmd.c_str(), words.c_str());
}

void CConsole::update_tips()
{
    m_temp_tips.clear();
    m_tips.clear();

    m_cur_cmd = nullptr;
    if (!bVisible)
    {
        return;
    }

    const xr_string typed = Utf8ToPage(m_edit_string);
    pcstr cur = typed.c_str();
    const size_t cur_length = typed.size();

    if (cur_length == 0)
    {
        m_prev_length_str = 0;
        return;
    }

    if (m_prev_length_str != cur_length)
    {
        reset_selected_tip();
    }
    m_prev_length_str = cur_length;

    char first[CONSOLE_BUF_SIZE];
    const u32 first_lenght = u32(strcspn(cur, " "));
    memcpy(first, cur, first_lenght);
    first[first_lenght] = 0;

    if ((first_lenght > 2) && (first_lenght + 1 <= cur_length)) // param
    {
        if (cur[first_lenght] == ' ')
        {
            if (m_tips_mode != 2)
            {
                reset_selected_tip();
            }

            const auto it = Commands.find(first);
            if (it != Commands.end())
            {
                IConsole_Command* cc = it->second;

                pcstr last = cur + first_lenght + 1;
                u32 mode = 0;
                if ((first_lenght + 2 <= cur_length) && (cur[first_lenght] == ' ') && (cur[first_lenght + 1] == ' '))
                {
                    mode = 1;
                    last += 1; // fake: next char
                }

                cc->fill_tips(m_temp_tips, mode);
                m_tips_mode = 2;
                m_cur_cmd._set(first);
                select_for_filter(last, m_temp_tips, m_tips);

                if (m_tips.size() == 0)
                {
                    m_tips.emplace_back("(empty)");
                }
                if ((int)m_tips.size() <= m_select_tip)
                {
                    reset_selected_tip();
                }
                return;
            }
        }
    }

    // cmd name
    {
        add_internal_cmds(cur, m_tips);
        m_tips_mode = 1;
    }

    if (m_tips.size() == 0)
    {
        m_tips_mode = 0;
        reset_selected_tip();
    }
    if ((int)m_tips.size() <= m_select_tip)
    {
        reset_selected_tip();
    }
}

void CConsole::select_for_filter(pcstr filter_str, const vecTips& in_v, vecTipsEx& out_v)
{
    out_v.clear();
    if (in_v.empty() || !filter_str)
        return;

    const bool all = xr_strlen(filter_str) == 0;
    const int filter_str_len = int(xr_strlen(filter_str));

    for (const auto& str : in_v)
    {
        if (all)
            out_v.emplace_back(str);
        else
        {
            if (cpcstr fd_str = strstr(str.c_str(), filter_str))
            {
                const int fd_sz = int(str.size() - xr_strlen(fd_str));
                out_v.emplace_back(str, fd_sz, fd_sz + filter_str_len);
            }
        }
    } // for
}
