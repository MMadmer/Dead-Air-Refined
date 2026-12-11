-- How much of the game's Lua runs compiled: LuaJIT's own profiler samples the VM state (N compiled, I interpreted,
-- C inside a C function or outside Lua, G collector, J compiler) for qa_jitcover_seconds of play, and the trace
-- events say where recording ends and why. One line per state, then the interpreted lines and the abort sites that
-- cost the most:
-- "[qa] jitcover state <S> <samples> <share>%", "[qa] jitcover interp <samples> <file:line>",
-- "[qa] jitcover abort <count> <reason> <file:line>", "[qa] jitcover traces started=<n> stopped=<n> aborted=<n> flushed=<n>".

local profile = require("jit.profile")
local util = require("jit.util")

local reasons = {
	[0] = "error or hook while recording", "trace too short", "trace too long", "trace too deep",
	"too many snapshots", "blacklisted", "retry recording", "NYI bytecode", "leaving loop in root trace",
	"inner loop in root trace", "loop unroll limit", "bad argument type", "JIT disabled for function",
	"call unroll limit", "down-recursion", "NYI FastFunc variant", "NYI return to lower frame",
	"store with nil or NaN key", "missing metamethod", "looping index lookup", "NYI mixed sparse/dense table",
	"symbol not in cache", "NYI C type conversion", "NYI C function type", "guard would always fail",
	"too many PHIs", "persistent type instability", "mcode allocation failed", "machine code too long",
	"hit mcode limit", "too many spill slots", "inconsistent register allocation", "NYI IR instruction",
	"NYI PHI shuffling", "NYI register coalescing",
}

local seconds = qa_jitcover_seconds or 25
-- Starting the profiler flushes every trace: the warm-up lets the game compile them again.
local warmup = qa_jitcover_warmup or 40
local states, interp, aborts = {}, {}, {}
local started, stopped, aborted, flushed = 0, 0, 0, 0
local counting = false

local function where(func, pc)
	local info = func and util.funcinfo(func, pc)
	if not info or not info.source then return "?" end
	return string.format("%s:%s", info.source:gsub("^@", ""), tostring(info.currentline or info.linedefined or "?"))
end

local function on_sample(thread, samples, vmstate)
	if not counting then return end
	states[vmstate] = (states[vmstate] or 0) + samples
	if vmstate == "I" then
		local at = profile.dumpstack(thread, "pl", 1)
		interp[at] = (interp[at] or 0) + samples
	end
end

local function on_trace(what, tr, func, pc, otr, oex)
	if not counting then return end
	if what == "start" then
		started = started + 1
	elseif what == "stop" then
		stopped = stopped + 1
	elseif what == "flush" then
		flushed = flushed + 1
	elseif what == "abort" then
		aborted = aborted + 1
		local reason = type(otr) == "number" and (reasons[otr] or ("error " .. otr)) or tostring(otr)
		if reason == "NYI bytecode" or reason == "NYI FastFunc variant" then
			reason = reason .. " " .. tostring(oex)
		end
		local key = reason .. " | " .. where(func, pc)
		aborts[key] = (aborts[key] or 0) + 1
	end
end

local function top(map, limit, emit)
	local list = {}
	for k, v in pairs(map) do list[#list + 1] = { k, v } end
	table.sort(list, function(a, b) return a[2] > b[2] end)
	for i = 1, math.min(limit, #list) do emit(list[i][1], list[i][2]) end
end

local frames, stage, t0 = 0, 0, 0
local function on_update()
	if not db.actor then return end
	frames = frames + 1
	local now = time_global()
	if stage == 0 and frames >= 300 then
		profile.start("i1", on_sample)
		jit.attach(on_trace, "trace")
		t0, stage = now, 1
	elseif stage == 1 and now - t0 > warmup * 1000 then
		counting, t0, stage = true, now, 2
	elseif stage == 2 and now - t0 > seconds * 1000 then
		counting = false
		profile.stop()
		jit.attach(on_trace)
		local total = 0
		for _, v in pairs(states) do total = total + v end
		for _, s in ipairs({ "N", "I", "C", "G", "J" }) do
			-- the engine's printf takes no precision: the share is formatted here
			local share = string.format("%.1f", 100 * (states[s] or 0) / math.max(total, 1))
			printf("[qa] jitcover state %s %s %s%%", s, tostring(states[s] or 0), share)
		end
		printf("[qa] jitcover traces started=%s stopped=%s aborted=%s flushed=%s", tostring(started), tostring(stopped), tostring(aborted), tostring(flushed))
		top(interp, 25, function(k, v) printf("[qa] jitcover interp %s %s", tostring(v), k) end)
		top(aborts, 30, function(k, v) printf("[qa] jitcover abort %s %s", tostring(v), k) end)
		printf("DA_WATER_PROBE_DONE")
		get_console():execute("flush")
		stage = 3
	end
end

function on_game_start()
	RegisterScriptCallback("actor_on_update", on_update)
end
