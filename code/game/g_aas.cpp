/*
============================================================================
Copyright (C) 2026 V.

This file is part of Qio source code.

Qio source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

Qio source code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software Foundation,
Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA,
or simply visit <http://www.gnu.org/licenses/>.
============================================================================
*/
// g_aas.cpp - AI navigation using Quake3 / RTCW .aas files
#include "g_local.h"
#include "g_aas.h"
#include "classes/Player.h"
#include <api/coreAPI.h>
#include <api/vfsAPI.h>
#include <api/simplePathAPI.h>
#include <api/physAPI.h>
#include <shared/trace.h>
#include <shared/autoCvar.h>
#include <shared/autoCmd.h>
#include <float.h>

static aCvar_c g_aas_disable("g_aas_disable","0");
static aCvar_c g_aas_printPaths("g_aas_printPaths","0");

aasWorld_c g_aasWorld;

aasWorld_c::aasWorld_c() {
	for(u32 i = 0; i < AAS_NUM_SIZES; i++) {
		bLoaded[i] = false;
	}
}
void aasWorld_c::clear() {
	for(u32 i = 0; i < AAS_NUM_SIZES; i++) {
		files[i].clear();
		bLoaded[i] = false;
	}
}
bool aasWorld_c::loadForMap(const char *mapName) {
	clear();
	str baseName = mapName;
	baseName.stripExtension();
	// strip "maps/" if present
	const char *name = baseName.c_str();
	if(!_strnicmp(name,"maps/",5))
		name += 5;
	str normal = va("maps/%s.aas",name);
	str b0 = va("maps/%s_b0.aas",name);
	str b1 = va("maps/%s_b1.aas",name);
	if(g_vfs->FS_FileExists(normal)) {
		bLoaded[AAS_SIZE_NORMAL] = !files[AAS_SIZE_NORMAL].loadFile(normal);
	} else if(g_vfs->FS_FileExists(b0)) {
		bLoaded[AAS_SIZE_NORMAL] = !files[AAS_SIZE_NORMAL].loadFile(b0);
	}
	if(g_vfs->FS_FileExists(b1)) {
		bLoaded[AAS_SIZE_BIG] = !files[AAS_SIZE_BIG].loadFile(b1);
	}
	for(u32 i = 0; i < AAS_NUM_SIZES; i++) {
		if(bLoaded[i]) {
			g_core->Print("G_LoadAAS: %s (version %i): %i areas, %i reachabilities, %i clusters\n",
				files[i].getFileName(),files[i].getVersion(),files[i].getNumAreas(),files[i].getNumReachabilities(),files[i].getNumClusters());
		}
	}
	return isLoaded();
}
const aasFile_c *aasWorld_c::getFile(aasSize_e size) const {
	if(bLoaded[size])
		return &files[size];
	// fall back to the other size
	for(u32 i = 0; i < AAS_NUM_SIZES; i++) {
		if(bLoaded[i])
			return &files[i];
	}
	return 0;
}
// A* over areas. Node cost is reachability travel time (1/100 s), the heuristic is
// straight distance divided by running speed, so it never overestimates.
enum {
	AAS_SEARCH_FAILED,
	AAS_SEARCH_FOUND,
	AAS_SEARCH_PARTIAL
};
struct aasSearchNode_s {
	float g;
	float f;
	int parentArea;
	int viaReach;
	int heapIndex;
	u32 searchId;
	bool bClosed;
};
class aasSearch_c {
	arraySTD_c<aasSearchNode_s> nodes;
	arraySTD_c<int> heap;
	u32 searchId;

