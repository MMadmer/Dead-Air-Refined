#pragma once

#include "base/date_text.h"
#include "base/character_info_defs.h"
#include "xrUICore/ui_defs.h"
#include "base/alife_space.h"
#include "xrInterface/Views/Kit/Icons.h"

namespace InventoryUtilities
{
//получить shader на иконки инвенторя
const ui_shader& GetEquipmentIconsShader();
// The icon texture of an item section: the one its icons_texture key names, the equipment icons
// otherwise. inv_grid_* of the section are read against that texture.
const ui_shader& GetItemIconsShader(const shared_str& section);
//удаляем все шейдеры
void DestroyShaders();
void CreateShaders();

shared_str GetGameDateAsString(EDatePrecision datePrec, char dateSeparator = ',', bool numericMonth = false);
shared_str GetGameTimeAsString(ETimePrecision timePrec, char timeSeparator = ':', bool full_mode = true);
shared_str GetTimeAndDateAsString(ALife::_TIME_ID time);
shared_str Get_GameTimeAndDate_AsString();

// Функции получения строки-идентификатора ранга и отношения по их числовому идентификатору
LPCSTR GetRankAsText(CHARACTER_RANK_VALUE rankID);
LPCSTR GetReputationAsText(CHARACTER_REPUTATION_VALUE rankID);
LPCSTR GetGoodwillAsText(CHARACTER_GOODWILL goodwill);

void ClearCharacterInfoStrings();

void SendInfoToActor(LPCSTR info_id);
void SendInfoToLuaScripts(shared_str info);
u32 GetGoodwillColor(CHARACTER_GOODWILL gw);
u32 GetReputationColor(CHARACTER_REPUTATION_VALUE rv);
};
