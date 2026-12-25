-- A report's save left to run: the save loads, the game runs unattended for a while with
-- the AI and the simulation going, then the scenario ends - a crash on the way is the finding.
--   qa_soak_ms = 90000     how long the level runs after the first frames
--   qa_soak_inventory = false   run it with the inventory open (the actor menu's per-frame work)
--   qa_soak_load = "<save>"     then load this save qa_soak_loads (10) times more, the level run for qa_soak_again
--                          (8000) ms each time: what the memory grows by from load to load is a leak
--
-- "stat_memory" is told every half a minute and at every load.
--
--   tools\qa\Run-WaterQa.ps1 -Name army -Scenario soak -Save qa_army -Seconds 200
local frames, t0, told, again = 0, nil, 0, 0
local counter = "appdata\\qa_soak.tmp"
local on_update

local function cmd(s) get_console():execute(s) end

-- Which of the repeated loads this is; every load has a script machine of its own, so a file keeps the count.
local function loads_done()
	local f = qa_soak_load and io.open(counter, "r")
	if not f then return 0 end
	local n = tonumber(f:read("*a")) or 0
	f:close()
	return n
end

local function memory(what)
	printf("[qa] soak memory: " .. what .. ", lua " .. tostring(math.floor(collectgarbage("count"))) .. " KB")
	cmd("stat_memory")
	cmd("flush")
end

local function done()
	os.remove(counter)
	printf("DA_WATER_PROBE_DONE")
	cmd("flush")
	UnregisterScriptCallback("actor_on_update", on_update)
end

function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 120 then return end
	local now = time_global()
	if not t0 then
		t0, told, again = now, now, loads_done()
		cmd("g_god on")
		if qa_soak_inventory then
			local hud = get_hud()
			if hud then hud:ShowActorMenu() end
		end
		printf("[qa] soak start on " .. level.name())
		memory("load " .. again)
		return
	end
	if now - told > 30000 then
		told = now
		memory(tostring(math.floor((now - t0) / 1000)) .. " s")
	end
	if now - t0 < (again > 0 and (qa_soak_again or 8000) or qa_soak_ms or 90000) then return end

	local am = ActorMenu.get_actor_menu()
	printf("[qa] soak done after " .. tostring(math.floor((now - t0) / 1000)) .. " s, inventory " ..
		tostring(am ~= nil and am:IsShown()))
	if not qa_soak_load or again >= (qa_soak_loads or 10) then
		done()
		return
	end
	local f = io.open(counter, "w")
	f:write(tostring(again + 1))
	f:close()
	t0 = now
	cmd("load " .. qa_soak_load)
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end
