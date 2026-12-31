-- steMPC: adds finished stems to the project's sample pool. It has no controls of its own.
-- MPC connects scripts to MIDI ports only while it starts, so this one has none (the .ini names no port): it looks at a
-- small file next to itself, where the service (stemmerd) leaves its jobs. MPC gives unverified scripts no file functions
-- (mpc.filesystem is empty, io is missing), so a job is a line of Lua for loadfile, `return "<id>;<job>;end"`, and
-- answers are printed: they go to the system log, where the service reads them. Paths and names travel as hex.
local dev = stempc
local ROOTS = { "/nvme", "/storage", "/data/UserData", "/sdcard" }
local FOLDER = "/MPC Documents/Devices/steMPC/"
local IDLE_MS = 500
local TICK_MS = 150

local LOOK_EVERY = 4 -- idle ticks between looks at the pool

local dir, job, doneId, waited = nil, nil, nil, 0
local seen, idle, screen = nil, 0, nil

local function log(msg)
	print("stempc: " .. tostring(msg))
end

local function unhex(s)
	return (s:gsub("%x%x", function(h)
		return string.char(tonumber(h, 16))
	end))
end

-- To MPC an insert effect's own screen is a popup, and that is where steMPC is used from.
local OURS = {
	["No Popup"] = true,
	["Insert Effect Parameter Edit"] = true,
	["Insert Effects List"] = true,
	["Track Edit"] = true,
}

local function popupOpen() -- the name of a window that may be busy with the project; loading waits for it to close
	local ok, p = pcall(function()
		return mpc.engineMode.CurrentPopup.value
	end)
	return ok and p ~= nil and p ~= "" and not OURS[p] and tostring(p)
end

local function poolNames()
	local names = {}
	local ok, list = pcall(mpc.samples.GetSampleNames)
	if ok and list then
		for _, n in pairs(list) do
			names[tostring(n)] = true
		end
	end
	return names, ok
end

