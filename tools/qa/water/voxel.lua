-- The voxel terrain of a level (docs/dead-air/VOXEL_TERRAIN.md) looked at from the places of a plan, each a shot, then
-- the frame's cost over it. The level needs a level.voxels in its folder (xrVoxelTest make). Header:
--   qa_voxel_middle = {x, y, z}   the terrain's middle, its ground near it
--   qa_voxel_plan = "dx,dy,dz,heading,pitch[,name[,command&command]];..."   metres from the middle, degrees; the
--       commands run before the shot, "=name" calls qa_voxel_steps[name]
--   qa_voxel_steps = { name = function(say) ... end }   what a plan's place does beside commands (an edit, a body, a save)
--   qa_voxel_run = "<command>;<command>"   console commands before the first shot
--   qa_voxel_cost = <seconds>   of measurement at the first place, 0 for none
--   qa_voxel_compare = "<command>;<command>"   each measured as long, one after the other
--
--   tools\qa\Run-WaterQa.ps1 -Name voxel -Scenario voxel -Save "admin - autosave" -ExtraArgs "-r6" -Globals '...'
local c = get_console()
local frames, t0, stage, index = 0, 0, "start", 0
local plan, compare = {}, {}
local logging, measured = false, nil

local function cmd(s) c:execute(s) end
local function say(s) printf(s) cmd("flush") end

local function place(p)
	local m = qa_voxel_middle
	level.set_cam_custom_position_direction(vector():set(m[1] + p[1], m[2] + p[2], m[3] + p[3]),
		vector():set(math.rad(p[4]), math.rad(p[5]), 0), 0, false, false)
end

local function on_update()
	if not db.actor then return end
	device():pause(false)
	frames = frames + 1
	if frames < 120 then return end
	local now = time_global()
	local function go(s) stage, t0 = s, now end

	if stage == "start" then
		cmd("g_god on")
		cmd("hud_draw off")
		for item in string.gmatch(qa_voxel_run or "", "[^;]+") do cmd(item) end
		for item in string.gmatch(qa_voxel_compare or "", "[^;]+") do compare[#compare + 1] = item end
		for item in string.gmatch(qa_voxel_plan or "0,12,-40,0,-15", "[^;]+") do
			local p = {}
			for v in string.gmatch(item, "[^,]+") do p[#p + 1] = tonumber(v) or v end
			plan[#plan + 1] = p
		end
		local a = db.actor:position()
		say(string.format("[qa] voxel level %s, the player at %.1f,%.1f,%.1f, hour %s", level.name(), a.x, a.y, a.z, level.get_time_hours()))
		index = 1
		go("move")
	elseif stage == "move" then
		place(plan[index])
		if plan[index][7] then
			for item in string.gmatch(plan[index][7], "[^&]+") do
				if item:sub(1, 1) == "=" then qa_voxel_steps[item:sub(2)](say) else cmd(item) end
			end
			plan[index][7] = nil
		end
		if now - t0 > 2500 then
			say(string.format("[qa] voxel shot %s %s", index, tostring(plan[index][6] or "")))
			cmd("r__screenshot_every 1")
			go("shot")
		end
	elseif stage == "shot" then
		place(plan[index])
		cmd("r__screenshot_every 0")
		if now - t0 > 1300 then
			index = index + 1
			if plan[index] then return go("move") end
			index = 1
			go("cost")
		end
	elseif stage == "cost" then
		place(plan[1])
		if #compare > 0 then
			-- A second for the change to settle, then the cost.
			if not measured then
				cmd(compare[1])
				say("[qa] voxel with " .. compare[1])
				measured = now
			elseif now - measured > 2000 and not logging then
				cmd("r__gpu_log 100")
				logging = true
			elseif now - measured > 2000 + (qa_voxel_cost or 10) * 1000 then
				cmd("r__gpu_log 0")
				logging, measured = false, nil
				table.remove(compare, 1)
			end
			t0 = now
			return
		end
		if not logging then cmd("r__gpu_log 100") logging = true end
		if now - t0 > (qa_voxel_cost or 10) * 1000 then
			say("[qa] DA_WATER_PROBE_DONE")
			cmd("quit")
			go("over")
		end
	end
end

function on_game_start() RegisterScriptCallback("actor_on_update", on_update) end
