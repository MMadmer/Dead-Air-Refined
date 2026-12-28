-- The page "Accessibility" of the options and what its switches do, in the real game.
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name accessibility -Scenario accessibility -Save <any> -WindowShots -ExtraArgs '-always_active -log_narrator'
--
-- Asserted: every row and every guest of the page is there and nothing is changed by opening it; each set puts its rows on
-- and gives them back. Frames: the page as it is, the page in high contrast, the world with people and things in their
-- colours, the same as a player with deuteranopia is shown it, the page in it. The log tells what the narrator said of the
-- surroundings.
local passed, total, shots, frames = 0, 0, 0, 0
local dlg

local function cmd(s) get_console():execute(s) end

local function check(step, ok, detail)
	total = total + 1
	if (ok) then passed = passed + 1 end
	printf("[qa] %s %s %s", step, ok and "PASS" or "FAIL", tostring(detail or ""))
	cmd("flush")
end

local function shot()
	shots = shots + 1
	printf(string.format("[qa] SHOT %02d", shots))
	cmd("flush")
end

local steps = {}
local function step(wait, fn) steps[#steps + 1] = { wait = wait, fn = fn } end

local function open()
	dlg = ui_mm_opt_main.options_dialog()
	dlg:SetCurrentValues()
	dlg:ShowDialog(true)
	dlg.tab:SetActiveTab("access")
	dlg:OnTabChange()
end

step(500, function()
	-- The main menu tells closecaption.script to lay its rows; here there is no menu.
	if (closecaption and closecaption.main_menu_on_init) then closecaption.main_menu_on_init() end
	open()
	local rows, missing = dlg.pages.rows, {}
	local layout = ini_file("dead_air_x64_option_pages.ltx")
	local list = dead_air_x64_option_list
	for _, group in ipairs(list.ini_list(layout, "page_access", "groups")) do
		for _, id in ipairs(list.ini_list(layout, "group_" .. group, "rows")) do
			id = string.gsub(id, "^@", "")
			if not (rows[id]) then missing[#missing + 1] = id end
		end
	end
	check("rows", #missing == 0, table.concat(missing, " "))
	check("nothing-to-apply", not dlg.pages:changed(), "")

	for _, need in ipairs({ "sight", "hearing", "hands", "light", "motion" }) do
		local cell = rows["set_" .. need].cells[1]
		cell.write(true)
		check("set-" .. need, cell.read() and dlg.pages:changed(), "")
		cell.write(false)
		check("set-" .. need .. "-back", not dlg.pages:changed(), "")
	end
end)
step(800, shot)
step(1300, function() dlg.pages.pages.access.list:ScrollToEnd() end)
step(300, shot)
step(1300, function()
	dlg:HideDialog()
	cmd("acc_contrast 1")
	open()
end)
step(800, shot)
step(1300, function()
	dlg:HideDialog()
	cmd("acc_contrast 0")
	-- Somebody and something to see, in front of the eyes.
	local eye, way = device().cam_pos, device().cam_dir
	local function put(section, metres, side)
		if (system_ini():section_exist(section)) then
			alife():create(section, vector():set(eye.x + way.x * metres + way.z * side, db.actor:position().y + 0.3,
				eye.z + way.z * metres - way.x * side), db.actor:level_vertex_id(), db.actor:game_vertex_id())
		end
	end
	put("flesh_weak", 4, -0.8)
	put("medkit", 2, 0.4)
	cmd("acc_marks colored")
	cmd("acc_narrator menus")
	cmd("acc_sounds all")
	cmd("acc_middle_dot 1")
end)
step(1500, shot)
step(1000, function() level.press_action(key_bindings.kTELL_AROUND) end)
step(1000, function() cmd("acc_marks world_muted") end)
step(1000, shot)
step(1300, function() cmd("acc_marks off") cmd("acc_sight deuteranopia") open() end)
step(1000, shot)
step(1300, function()
	printf(string.format("[qa] DONE %d/%d", passed, total))
	printf("DA_WATER_PROBE_DONE")
	cmd("flush")
end)

local current, t0 = 1, 0
local function on_update()
	if not (db.actor) then return end
	frames = frames + 1
	local s = steps[current]
	if (frames < 90 or not s) then return end
	local now = time_global()
	if (current == 1 or now - t0 > s.wait) then
		s.fn()
		t0 = now
		current = current + 1
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end
