-- Companion Lua 96-Node Toroidal Lissajous Crystal Swarm (active when compiled with G_ENABLE_LUA_SCRIPTING)
-- Note: Qio's Lua qmath.sin / qmath.cos take angles in DEGREES and vector.Set mutates in-place.

local swarmNodes = {}
local SWARM_COUNT = 96
local workPos = vector.Construct(0, 0, 0)
local workAng = vector.Construct(0, 0, 0)
local phaseDeg = 0.0

local crystalModels = {
	"models/qiotests/kinetic_swarm/swarm_octa_cyan.obj",
	"models/qiotests/kinetic_swarm/swarm_octa_magenta.obj",
	"models/qiotests/kinetic_swarm/swarm_octa_gold.obj"
}

function updateToroidalSwarm(self)
	phaseDeg = phaseDeg + 2.4
	if phaseDeg >= 360.0 then
		phaseDeg = phaseDeg - 360.0
	end

	for i = 1, SWARM_COUNT do
		local baseDeg = (i - 1) * (360.0 / SWARM_COUNT)
		local theta = baseDeg + phaseDeg * 0.75
		local phi = baseDeg * 3.0 + phaseDeg * 2.0
		local majorR = 360.0 + 78.0 * qmath.cos(phi)
		local sx = majorR * qmath.cos(theta)
		local sy = majorR * qmath.sin(theta)
		local sz = 320.0 + 78.0 * qmath.sin(phi)

		vector.Set(workPos, sx, sy, sz)
		swarmNodes[i]:SetOrigin(workPos)
	end
end

function G_InitGame()
	for i = 1, SWARM_COUNT do
		local node = entity.Spawn("ModelEntity")
		local mIdx = ((i - 1) % 3) + 1
		node:SetRenderModel(crystalModels[mIdx])
		local ang = (i - 1) * (360.0 / SWARM_COUNT)
		vector.Set(workPos, 360.0 * qmath.cos(ang), 360.0 * qmath.sin(ang), 320.0)
		node:SetOrigin(workPos)
		vector.Set(workAng, 0.0, ang, 0.0)
		swarmNodes[i] = node
	end
	swarmNodes[1]:AddEventHandler("runFrame", updateToroidalSwarm)
end
