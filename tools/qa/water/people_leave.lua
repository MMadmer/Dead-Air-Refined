-- People leave the level while they are busy with something: all of them are released in one frame. Their binders say
-- goodbye over the next frames and need what the scripts keep of them until then, whoever sits in a camp most of all.
--
--   tools\qa\stand\Invoke-Stand.ps1 -Name people-leave -Scenario people_leave -Save <a save beside a camp>
--
-- qa_first: Lua to run once the level stands, before anybody leaves. qa_wait: seconds from it to their leave, 15 by default.
local started, asked, left

local function say(...) printf("[qa] " .. string.format(...)) end

local function online_people()
	local found = {}
	for id, storage in pairs(db.storage) do
		local npc = storage.object
		if id ~= 0 and npc and IsStalker(npc) and npc:alive() and level.object_by_id(id) then
			found[id] = storage.registred_camp or false
		end
	end
	return found
end

local function leave()
	local people, camps = 0, 0
	left = {}
	for id, camp in pairs(online_people()) do
		people = people + 1
		if camp then camps = camps + 1 end
		left[#left + 1] = id
		safe_release_manager.release(alife():object(id))
	end
	say("people released %d, out of camps %d", people, camps)
end

local function look()
	local there, kept = 0, 0
	for _, id in ipairs(left) do
		if level.object_remains(id) or alife():object(id) then there = there + 1 end
		if db.storage[id] then kept = kept + 1 end
	end
	say("still there %d, storages kept %d, waiting for their release %d", there, kept, safe_release_manager.pending_count())
	say("DA_WATER_PROBE_DONE")
end

local function on_update()
	local now = time_global()
	started = started or now
	if not asked and now - started > 5000 then
		asked = now
		if qa_first then assert(loadstring(qa_first))() end
	elseif asked and not left and now - asked > (qa_wait or 15) * 1000 then
		leave()
	elseif left and left.at and now - left.at > 5000 then
		look()
		UnregisterScriptCallback("actor_on_update", on_update)
	elseif left and not left.at then
		left.at = now
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end