	bool less(int a, int b) const {
		return nodes[a].f < nodes[b].f;
	}
	void swapHeap(int i, int j) {
		int t = heap[i];
		heap[i] = heap[j];
		heap[j] = t;
		nodes[heap[i]].heapIndex = i;
		nodes[heap[j]].heapIndex = j;
	}
	void up(int i) {
		while(i > 0) {
			int parent = (i - 1) / 2;
			if(less(heap[i],heap[parent]) == false)
				break;
			swapHeap(i,parent);
			i = parent;
		}
	}
	void down(int i) {
		int count = heap.size();
		while(1) {
			int l = i * 2 + 1;
			int r = l + 1;
			int best = i;
			if(l < count && less(heap[l],heap[best]))
				best = l;
			if(r < count && less(heap[r],heap[best]))
				best = r;
			if(best == i)
				break;
			swapHeap(i,best);
			i = best;
		}
	}
public:
	aasSearch_c() {
		searchId = 0;
	}
	// returns AAS_SEARCH_FAILED, AAS_SEARCH_FOUND, or AAS_SEARCH_PARTIAL (path to the area closest to goal;
	// RTCW SP .aas files are split into parts by closed doors)
	int run(const aasFile_c &aas, int startArea, int goalArea, const vec3_c &goalPos, arraySTD_c<int> &outReachs, bool bAllowPartial) {
		outReachs.clear();
		u32 numAreas = aas.getNumAreas();
		if(nodes.size() != numAreas) {
			nodes.resize(numAreas);
			for(u32 i = 0; i < numAreas; i++) {
				nodes[i].searchId = 0;
			}
		}
		searchId++;
		heap.clear();
		// running speed in units per 1/100 second (Quake3 runs at 320 units/s)
		const float speed = 3.2f;
		aasSearchNode_s &s = nodes[startArea];
		s.searchId = searchId;
		s.g = 0.f;
		s.f = aas.getAreaCenter(startArea).dist(goalPos) / speed;
		s.parentArea = -1;
		s.viaReach = -1;
		s.bClosed = false;
		s.heapIndex = 0;
		heap.push_back(startArea);
		u32 expanded = 0;
		int bestArea = startArea;
		float bestH = s.f;
		while(heap.size()) {
			int cur = heap[0];
			// pop
			int last = heap.size() - 1;
			swapHeap(0,last);
			heap.resize(last);
			if(heap.size())
				down(0);
			aasSearchNode_s &cn = nodes[cur];
			cn.bClosed = true;
			if(cur == goalArea) {
				walkBack(startArea,goalArea,outReachs);
				return AAS_SEARCH_FOUND;
			}
			float h = cn.f - cn.g;
			if(h < bestH) {
				bestH = h;
				bestArea = cur;
			}
			if(++expanded > numAreas * 2)
				break;
			const aasAreaSettings_s &as = aas.getAreaSettings(cur);
			for(int i = 0; i < as.numReachableAreas; i++) {
				int ri = as.firstReachableArea + i;
				const aasReachability_s &r = aas.getReachability(ri);
				int next = r.areaNum;
				if(next <= 0 || u32(next) >= numAreas)
					continue;
				int travelType = r.travelType & AASTRAVEL_TYPE_MASK;
				// movements Qio AI can't do
				if(travelType == AASTRAVEL_ROCKETJUMP || travelType == AASTRAVEL_BFGJUMP
					|| travelType == AASTRAVEL_GRAPPLEHOOK || travelType == AASTRAVEL_STRAFEJUMP
					|| travelType == AASTRAVEL_INVALID) {
					continue;
				}
				float g = cn.g + float(r.travelTime) + 1.f;
				aasSearchNode_s &nn = nodes[next];
				if(nn.searchId != searchId) {
					nn.searchId = searchId;
					nn.bClosed = false;
					nn.g = g;
					nn.f = g + aas.getAreaCenter(next).dist(goalPos) / speed;
					nn.parentArea = cur;
					nn.viaReach = ri;
					nn.heapIndex = heap.size();
					heap.push_back(next);
					up(nn.heapIndex);
				} else if(nn.bClosed == false && g < nn.g) {
					nn.f -= nn.g - g;
					nn.g = g;
					nn.parentArea = cur;
					nn.viaReach = ri;
					up(nn.heapIndex);
				}
			}
		}
		if(bAllowPartial && bestArea != startArea) {
			walkBack(startArea,bestArea,outReachs);
			return AAS_SEARCH_PARTIAL;
		}
		return AAS_SEARCH_FAILED;
	}
	void walkBack(int startArea, int endArea, arraySTD_c<int> &outReachs) const {
		outReachs.clear();
		int a = endArea;
		while(a != startArea) {
			outReachs.push_back(nodes[a].viaReach);
			a = nodes[a].parentArea;
		}
		// reverse
		for(u32 i = 0; i < outReachs.size() / 2; i++) {
			int t = outReachs[i];
			outReachs[i] = outReachs[outReachs.size() - 1 - i];
			outReachs[outReachs.size() - 1 - i] = t;
		}
	}
};
static aasSearch_c g_aasSearch;
static u32 g_aasNumSearches = 0;
static u32 g_aasSearchMsec = 0;

