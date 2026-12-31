-- Runs plugin/script/stempc.lua against a stand-in for MPC. Usage: lua plugin/tests/script_test.lua
local files, pool, popup, stopped, timer, order = {}, { ["Kick"] = true }, "No Popup", 0, nil, {}
local failAdd = false
stempc = {
	timer = {
		Start = function(ms)
			timer = ms
		end,
		Stop = function()
			timer = nil
		end,
	},
}
mpc = {
	engineMode = { CurrentPopup = setmetatable({}, {
		__index = function()
			return popup
		end,
	}) },
	sequencer = { Playing = { value = true } },
	samples = {
		AddSample = function(p, n)
			if failAdd then
				error("no")
			end
			pool[n] = true
			order[#order + 1] = p .. "|" .. n
		end,
		RemoveSample = function(n)
			if n == "Stuck" then
				error("no")
			end
			pool[n] = nil
		end,
		GetSampleMetadata = function(n)
			if n == "Odd" then
				error("no")
			end
			return { _name = n, _samples = 661500, _channels = 2 }
		end,
		GetSampleNames = function()
			local t = {}
			for n in pairs(pool) do
				t[#t + 1] = n
			end
			return t
		end,
	},
	filesystem = {}, -- as in MPC 3.11: nothing in it for unverified scripts
}
mpc.sequencer.Stop = function()
	stopped, mpc.sequencer.Playing.value = stopped + 1, false
end
io_, os_ = io, os
io, os = nil, nil -- MPC has neither
print_ = print
local said = {}
print = function(m)
	said[#said + 1] = m
end
loadfile_ = loadfile
loadfile = function(p, mode, env)
	assert(mode == "t" and next(env) == nil, "a job must not be able to do anything")
	if not files[p] then
		return nil, "cannot open " .. p
	end
	return load(files[p], p, mode, env)
end
dofile("plugin/script/stempc.lua")
local s, D = stempc, "/nvme/MPC Documents/Devices/steMPC/"
local function hex(x)
	return (x:gsub(".", function(c)
		return string.format("%02x", c:byte())
	end))
end
local function job(text)
	files[D .. "pool-job"] = 'return "' .. text .. '"\n'
end
local function answered()
	local a
	for _, m in ipairs(said) do
		a = m:match("^stempc: answer (.*)$") or a
	end
	return a
end
local function parts(id)
	local a = {}
	for _, m in ipairs(said) do
		a[#a + 1] = m:match("^stempc: part " .. id .. ";(.*)$")
	end
	return a
end
local function put(id, list)
	local t = { id, "add" }
	for _, f in ipairs(list) do
		t[#t + 1] = hex(f[1]) .. ":" .. hex(f[2])
	end
	job(table.concat(t, ";") .. ";end")
end
local function eq(a, b, what)
	if a ~= b then
		error(what .. ": got " .. tostring(a) .. ", want " .. tostring(b), 2)
	end
end

local function run() -- until the job is answered and the script idles again
	local n = 0
	repeat
		s.HandleTimer()
		n = n + 1
	until timer == 500 or n > 500
	s.HandleTimer() -- the same job, still there: must not run twice
end

s.OnLoad()
eq(timer, 500, "no job file yet: it keeps looking")
s.HandleTimer()
eq(answered(), nil, "no job file yet")
job("0;end")
s.OnLoad()
eq(timer, 500, "waiting for jobs")
s.HandleTimer()
eq(answered(), nil, "idle")
local function changes()
	local n = 0
	for _, m in ipairs(said) do
		n = n + (m == "stempc: pool changed" and 1 or 0)
	end
	return n
end
local before = changes()
eq(before > 0, true, "says once what is there")
for _ = 1, 8 do
	s.HandleTimer()
end
eq(changes(), before, "nothing changed")
pool["New"] = true
for _ = 1, 4 do
	s.HandleTimer()
end
eq(changes(), before + 1, "a new sample")
pool["New"] = nil
put("a", { { "/x/My Beat's Stems/é 1.wav", "My Beat Drums" }, { "/x/b.wav", "Kick" } })
run()
eq(answered(), "a;2;ok;end", "answer")
eq(order[1], "/x/My Beat's Stems/é 1.wav|My Beat Drums", "path with spaces")
eq(order[2], "/x/b.wav|Kick 2", "a name already in the pool")
eq(#order, 2, "added once")
put("b", { { "/x/c.wav", "C" } })
popup = "Browser"
s.HandleTimer()
s.HandleTimer()
eq(#order, 2, "nothing is added under a popup")
popup = "No Popup"
run()
eq(answered(), "b;1;ok;end", "after the popup")
put("c", { { "/x/d.wav", "D" } })
popup = "Stuck"
run()
eq(answered(), "c;0;popup;end", "stuck popup")
eq(parts("c")[1], hex("Stuck"), "and which one")
popup = "Insert Effect Parameter Edit"
put("c2", { { "/x/d2.wav", "D2" } })
run()
eq(answered(), "c2;1;ok;end", "steMPC's own screen is no obstacle")
popup, failAdd = "No Popup", true
put("d", { { "/x/e.wav", "E" } })
run()
eq(answered(), "d;0;ok;end", "a failed add is not counted")
job("e;stop;end")
s.HandleTimer()
eq(stopped, 1, "stop")
eq(answered(), "e;1;stop;end", "stopped")
job("f;stop;end")
s.HandleTimer()
eq(stopped, 1, "already stopped")
pool, popup = { ["My Kick"] = true }, "Browser" -- listing is safe under a popup
job("l;list;end")
run()
eq(answered(), "l;1;list;end", "a list")
eq(table.concat(parts("l"), "/"), hex("My Kick") .. ",661500", "name and length")
pool, popup = { Odd = true }, "No Popup"
job("m;list;end")
run()
eq(parts("m")[1], hex("Odd") .. ",0", "a sample MPC can't describe")
pool = {}
job("n;list;end")
run()
eq(answered(), "n;0;list;end", "an empty pool")
for i = 1, 45 do
	pool["S" .. i] = true
end
job("o;list;end")
run()
eq(answered(), "o;45;list;end", "more than one tick's worth")
eq(#parts("o"), 3, "in parts")
local _, bars = table.concat(parts("o"), "|"):gsub("|", "")
eq(bars, 44, "all of them")
pool = { ["My Kick"] = true, Snare = true, Stuck = true, Hat = true }
job("r;remove;" .. hex("My Kick") .. ":" .. hex("My Kick") .. ";" .. hex("Hat") .. ":" .. hex("Hat") .. ";end")
run()
eq(answered(), "r;2;remove;end", "removed")
eq(pool["My Kick"] == nil and pool.Hat == nil and pool.Snare and pool.Stuck, true, "only those")
job("r2;remove;" .. hex("Stuck") .. ":" .. hex("Stuck") .. ";" .. hex("Snare") .. ":" .. hex("Snare") .. ";end")
run()
eq(answered(), "r2;1;remove;end", "one that MPC keeps")
job("p;ping;end")
s.HandleTimer()
eq(answered(), "p;1;ping;end", "ping")
job("g;add;zz:11;end")
s.HandleTimer()
eq(timer, 500, "a damaged job")
put("h", { { "/x/h.wav", "H" } })
s.OnLoad()
s.HandleTimer()
eq(answered(), "p;1;ping;end", "a job from before MPC started is ignored")
s.OnUnload()
eq(timer, nil, "unloaded")
print_("script test: all passed")