local function watchPool() -- tell the service when the project's samples change
	-- An edited sample keeps its name, so names alone don't show it. Editing is done on another screen: look again on the way back.
	local _, popup = pcall(function()
		return mpc.engineMode.CurrentPopup.value
	end)
	local opened = popup ~= screen and popup == "Insert Effect Parameter Edit"
	screen = popup
	if opened then
		log("pool opened")
	end
	idle = idle + 1
	if idle % LOOK_EVERY ~= 1 then
		return
	end
	local names, ok = {}, nil
	ok = pcall(function()
		for _, n in pairs(mpc.samples.GetSampleNames()) do
			names[#names + 1] = tostring(n)
		end
	end)
	local now = table.concat(names, "\n")
	if ok and now ~= seen then
		seen = now
		log("pool changed")
	end
end

local function answer(id, n, note)
	log("answer " .. id .. ";" .. n .. ";" .. note .. ";end")
end

local function readText()
	for _, root in ipairs(dir and { dir } or ROOTS) do
		local f = loadfile(root .. FOLDER .. "pool-job", "t", {}) -- nil when it isn't there
		local ok, text = pcall(f or error)
		if ok and type(text) == "string" then
			dir = root
			return text
		end
	end
end

-- "<id>;ping;end" (is the script there?), "<id>;list;end" (what is in the pool), "<id>;stop;end" "<id>;remove;<name>:<name>;...;end"
-- or "<id>;add;<path>:<name>;...;end"
local function readJob()
	local text = readText()
	if not text then
		return nil
	end
	local parts = {}
	for p in text:gmatch("[^;]+") do
		parts[#parts + 1] = p
	end
	if #parts < 3 or parts[#parts] ~= "end" then
		return nil
	end
	local j = { id = parts[1], kind = parts[2], files = {}, at = 1, added = 0 }
	for i = 3, #parts - 1 do
		local path, name = parts[i]:match("^(%x+):(%x+)$")
		if not path then
			return nil
		end
		j.files[#j.files + 1] = { path = unhex(path), name = unhex(name) }
	end
	return j
end

local function finish(n, note)
	doneId = job.id
	answer(job.id, n, note)
	job = nil
	dev.timer.Start(IDLE_MS)
end

local function hex(s)
	return (tostring(s):gsub(".", function(c)
		return string.format("%02x", c:byte())
	end))
end

-- MPC doesn't tell where a sample's file is; the service finds it by name and length.
local function describe(name)
	local ok, data = pcall(mpc.samples.GetSampleMetadata, name)
	local n = ok and type(data) == "table" and tonumber(data._samples) or 0
	return hex(name) .. "," .. string.format("%d", math.floor(n))
end

local LIST_STEP = 20 -- samples per tick
local function listPool()
	if not job.names then
		job.names = {}
		for name in pairs(poolNames()) do
			job.names[#job.names + 1] = name
		end
	end
	local out = {}
	while #out < LIST_STEP and job.names[job.at] do
		out[#out + 1] = describe(job.names[job.at])
		job.at = job.at + 1
	end
	if #out > 0 then -- in parts, since a log line has a limit
		log("part " .. job.id .. ";" .. table.concat(out, "|"))
	else
		finish(#job.names, "list")
	end
end

local function playing() -- MPC's state values are objects with a .value
	local ok, p = pcall(function()
		return mpc.sequencer.Playing.value
	end)
	return ok and p == true
end

local function stopPlayback()
	if playing() then
		pcall(mpc.sequencer.Stop)
	end
	finish(playing() and 0 or 1, "stop")
end

local function removeSamples()
	for i = job.at, #job.files do
		local name = job.files[i].name
		if poolNames()[name] then
			local ok, err = pcall(mpc.samples.RemoveSample, name)
			if not ok then
				log(err)
			end
		end
		job.at = i + 1
	end
	local names, n = poolNames(), 0
	for _, f in ipairs(job.files) do
		if not names[f.name] then
			n = n + 1
		end
	end
	waited = waited + 1
	if n < #job.files and waited * TICK_MS < 3000 then
		return -- it may take a moment
	end
	finish(n, "remove")
end

function dev.OnLoad()
	job, waited, seen, idle = nil, 0, nil, 0
	local old = readJob() -- left from before MPC started: not for this project
	doneId = old and old.id
	dev.timer.Start(IDLE_MS)
	log("ready")
end

function dev.OnUnload()
	dev.timer.Stop()
	job = nil
end

function dev.HandleTimer()
	if not job then
		local j = readJob()
		if not j or j.id == doneId then
			return watchPool()
		end
		job, waited = j, 0
		if j.kind == "stop" then
			return stopPlayback()
		elseif j.kind ~= "add" and j.kind ~= "remove" and j.kind ~= "list" then
			return finish(1, "ping")
		end
		dev.timer.Start(TICK_MS)
		return
	end
	if job.kind == "list" then
		return listPool()
	end
	local window = popupOpen()
	if window then
		waited = waited + 1
		if waited * TICK_MS > 15000 then
			log("part " .. job.id .. ";" .. hex(window))
			finish(job.added, "popup")
		end
		return
	end
	if job.kind == "remove" then
		return removeSamples()
	end
	-- all in one go: MPC opens a progress window for each sample, which flashes when there is time between them
	while job.files[job.at] do
		local f = job.files[job.at]
		local names = poolNames()
		local name, n = f.name, 1
		while names[name] do
			n = n + 1
			name = f.name .. " " .. n
		end
		local ok, err = pcall(mpc.samples.AddSample, f.path, name)
		if not ok then
			log(err)
		end
		f.added, f.ok = name, ok
		job.at = job.at + 1
	end
	-- count what really arrived; AddSample returns nothing
	local names, readable = poolNames()
	local n = 0
	for _, x in ipairs(job.files) do
		if x.ok and (names[x.added] or not readable) then
			n = n + 1
		end
	end
	waited = waited + 1
	if n < #job.files and waited * TICK_MS < 5000 then
		return -- loading may finish a little later
	end
	finish(n, "ok")
end

function dev.HandleMIDINoteOn() end
function dev.HandleMIDINoteOff() end
function dev.HandleMIDICC() end
function dev.HandleMIDISysex() end
