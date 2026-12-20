-- The frame generation row of Options -> Video in the real game: the DLSS multipliers the renderer offers (r__caps), one
-- of them chosen and accepted, and - on a card it has to be unlocked for (dlssg_next) - the request to restart the game.
-- r__framegen stays set: a second run with the same rig then starts with it, the way a player's next start does.
--
--   tools\qa\Run-WaterQa.ps1 -Name fg_menu -Scenario framegen_menu -Save <any> -KeepShaderCache -ExtraArgs "-r6"
--   -Globals 'qa_fg_token = 3'
local passed, total, frames = 0, 0, 0
local dlg, row

local function cmd(s) get_console():execute(s) end
local function check(step, ok, detail)
	total = total + 1
	if (ok) then passed = passed + 1 end
	printf("[qa] %s %s %s", step, ok and "PASS" or "FAIL", tostring(detail or ""))
	cmd("flush")
end
local shots = 0
local function shot()
	shots = shots + 1
	printf(string.format("[qa] SHOT %02d", shots))
	cmd("flush")
end

local steps = {
	{ 0, function()
		printf("[qa] caps %s", get_console():get_string("r__caps"))
		dlg = ui_mm_opt_main.options_dialog()
		dlg.owner = { ShowDialog = function() end, Show = function() end }
		dlg:SetCurrentValues()
		dlg:ShowDialog(true)
		row = dlg.dlg_video.rows.framegen
		row.ctrl:SetCurrentID(qa_fg_token or 3)
	end },
	{ 800, function()
		check("chosen", row.ctrl:CurrentID() == (qa_fg_token or 3), row.ctrl:CurrentID())
		shot()
	end },
	{ 1500, function()
		local caps = dlg.dlg_video.caps
		check("restart-needed", dlg.dlg_video:NeedsRestart() == (caps.dlssg_next == 1))
		dlg:OnBtnAccept()
	end },
	{ 6000, function()
		check("saved", get_console():get_token("r__framegen") ~= "st_fg_off", get_console():get_token("r__framegen"))
		dlg:OnApplyChanges()
	end },
	{ 1500, function()
		check("restart-asked", dlg.b_restart_system_shown == (dlg.dlg_video.caps.dlssg_next == 1))
		shot()
	end },
	{ 1500, function()
		cmd("cfg_save")
		printf(string.format("[qa] framegen menu DONE %d/%d", passed, total))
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
