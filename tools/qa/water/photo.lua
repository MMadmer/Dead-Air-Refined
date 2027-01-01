-- The photo mode and the quick save of the pause menu, played by dar_pad: both sticks open the mode, the world stands, the
-- camera flies, the rows change the picture, the pace of time is led with the panel hidden, a picture is taken; what the mode
-- changed is back after it. Then the menu: its quick save saves and gives the game back.
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name photo -Scenario photo -Save <any> -WindowShots -Seconds 120
local passed, total, shots, frames = 0, 0, 0, 0
local before

local function cmd(s) get_console():execute(s) end
local function pad(s) cmd("dar_pad " .. s) end
local function check(what, ok, detail)
	total = total + 1
	if ok then passed = passed + 1 end
	printf("[qa] %s %s %s", what, ok and "PASS" or "FAIL", tostring(detail or ""))
	cmd("flush")
end

local steps = {}
local function step(wait, fn) steps[#steps + 1] = { wait, fn } end
local function shot(name, wait)
	step(wait or 700, function()
		shots = shots + 1
		printf(string.format("[qa] SHOT %02d_%s", shots, name))
		cmd("dar_ui_audit -")
		cmd("flush")
	end)
	step(1300, function() end)
end
local function tap(button, wait)
	step(wait or 120, function() pad(button .. " 1") end)
	step(90, function() pad(button .. " 0") end)
end
local function key(name, wait)
	step(wait or 200, function() cmd("dar_key " .. name .. " 1") end)
	step(90, function() cmd("dar_key " .. name .. " 0") end)
end
local function held(axis, push, time)
	step(150, function() pad(axis .. " " .. push) end)
	step(time, function() pad(axis .. " 0") end)
end

local function seen()
	local at, way = device().cam_pos, device().cam_dir
	return { at = vector():set(at), way = vector():set(way), time = time_global(), weather = level.get_weather(), hour = level.get_time_hours() * 60 + level.get_time_minutes() }
end
local function saves()
	local files = getFS():file_list_open_ex("$game_saves$", bit_or(FS.FS_ListFiles, FS.FS_RootOnly), "*.scop")
	files:Sort(FS.FS_sort_by_modif_down)
	return files:Size() > 0 and files:GetAt(0):NameFull() .. " " .. files:GetAt(0):ModifDigitOnly() or ""
end

step(0, function() pad("connect " .. (qa_pad or "xbox")) end)
tap("b", 1200)
step(600, function() before = seen() end)
step(50, function() pad("leftstick 1") pad("rightstick 1") end)
step(90, function() pad("leftstick 0") pad("rightstick 0") end)
shot("opened", 900)
step(0, function() before.stood = time_global() end)
step(700, function() check("time-stands", time_global() == before.stood, time_global() - before.stood) end)
held("lefty", -1, 900)
held("leftx", 1, 500)
held("rightx", 0.6, 500)
step(300, function() check("flies", device().cam_pos:distance_to(before.at) > 1, device().cam_pos:distance_to(before.at)) end)
shot("flown")
-- What stands in the middle of the picture is what the camera looks at, and not the player.
local function check_view(name)
	step(0, function()
		local cam = device()
		local at = game.world2ui(vector():mad(cam.cam_pos, cam.cam_dir, 5))
		check(name, math.abs(at.x - 512) < 3 and math.abs(at.y - 384) < 3, string.format("%.1f %.1f, fov %.1f", at.x, at.y, cam.fov))
	end)
end
step(0, function() before.fov = device().fov end)
tap("dpright")
tap("dpright")
tap("dpdown")
tap("dpright")
step(300, function() check("lens", device().fov < before.fov - 1, before.fov .. " -> " .. device().fov) end)
check_view("view-stands")
for page = 2, qa_pages or 5 do
	tap("rightshoulder", 250)
	shot("page_" .. page)
end
tap("rightstick", 300)
tap("x", 300)
shot("bare", 900)
tap("y", 300)
step(900, function() check("time-goes", time_global() > before.stood, time_global() - before.stood) end)
check_view("view-runs")
shot("runs", 100)
tap("back", 300)
shot("paced", 300)
tap("y", 300)
tap("start", 300)
tap("rightstick", 1200)
shot("back_panel", 300)
tap("b", 300)
step(900, function()
	local now = seen()
	check("camera-back", now.at:distance_to(before.at) < 0.3, now.at:distance_to(before.at))
	check("weather-back", now.weather == before.weather and math.abs(now.hour - before.hour) < 30, before.weather .. " -> " .. now.weather .. ", " .. now.hour - before.hour)
end)
step(600, function() check("time-goes-on", time_global() > before.time, time_global() - before.time) end)
shot("closed", 100)
key("f11", 900)
step(500, function() before.stood = time_global() end)
step(600, function() check("opens-by-key", time_global() == before.stood, time_global() - before.stood) end)
key("e")
key("down")
key("right")
shot("keyboard")
-- The player is seen from without by his whole figure, with what he carries; the camera does not fly farther than it may.
step(0, function() cmd("dar_key s 1") end)
step(900, function() cmd("dar_key s 0") end)
key("right")
key("e")
key("down")
key("right")
key("tab")
shot("player")
key("tab")
key("q")
key("down")
key("down")
key("right")
key("tab")
shot("posed")
key("tab")
step(0, function() cmd("dar_key kLSHIFT 1") cmd("dar_key kSPACE 1") end)
step(6000, function()
	cmd("dar_key kLSHIFT 0") cmd("dar_key kSPACE 0")
	local far = device().cam_pos:distance_to(before.at)
	check("within-reach", far < 20.5, far)
end)
key("escape", 300)
step(900, function() check("closes-by-key", time_global() > before.stood, time_global() - before.stood) end)
step(500, function() before = saves() end)
tap("start", 300)
shot("menu", 1500)
tap("dpdown", 300)
shot("menu_second", 300)
tap("a", 300)
step(3500, function()
	check("menu-closed", not device():is_paused(), device():is_paused())
	check("saved", saves() ~= before, saves())
end)
shot("after_save", 100)
step(200, function()
	pad("disconnect")
	printf(string.format("[qa] photo DONE %d/%d", passed, total))
	printf("DA_WATER_PROBE_DONE")
	cmd("flush")
end)

local current, t0 = 1, 0
local function tick()
	if not db.actor then return false end
	frames = frames + 1
	if frames < 90 or not steps[current] then return false end
	local now = time_global_async()
	if current == 1 or now - t0 > steps[current][1] then
		t0 = now
		current = current + 1
		local ok, trouble = pcall(steps[current - 1][2])
		if not ok then printf("[qa] step %s FAIL %s", current - 1, tostring(trouble)) end
	end
	return false
end

function on_game_start()
	-- A call of the level goes on while the time stands; the menu has its own update.
	local started
	RegisterScriptCallback("actor_on_update", function()
		if not started then
			started = true
			level.add_call(tick, function() end)
		end
	end)
	local update = ui_main_menu.main_menu.Update
	function ui_main_menu.main_menu:Update()
		update(self)
		tick()
	end
end