void G_AAS_GetSearchStats(u32 &outCount, u32 &outMsec) {
	outCount = g_aasNumSearches;
	outMsec = g_aasSearchMsec;
	g_aasNumSearches = 0;
	g_aasSearchMsec = 0;
}

bool aasWorld_c::findPath(const vec3_c &from, const vec3_c &to, aasSize_e size, arraySTD_c<vec3_c> &outPoints, bool bAllowPartial, bool *bOutPartial) const {
	if(bOutPartial)
		*bOutPartial = false;
	outPoints.clear();
	const aasFile_c *aas = getFile(size);
	if(aas == 0)
		return false;
	int startTime = g_core->Milliseconds();
	int startArea = aas->pointAreaNumNear(from);
	int goalArea = aas->pointAreaNumNear(to);
	g_aasNumSearches++;
	g_aasSearchMsec += g_core->Milliseconds() - startTime;
	if(startArea <= 0 || goalArea <= 0) {
		if(g_aas_printPaths.getInt()) {
			g_core->Print("aasWorld_c::findPath: no area for start (%i) or goal (%i)\n",startArea,goalArea);
		}
		return false;
	}
	arraySTD_c<int> reachs;
	bool bPartial = false;
	if(startArea != goalArea) {
		startTime = g_core->Milliseconds();
		int res = g_aasSearch.run(*aas,startArea,goalArea,to,reachs,bAllowPartial);
		g_aasSearchMsec += g_core->Milliseconds() - startTime;
		if(res == AAS_SEARCH_FAILED) {
			if(g_aas_printPaths.getInt()) {
				g_core->Print("aasWorld_c::findPath: no path from area %i to %i\n",startArea,goalArea);
			}
			return false;
		}
		bPartial = (res == AAS_SEARCH_PARTIAL);
	}
	if(bOutPartial)
		*bOutPartial = bPartial;
	outPoints.push_back(from);
	for(u32 i = 0; i < reachs.size(); i++) {
		const aasReachability_s &r = aas->getReachability(reachs[i]);
		outPoints.push_back(vec3_c(r.start[0],r.start[1],r.start[2]));
		outPoints.push_back(vec3_c(r.end[0],r.end[1],r.end[2]));
	}
	outPoints.push_back(to);
	if(g_aas_printPaths.getInt()) {
		g_core->Print("aasWorld_c::findPath: %i areas, %i points%s\n",reachs.size(),outPoints.size(),bPartial ? " (partial)" : "");
	}
	return true;
}

class aasPath_c : public simplePathAPI_i {
public:
	arraySTD_c<vec3_c> points;
	virtual u32 getNumPathPoints() const {
		return points.size();
	}
	virtual const vec3_c &getPointOrigin(u32 idx) const {
		return points[idx];
	}
};

void G_LoadAAS(const char *mapName) {
	if(g_aas_disable.getInt()) {
		g_aasWorld.clear();
		return;
	}
	g_aasWorld.loadForMap(mapName);
}
void G_ShutdownAAS() {
	g_aasWorld.clear();
}
class simplePathAPI_i *G_AAS_FindPath(const vec3_c &from, const vec3_c &to, aasSize_e size) {
	if(g_aasWorld.isLoaded() == false)
		return 0;
	aasPath_c *p = new aasPath_c;
	if(g_aasWorld.findPath(from,to,size,p->points,true) == false) {
		delete p;
		return 0;
	}
	return p;
}

