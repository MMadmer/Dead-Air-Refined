-- The seasons page of the weather dialog (atmosfear_options.script) in the real game: the list's calendars first and the
-- months after them, the day's list greyed out under either calendar and as long as the month under a month, Accept
-- writing r__season and r__season_day, the season's day following them. The settings are put back.
--
--   tools\qa\Run-WaterQa.ps1 -Name season -Scenario season_page -Save <any> -KeepShaderCache -Seconds 60
local passed, total, frames = 0, 0, 0
local dlg, season0, day0

local function cmd(s) get_console():execute(s) end
local function check(step, ok, detail)
	total = total + 1
	if (ok) then passed = passed + 1 end
	printf("[qa] %s %s %s", step, ok and "PASS" or "FAIL", tostring(detail or ""))
	cmd("flush")
end
-- The frame is taken from outside (tools\qa\Watch-QaShots.ps1): the dialog is UI.
local shots = 0
local function shot()
	shots = shots + 1
	printf(string.format("[qa] SHOT %02d", shots))
	cmd("flush")
end
local function enabled() return dlg.list_season_day:IsEnabled() end

local steps = {
	{ 0, function()
		season0, day0 = get_console():get_string("r__season"), get_console():get_integer("r__season_day")
		printf(string.format("[qa] season was %s, day %d", season0, day0))
		cmd("r__season calendar")
		dlg = atmosfear_options.af_options_dialog()
		dlg.owner = { ShowDialog = function() end, Show = function() end }
		dlg:SetCurrentValues()
		dlg:ShowDialog(true)
		dlg:OnBtnSeasonOptions()
	end },
	{ 500, function()
		check("calendar-shown", dlg.list_season:GetCurrentIdx() == 0, dlg.list_season:GetCurrentIdx())
		check("calendar-day-greyed", not enabled())
		shot()
	end },
	{ 1200, function() dlg.list_season:SetCurrentID(1) end },
	{ 500, function()
		check("game-day-greyed", not enabled())
		dlg.list_season:SetCurrentID(2 + 1)
	end },
	{ 500, function()
		check("february-day-live", enabled())
		check("february-days", dlg.dlg_season.days_shown == 28, dlg.dlg_season.days_shown)
		dlg.list_season:SetCurrentID(2 + 9)
	end },
	{ 500, function()
		check("october-days", dlg.dlg_season.days_shown == 31, dlg.dlg_season.days_shown)
		dlg.list_season_day:SetCurrentID(19)
	end },
	{ 500, shot },
	{ 1200, function()
		dlg:OnBtnAccept()
		check("accepted", get_console():get_string("r__season") == "october" and get_console():get_integer("r__season_day") == 20,
			get_console():get_string("r__season") .. " " .. get_console():get_integer("r__season_day"))
		cmd("r__season game")
		check("game-calendar", get_console():get_string("r__season") == "game", get_console():get_string("r__season"))
		cmd("r__season " .. season0)
		cmd("r__season_day " .. day0)
		cmd("cfg_save")
		printf(string.format("[qa] season DONE %d/%d", passed, total))
		printf("DA_WATER_PROBE_DONE")
		cmd("flush")
	end },
}

local current, t0 = 1, 0
local function on_update()
	if not db.actor then return end
	frames = frames + 1
	if frames < 90 or not steps[current] then return end
	local now = time_global()
	if (current == 1 or now - t0 > steps[current][1]) then
		t0 = now
		current = current + 1
		steps[current - 1][2]()
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end
