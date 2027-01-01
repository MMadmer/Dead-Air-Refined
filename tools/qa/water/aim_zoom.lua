-- The aim zoom overlay reaches the weapons and what inherits from them: a section the overlay names,
-- a child that does not say the key itself, a scope variant with its own line. Then a scope in the
-- hands: the view waits for the weapon to come up to the eye, and the scope is turned from 4x down to
-- 1.2x and back. The numbers are the magnification against the whole scope, by the field of view.
--
--   tools\qa\Run-WaterQa.ps1 -Name aim-zoom -Scenario aim_zoom -Save qa_meadow -KeepShaderCache
local stage, t0, turns = 0, 0, 0
local plain, early, whole
local passed, count = 0, 0
local scoped = "wpn_ak74_ps01"
local checks = {
	{ "wpn_ak74", "scope_zoom_factor", 1.1 },
	{ "wpn_ak74_kobra", "scope_zoom_factor", 1.1 },
	{ "wpn_svd", "scope_zoom_factor", 1.1 },
	{ "wpn_9a91_ps01", "scope_zoom_factor", 4.0 },
}
local function check(what, got, want, near)
	local ok = got ~= nil and math.abs(got - want) < near
	count = count + 1
	if ok then passed = passed + 1 end
	printf("[qa] %s = %s (want %s) %s", what, tostring(got), tostring(want), ok and "PASS" or "FAIL")
end
local function act(name) return level.action_id(name) end
local function tap(name) level.press_action(act(name)) level.release_action(act(name)) end
local function width() return math.tan(math.rad(device().fov) / 2) end
local function zoom() return 4 * whole / width() end

local function check_configs()
	local ini = system_ini()
	for _, c in ipairs(checks) do
		check(c[1] .. "." .. c[2], ini:section_exist(c[1]) and ini:r_float_ex(c[1], c[2]) or nil, c[3], 1e-4)
	end
	-- the engine reads on/yes/true/1 as a true bool (CInifile::r_bool)
	check("wpn_9a91_ps01.scope_dynamic_zoom", ini:r_string_ex("wpn_9a91_ps01", "scope_dynamic_zoom") == "on" and 1 or 0, 1, 0.5)
end

local function on_update()
	if not db.actor or stage == 7 then return end
	device():pause(false)
	local now = time_global()
	local function after(ms) return now - t0 > ms end
	local function go(to) t0 = now stage = to end
	if stage >= 3 then level.hold_action(act("wpn_zoom")) end

	if stage == 0 then
		check_configs()
		get_console():execute("g_god on")
		alife():create(scoped, db.actor:position(), db.actor:level_vertex_id(), db.actor:game_vertex_id(), db.actor:id())
		go(1)
	elseif stage == 1 and after(2000) then
		local w = db.actor:object(scoped)
		if w then db.actor:move_to_slot(w, 3) end
		db.actor:activate_slot(3)
		go(2)
	elseif stage == 2 and after(7000) then
		plain = device().fov
		early = plain
		level.press_action(act("wpn_zoom"))
		go(3)
	elseif stage == 3 and not after(60) then
		early = math.min(early, device().fov)
	elseif stage == 3 and after(2000) then
		local held = db.actor:active_item()
		check("the scoped rifle is in the hands", held and held:section() == scoped and 1 or 0, 1, 0.5)
		check("the view while the weapon comes up", early, plain, 2)
		whole = width()
		check("the scope magnifies", math.tan(math.rad(plain) / 2) / whole, 4, 1.5)
		tap("wpn_zoom_dec")
		go(4)
	elseif stage == 4 and after(400) then
		check("one turn down", zoom(), 3.3, 0.05)
		go(5)
	elseif stage == 5 and after(200) then
		if turns < 5 then
			turns = turns + 1
			tap("wpn_zoom_dec")
			go(5)
		else
			check("all the way down", zoom(), 1.2, 0.03)
			tap("wpn_zoom_inc")
			go(6)
		end
	elseif stage == 6 and after(400) then
		check("one turn up", zoom(), 1.9, 0.04)
		level.release_action(act("wpn_zoom"))
		printf(string.format("[qa] DONE %d/%d", passed, count))
		printf("DA_WATER_PROBE_DONE")
		get_console():execute("flush")
		stage = 7
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end
