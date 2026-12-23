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
// aasFile.h - loader for Quake3 (version 4 and 5) and RTCW (version 8)
// .aas "Area Awareness System" navigation files made by bspc.
//
// The file has a 124 byte header (ident "EAAS", version, bsp checksum and 14 lumps).
// In versions 5 and 8 header bytes 8..123 are scrambled with b[i] ^= i * 119.
// RTCW maps have two files: <map>_b0.aas (normal sized AI) and <map>_b1.aas (big AI).
#ifndef __AASFILE_H__
#define __AASFILE_H__

#include "array.h"
#include "str.h"
#include <math/vec3.h>

enum aasLump_e {
	AASLUMP_BBOXES,
	AASLUMP_VERTEXES,
	AASLUMP_PLANES,
	AASLUMP_EDGES,
	AASLUMP_EDGEINDEX,
	AASLUMP_FACES,
	AASLUMP_FACEINDEX,
	AASLUMP_AREAS,
	AASLUMP_AREASETTINGS,
	AASLUMP_REACHABILITY,
	AASLUMP_NODES,
	AASLUMP_PORTALS,
	AASLUMP_PORTALINDEX,
	AASLUMP_CLUSTERS,
	AAS_NUM_LUMPS
};

// reachability travel types (lower bits of aasReachability_s::travelType)
enum aasTravelType_e {
	AASTRAVEL_INVALID = 1,
	AASTRAVEL_WALK = 2,
	AASTRAVEL_CROUCH = 3,
	AASTRAVEL_BARRIERJUMP = 4,
	AASTRAVEL_JUMP = 5,
	AASTRAVEL_LADDER = 6,
	AASTRAVEL_WALKOFFLEDGE = 7,
	AASTRAVEL_SWIM = 8,
	AASTRAVEL_WATERJUMP = 9,
	AASTRAVEL_TELEPORT = 10,
	AASTRAVEL_ELEVATOR = 11,
	AASTRAVEL_ROCKETJUMP = 12,
	AASTRAVEL_BFGJUMP = 13,
	AASTRAVEL_GRAPPLEHOOK = 14,
	AASTRAVEL_DOUBLEJUMP = 15,
	AASTRAVEL_RAMPJUMP = 16,
	AASTRAVEL_STRAFEJUMP = 17,
	AASTRAVEL_JUMPPAD = 18,
	AASTRAVEL_FUNCBOB = 19,
	AASTRAVEL_TYPE_MASK = 0xFFFFFF
};

struct aasBBox_s {
	int presenceType;
	int flags;
	float mins[3];
	float maxs[3];
};
struct aasPlane_s {
	float normal[3];
	float dist;
	int type;
};
struct aasEdge_s {
	int v[2];
};
struct aasFace_s {
	int planeNum;
	int faceFlags;
	int numEdges;
	int firstEdge;
	int frontArea;
	int backArea;
};
struct aasArea_s {
	int areaNum;
	int numFaces;
	int firstFace;
	float mins[3];
	float maxs[3];
	float center[3];
};
// in RTCW files this struct has one more int (32 bytes instead of 28)
struct aasAreaSettings_s {
	int contents;
	int areaFlags;
	int presenceType;
	int cluster;
	int clusterAreaNum;
	int numReachableAreas;
	int firstReachableArea;
};
struct aasReachability_s {
	int areaNum;		// area this reachability leads to
	int faceNum;
	int edgeNum;
	float start[3];		// start point of the move
	float end[3];		// end point of the move (in areaNum)
	int travelType;
	unsigned short travelTime;	// in 1/100 seconds
};
struct aasNode_s {
	int planeNum;
	// positive: child node, negative: -area number, 0: solid
	int children[2];
};
struct aasPortal_s {
	int areaNum;
	int frontCluster;
	int backCluster;
	int clusterAreaNum[2];
};
struct aasCluster_s {
	int numAreas;
	int numReachabilityAreas;
	int numPortals;
	int firstPortal;
};

class aasFile_c {
	str fileName;
	int version;
	int bspChecksum;
	arraySTD_c<aasBBox_s> bboxes;
	arraySTD_c<vec3_c> vertexes;
	arraySTD_c<aasPlane_s> planes;
	arraySTD_c<aasEdge_s> edges;
	arraySTD_c<int> edgeIndex;
	arraySTD_c<aasFace_s> faces;
	arraySTD_c<int> faceIndex;
	arraySTD_c<aasArea_s> areas;
	arraySTD_c<aasAreaSettings_s> areaSettings;
	arraySTD_c<aasReachability_s> reachabilities;
	arraySTD_c<aasNode_s> nodes;
	arraySTD_c<aasPortal_s> portals;
	arraySTD_c<int> portalIndex;
	arraySTD_c<aasCluster_s> clusters;
public:
	aasFile_c();

	void clear();
	// loads from memory, returns true on error
	bool loadFromMemory(const byte *data, u32 len, const char *debugName);
	// loads through the virtual file system, returns true on error
	bool loadFile(const char *fname);

	const char *getFileName() const {
		return fileName;
	}
	int getVersion() const {
		return version;
	}
	u32 getNumAreas() const {
		return areas.size();
	}
	u32 getNumReachabilities() const {
		return reachabilities.size();
	}
	u32 getNumClusters() const {
		return clusters.size();
	}
	u32 getNumNodes() const {
		return nodes.size();
	}
	const aasArea_s &getArea(u32 i) const {
		return areas[i];
	}
	const aasAreaSettings_s &getAreaSettings(u32 i) const {
		return areaSettings[i];
	}
	const aasReachability_s &getReachability(u32 i) const {
		return reachabilities[i];
	}
	vec3_c getAreaCenter(u32 areaNum) const {
		const aasArea_s &a = areas[areaNum];
		return vec3_c(a.center[0],a.center[1],a.center[2]);
	}
	// returns area number containing the point, 0 if the point is in solid or outside
	int pointAreaNum(const vec3_c &p) const;
	// returns area number for a point standing on the floor (tries a few points below it too)
	int pointAreaNumNear(const vec3_c &p) const;
};

#endif // __AASFILE_H__
