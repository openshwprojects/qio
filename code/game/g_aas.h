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
// g_aas.h - AI navigation using Quake3 / RTCW .aas files
#ifndef __G_AAS_H__
#define __G_AAS_H__

#include <shared/aasFile.h>

enum aasSize_e {
	// player sized AI (RTCW <map>_b0.aas, Quake3 <map>.aas)
	AAS_SIZE_NORMAL,
	// big AI (RTCW <map>_b1.aas: lopers, zombies...)
	AAS_SIZE_BIG,
	AAS_NUM_SIZES
};

class aasWorld_c {
	aasFile_c files[AAS_NUM_SIZES];
	bool bLoaded[AAS_NUM_SIZES];
public:
	aasWorld_c();

	// loads maps/<map>.aas or maps/<map>_b0.aas and maps/<map>_b1.aas
	bool loadForMap(const char *mapName);
	void clear();

	bool isLoaded() const {
		return bLoaded[AAS_SIZE_NORMAL] || bLoaded[AAS_SIZE_BIG];
	}
	const aasFile_c *getFile(aasSize_e size) const;
	// A* search over area reachabilities; fills outPoints with waypoints from 'from' to 'to'.
	// Returns false if there is no path.
	// With bAllowPartial, a path to the area closest to the goal is returned when the goal can't be reached
	// (then *bOutPartial is set to true). The last point is always 'to'.
	bool findPath(const vec3_c &from, const vec3_c &to, aasSize_e size, arraySTD_c<vec3_c> &outPoints, bool bAllowPartial = false, bool *bOutPartial = 0) const;
};

extern aasWorld_c g_aasWorld;
// number and total time of path searches since the last G_AAS_GetSearchStats call
void G_AAS_GetSearchStats(u32 &outCount, u32 &outMsec);

void G_LoadAAS(const char *mapName);
void G_ShutdownAAS();
// debug walker (aas_walkTo), called every game frame
void G_AAS_RunWalk();
// returns 0 if there is no AAS data or no path
class simplePathAPI_i *G_AAS_FindPath(const vec3_c &from, const vec3_c &to, aasSize_e size = AAS_SIZE_NORMAL);

#endif // __G_AAS_H__