// debug command: aas_testPath <x y z> - finds path from player 0 to point
static void G_AAS_TestPath_f() {
	if(g_core->Argc() < 4) {
		g_core->Print("usage: aas_testPath x y z\n");
		return;
	}
	vec3_c to(atof(g_core->Argv(1)),atof(g_core->Argv(2)),atof(g_core->Argv(3)));
	vec3_c from = G_GetPlayerOrigin(0);
	arraySTD_c<vec3_c> pts;
	int startTime = g_core->Milliseconds();
	bool bPartial = false;
	bool bOk = g_aasWorld.findPath(from,to,AAS_SIZE_NORMAL,pts,true,&bPartial);
	int ms = g_core->Milliseconds() - startTime;
	g_core->Print("aas_testPath: %s, %i points, %i ms\n",bOk ? (bPartial ? "partial" : "found") : "NOT found",pts.size(),ms);
	for(u32 i = 0; i < pts.size(); i++) {
		g_core->Print("  %i: %f %f %f\n",i,pts[i].x,pts[i].y,pts[i].z);
	}
}
static aCmd_c aas_testPath("aas_testPath",G_AAS_TestPath_f);

// debug "walker": moves player 0 along an AAS path (like noclip, but through the walkable areas),
// so triggers on the way are touched. aas_walkTo x y z [speed], aas_walkToEntity <targetname> [speed]
static arraySTD_c<vec3_c> g_walkPath;
static u32 g_walkIndex = 0;
static float g_walkSpeed = 320.f;
static bool g_walkActive = false;
// goals added by aas_walkAdd, visited in order
static arraySTD_c<vec3_c> g_walkQueue;
// closed door on the way: time when the walker used it (0 if it doesn't wait)
static u32 g_walkDoorTime = 0;
static const BaseEntity *g_walkIgnoredDoor = 0;
// path segment that was already checked for obstacles
static u32 g_walkCheckedIndex = 0;

static void G_AAS_StartWalk(const vec3_c &goal, float speed) {
	vec3_c from = G_GetPlayerOrigin(0);
	g_walkPath.clear();
	bool bPartial = false;
	if(g_aasWorld.findPath(from,goal,AAS_SIZE_NORMAL,g_walkPath,true,&bPartial) == false) {
		// no AAS area at start or goal (RTCW .aas has doors as solid): go straight
		g_core->Print("aas_walk: no path to %f %f %f, walking straight\n",goal.x,goal.y,goal.z);
		g_walkPath.clear();
		g_walkPath.push_back(from);
		g_walkPath.push_back(goal);
	}
	if(bPartial) {
		// the rest of the way isn't connected in .aas
		g_walkPath.push_back(goal);
	}
	g_walkIndex = 1;
	g_walkCheckedIndex = 0;
	g_walkSpeed = speed > 0.f ? speed : 320.f;
	g_walkActive = true;
	g_core->Print("aas_walk: %i points%s\n",g_walkPath.size(),bPartial ? " (partial)" : "");
}
static void G_AAS_WalkTo_f() {
	if(g_core->Argc() < 4) {
		g_core->Print("usage: aas_walkTo x y z [speed]\n");
		return;
	}
	vec3_c goal(atof(g_core->Argv(1)),atof(g_core->Argv(2)),atof(g_core->Argv(3)));
	G_AAS_StartWalk(goal,g_core->Argc() > 4 ? atof(g_core->Argv(4)) : 320.f);
}
static void G_AAS_WalkToEntity_f() {
	if(g_core->Argc() < 2) {
		g_core->Print("usage: aas_walkToEntity <targetname> [speed]\n");
		return;
	}
	arraySTD_c<BaseEntity*> ents;
	G_GetEntitiesWithTargetName(g_core->Argv(1),ents);
	if(ents.size() == 0) {
		g_core->Print("aas_walkToEntity: no entity %s\n",g_core->Argv(1));
		return;
	}
	G_AAS_StartWalk(ents[0]->getOrigin(),g_core->Argc() > 2 ? atof(g_core->Argv(2)) : 320.f);
}
// aas_walkAdd x y z: goes there after all of the previous goals
static void G_AAS_WalkAdd_f() {
	if(g_core->Argc() < 4) {
		g_core->Print("usage: aas_walkAdd x y z\n");
		return;
	}
	g_walkQueue.push_back(vec3_c(atof(g_core->Argv(1)),atof(g_core->Argv(2)),atof(g_core->Argv(3))));
}
static aCmd_c aas_walkAdd("aas_walkAdd",G_AAS_WalkAdd_f);
static aCmd_c aas_walkTo("aas_walkTo",G_AAS_WalkTo_f);
static aCmd_c aas_walkToEntity("aas_walkToEntity",G_AAS_WalkToEntity_f);

