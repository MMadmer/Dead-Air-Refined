-- The windows of the game one after another, each a shot of the window and an audit of what it shows: words that do not
-- fit, nodes off the screen, controls over one another.
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name interface -Scenario interface -Save <any> -WindowShots -Seconds 240
--       -Globals 'qa_part = "items"'         (hud, items, workshop, pda, services, menu, options; all of them without it)
--
-- qa_pad = "xbox" plays the same with a gamepad in the hands: the frame of the choice, the hints of its buttons.
-- qa_theme = "rust" takes another palette.
local frames, shots = 0, 0
local dlg

local function cmd(s) get_console():execute(s) end

local steps = {}
local function step(wait, fn) steps[#steps + 1] = { wait, fn } end
local function part(name) return not qa_part or qa_part == name end

-- The window is grabbed a moment after the line: nothing changes until it is surely taken.
local function shot(name, wait)
	step(wait or 700, function()
		shots = shots + 1
		printf(string.format("[qa] SHOT %02d_%s", shots, name))
		cmd("dar_ui_audit -")
		cmd("flush")
	end)
	step(1300, function() end)
end

local function hide()
	step(0, function()
		if dlg then dlg:HideDialog() end
		dlg = nil
		get_hud():HideActorMenu()
		get_hud():HidePdaMenu()
	end)
	step(500, function() end)
end

-- A dialog of a script, shown the way its owner shows it.
local function dialog(name, make, after)
	step(0, function()
		local ok, trouble = pcall(function()
			dlg = make()
			dlg.owner = dlg.owner or { ShowDialog = function() end, Show = function() end }
			dlg:ShowDialog(true)
			if after then after(dlg) end
		end)
		if not ok then printf("[qa] %s FAIL %s", name, tostring(trouble)) end
	end)
	shot(name)
end

local function window(name)
	step(0, function() cmd("dar_ui_open " .. name) end)
	shot(name, 1500)
end

local function give(...)
	for _, section in ipairs({ ... }) do
		if system_ini():section_exist(section) then
			alife():create(section, db.actor:position(), db.actor:level_vertex_id(), db.actor:game_vertex_id(), db.actor:id())
		end
	end
end

step(0, function()
	cmd("g_god on")
	level.set_time_factor(0.0001)
	if qa_theme then cmd("ui_theme " .. qa_theme) end
	if qa_pad then cmd("dar_pad connect " .. qa_pad) end
end)
if qa_pad then
	step(500, function() cmd("dar_pad b 1") end)
	step(100, function() cmd("dar_pad b 0") end)
end

if part("hud") then
	shot("hud", 1500)
	step(0, function()
		give_game_news(game.translate_string("st_tip"), game.translate_string("st_itm_stash"), "ui_inGame2_Radiation", 0, 8000)
		db.actor:set_actor_position(db.actor:position())
		cmd("g_god off")
		for _, from in ipairs({ { 1, 0 }, { -0.6, 0.8 } }) do
			local h = hit()
			h.power, h.impulse, h.type, h.draftsman = 0.12, 1, hit.wound, db.actor
			h.direction = vector():set(from[1], 0, from[2])
			h:bone("bip01_spine")
			db.actor:hit(h)
		end
	end)
	shot("hud_hit", 150)
	step(0, function() level.press_action(level.action_id("scores")) end)
	shot("hud_asked", 300)
	step(0, function() level.release_action(level.action_id("scores")) end)
	step(0, function() cmd("g_god on") end)
	step(1500, function() cmd("dar_ui_stats") end)
	step(5000, function() printf("[qa] a still HUD, five seconds:") cmd("dar_ui_stats") end)
end

if part("items") then
	window("inventory")
	step(0, function() cmd("dar_ui_stats") end)
	step(3000, function() printf("[qa] a still inventory, three seconds:") cmd("dar_ui_stats") end)
	hide()
	window("trade")
	hide()
	window("upgrade")
	hide()
	window("loot")
	hide()
	window("stash")
	hide()
	window("mutant")
	step(0, function() cmd("dar_ui_key kESCAPE") end)
	hide()
	window("talk")
	step(0, function() cmd("dar_ui_key kESCAPE") end)
	hide()
end

if part("workshop") then
	step(0, function()
		give("itm_repairkit_tier_1", "itm_repairkit_tier_3", "itm_drugkit", "sewing_kit_b", "repairkit_p", "lead_box",
			"af_medusa", "af_night_star", "meat_dog", "kolbasa", "matches", "rope", "duct_tape", "glue_a", "wpn_pm", "wpn_ak74")
	end)
	step(1500, function() end)
	local function kit(name, script, class, section, fill)
		dialog(name, function()
			local item = section and db.actor:object(section)
			local make = _G[script][class]
			if class == "craft_ui" or class == "cooking_ui" then return make(get_hud(), section) end
			if class == "arty_ui" then return make(get_hud(), item) end
			if class == "backpack_ui" then return make(get_hud(), 0, "treasure") end
			return make(get_hud(), item, section)
		end, function(made) if fill then made[fill](made) end end)
		hide()
	end
	kit("craft", "ui_itm_craft", "craft_ui", "itm_repairkit_tier_3", "FillCraftList")
	kit("drugs", "ui_itm_craft", "craft_ui", "itm_drugkit", "FillCraftList")
	kit("repair", "ui_itm_repair", "repair_ui", "repairkit_p", "FillList")
	kit("cooking", "ui_itm_cooking", "cooking_ui", "wood_stove", "FillList")
	kit("container", "ui_itm_container", "arty_ui", "lead_box", "FillList")
	kit("stash_name", "ui_itm_backpack", "backpack_ui")
end

if part("pda") then
	step(0, function()
		get_hud():HideActorMenu()
		ActorMenu.get_pda_menu():ShowDialog(true)
	end)
	shot("pda", 3000)
	for _, page in ipairs({ "eptTasks", "eptMap", "eptContacts", "eptRelations", "eptStalkersRanking", "eptStatistics",
		"eptEncyclopedia", "eptLogs" }) do
		step(0, function() ActorMenu.get_pda_menu():SetActiveSubdialog(page) end)
		shot("pda_" .. page)
	end
	step(0, function() cmd("dar_ui_stats") end)
	step(3000, function() printf("[qa] a still PDA, three seconds:") cmd("dar_ui_stats") end)
	hide()
end

if part("services") then
	dialog("sleep", function() return ui_sleep_dialog.sleep_dialog() end, function(d) d:Initialize() end)
	hide()
	dialog("numpad", function() return ui_numpad.numpad() end)
	hide()
	dialog("save", function() return ui_save_dialog.save_dialog() end, function(d) d:FillList() end)
	hide()
	dialog("load", function() return ui_load_dialog.load_dialog() end, function(d) d:FillList() end)
	hide()
	dialog("debug", function() return ui_debug_main.debug_ui(get_hud()) end)
	hide()
	dialog("new_game", function() return ui_mm_faction_select.faction_ui() end)
	hide()
	dialog("weather", function() return atmosfear_options.af_options_dialog() end)
	hide()
	for _, kind in ipairs({ "update", "update downloading", "update_major", "bug_report", "content", "content repairing",
		"crash_prompt" }) do
		step(0, function() cmd("dar_ui_dialog " .. kind) end)
		shot((kind:gsub(" ", "_")))
		step(0, function() cmd("dar_ui_key kESCAPE") end)
		step(500, function() end)
	end
	step(0, function() cmd("dar_ui_colors") end)
	shot("colors")
	step(0, function() cmd("dar_ui_key kESCAPE") end)
end

if part("menu") then
	step(0, function() cmd("main_menu on") end)
	shot("pause", 2500)
	step(0, function() cmd("main_menu off") end)
	step(1000, function() end)
end

-- The last one: its steps are known once it is open.
if part("options") then
	dialog("options", function()
		local made = ui_mm_opt_main.options_dialog()
		made:SetCurrentValues()
		return made
	end)
	step(0, function()
		-- The pages are what the file says: each is asked for by its name.
		local pages = {}
		for name in pairs(dlg.pages.pages) do pages[#pages + 1] = name end
		table.sort(pages)
		for _, page in ipairs(pages) do
			step(0, function()
				dlg.tab:SetActiveTab(page)
				dlg:OnTabChange()
			end)
			shot("options_" .. page)
		end
	end)
end

local current, last, over = 1, 0, false
local function on_update()
	if not db.actor then return end
	frames = frames + 1
	if frames < 90 then return end
	local now = time_global()
	if steps[current] then
		if current > 1 and now - last < steps[current][1] then return end
		last, current = now, current + 1
		steps[current - 1][2]()
	elseif not over then
		over = true
		printf(string.format("[qa] interface DONE, %d shot(s)", shots))
		printf("DA_WATER_PROBE_DONE")
		cmd("flush")
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
	-- The menu stands over a paused game: its own update carries the steps on.
	local update = ui_main_menu.main_menu.Update
	function ui_main_menu.main_menu:Update()
		if update then update(self) else CUIScriptWnd.Update(self) end
		on_update()
	end
end
