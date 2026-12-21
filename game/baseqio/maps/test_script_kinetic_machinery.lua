-- Companion Lua Outer Planetary Satellite Ring (active when compiled with G_ENABLE_LUA_SCRIPTING)

local satellites = {}
local workVec = vector.Construct(0, 0, 0)
local tickDeg = 0
local SAT_COUNT = 16
local CENTER_X = 0
local CENTER_Y = 64

function updateOuterSatellites(self)
	tickDeg = tickDeg + 2.0
	if tickDeg >= 360.0 then
		tickDeg = tickDeg - 360.0
	end
	for s = 1, SAT_COUNT do
		local sAng = tickDeg + (s - 1) * (360.0 / SAT_COUNT)
		local sx = CENTER_X + 168.0 * qmath.cos(sAng)
		local sy = CENTER_Y + 168.0 * qmath.sin(sAng)
		local sz = 216.0 + 40.0 * qmath.sin(sAng * 2.0)
		vector.Set(workVec, sx, sy, sz)
		satellites[s]:SetOrigin(workVec)
	end
end

function G_InitGame()
	for s = 1, SAT_COUNT do
		local sat = entity.Spawn("ModelEntity")
		sat:SetRenderModel("models/qiotests/kinetic_machinery/orrery_satellite.obj")
		vector.Set(workVec, CENTER_X + 168.0, CENTER_Y, 216.0)
		sat:SetOrigin(workVec)
		satellites[s] = sat
	end
	satellites[1]:AddEventHandler("runFrame", updateOuterSatellites)
end