// returns true if the walker must wait for a door
static bool G_AAS_WalkCheckDoor(Player *pl, const vec3_c &pos, const vec3_c &target) {
	vec3_c dir = target - pos;
	dir.z = 0;
	float len = dir.len();
	if(len < 1.f)
		return false;
	dir *= 1.f / len;
	trace_c tr;
	vec3_c start = pos + vec3_c(0,0,32);
	tr.setupRay(start,start + dir * 48.f);
	if(g_physWorld->traceRay(tr,pl) == false)
		return false;
	BaseEntity *door = tr.getHitEntity();
	if(door == 0 || door == g_walkIgnoredDoor || door->isClosedDoor() == false)
		return false;
	if(g_walkDoorTime == 0) {
		g_walkDoorTime = g_time;
		g_core->Print("aas_walk: using door %s at %f %f %f\n",door->getTargetName(),pos.x,pos.y,pos.z);
		door->triggerBy(pl,pl);
	} else if(g_time - g_walkDoorTime > 1500) {
		g_core->Print("aas_walk: door %s is LOCKED, walking through it\n",door->getTargetName());
		g_walkIgnoredDoor = door;
		return false;
	}
	return true;
}
void G_AAS_RunWalk() {
	Player *pl = G_GetPlayer(0);
	if(pl == 0) {
		g_walkActive = false;
		g_walkQueue.clear();
		return;
	}
	if(g_walkActive == false) {
		if(g_walkQueue.size() == 0)
			return;
		vec3_c goal = g_walkQueue[0];
		g_walkQueue.erase(0);
		g_core->Print("aas_walk: next goal %f %f %f\n",goal.x,goal.y,goal.z);
		G_AAS_StartWalk(goal,0.f);
	}
	vec3_c pos = pl->getOrigin();
	if(g_walkIndex < g_walkPath.size() && G_AAS_WalkCheckDoor(pl,pos,g_walkPath[g_walkIndex]))
		return;
	g_walkDoorTime = 0;
	if(g_walkIndex < g_walkPath.size() && g_walkCheckedIndex != g_walkIndex) {
		// the walker goes through everything, but tell about places where a real player would stop
		g_walkCheckedIndex = g_walkIndex;
		vec3_c target = g_walkPath[g_walkIndex];
		trace_c tr;
		tr.setupRay(pos + vec3_c(0,0,40),target + vec3_c(0,0,40));
		if(g_physWorld->traceRay(tr,pl)) {
			BaseEntity *hit = tr.getHitEntity();
			if(hit == 0 || hit->isClosedDoor() == false) {
				g_core->Print("aas_walk: BLOCKED between (%.0f %.0f %.0f) and (%.0f %.0f %.0f) by %s '%s'\n",
					pos.x,pos.y,pos.z,target.x,target.y,target.z,hit ? hit->getClassName() : "world",hit ? hit->getTargetName() : "");
			}
		}
	}
	float step = g_walkSpeed * g_frameTime;
	while(step > 0.f && g_walkIndex < g_walkPath.size()) {
		// AAS points are bbox centers in RTCW (24 above the feet), Qio player origin is at the feet
		vec3_c target = g_walkPath[g_walkIndex];
		vec3_c d = target - pos;
		float len = d.len();
		if(len <= step) {
			pos = target;
			step -= len;
			g_walkIndex++;
		} else {
			pos += d * (step / len);
			step = 0.f;
		}
	}
	pl->setOrigin(pos);
	if(g_walkIndex >= g_walkPath.size()) {
		g_walkActive = false;
		g_core->Print("aas_walk: arrived at %f %f %f\n",pos.x,pos.y,pos.z);
	}
}
