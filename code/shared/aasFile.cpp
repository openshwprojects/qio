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
// aasFile.cpp - loader for Quake3 and RTCW .aas navigation files
#include "aasFile.h"
#include <api/coreAPI.h>
#include <api/vfsAPI.h>
#include <string.h>

#define AAS_IDENT			(('S'<<24)+('A'<<16)+('A'<<8)+'E')
#define AAS_HEADER_SIZE		(4 + 4 + 4 + AAS_NUM_LUMPS * 8)

aasFile_c::aasFile_c() {
	version = 0;
	bspChecksum = 0;
}
void aasFile_c::clear() {
	fileName = "";
	version = 0;
	bspChecksum = 0;
	bboxes.clear();
	vertexes.clear();
	planes.clear();
	edges.clear();
	edgeIndex.clear();
	faces.clear();
	faceIndex.clear();
	areas.clear();
	areaSettings.clear();
	reachabilities.clear();
	nodes.clear();
	portals.clear();
	portalIndex.clear();
	clusters.clear();
}
template<typename TYPE>
static bool AAS_CopyLump(arraySTD_c<TYPE> &out, const byte *data, u32 dataLen, int ofs, int len, u32 elemSize, const char *debugName, const char *lumpName) {
	out.clear();
	if(len == 0)
		return false;
	if(ofs < 0 || len < 0 || u32(ofs) + u32(len) > dataLen) {
		g_core->RedWarning("aasFile_c::loadFromMemory: %s lump %s out of file bounds\n",debugName,lumpName);
		return true;
	}
	if(len % elemSize) {
		g_core->RedWarning("aasFile_c::loadFromMemory: %s lump %s size %i is not a multiple of %i\n",debugName,lumpName,len,elemSize);
		return true;
	}
	u32 count = len / elemSize;
	out.resize(count);
	const byte *src = data + ofs;
	for(u32 i = 0; i < count; i++) {
		// copy element by element, the file element may be bigger than our struct (RTCW area settings)
		memcpy(&out[i],src + i * elemSize,sizeof(TYPE) < elemSize ? sizeof(TYPE) : elemSize);
	}
	return false;
}
bool aasFile_c::loadFromMemory(const byte *data, u32 len, const char *debugName) {
	clear();
	if(len < AAS_HEADER_SIZE) {
		g_core->RedWarning("aasFile_c::loadFromMemory: %s is too short\n",debugName);
		return true;
	}
	int ident = *(const int*)data;
	if(ident != AAS_IDENT) {
		g_core->RedWarning("aasFile_c::loadFromMemory: %s has bad ident\n",debugName);
		return true;
	}
	version = *(const int*)(data+4);
	if(version != 4 && version != 5 && version != 8) {
		g_core->RedWarning("aasFile_c::loadFromMemory: %s has unsupported version %i\n",debugName,version);
		return true;
	}
	// unscramble the rest of the header (not used in old Quake3 version 4)
	byte header[AAS_HEADER_SIZE];
	memcpy(header,data,AAS_HEADER_SIZE);
	if(version != 4) {
		for(u32 i = 8; i < AAS_HEADER_SIZE; i++) {
			header[i] ^= byte((i - 8) * 119);
		}
	}
	bspChecksum = *(const int*)(header+8);
	const int *lumps = (const int*)(header+12);
	// RTCW area settings have one extra int
	u32 areaSettingsSize = (version == 8) ? 32 : 28;
	struct lumpDesc_s {
		const char *name;
	};
	bool bError = false;
	bError |= AAS_CopyLump(bboxes,data,len,lumps[AASLUMP_BBOXES*2],lumps[AASLUMP_BBOXES*2+1],sizeof(aasBBox_s),debugName,"bboxes");
	bError |= AAS_CopyLump(vertexes,data,len,lumps[AASLUMP_VERTEXES*2],lumps[AASLUMP_VERTEXES*2+1],12,debugName,"vertexes");
	bError |= AAS_CopyLump(planes,data,len,lumps[AASLUMP_PLANES*2],lumps[AASLUMP_PLANES*2+1],sizeof(aasPlane_s),debugName,"planes");
	bError |= AAS_CopyLump(edges,data,len,lumps[AASLUMP_EDGES*2],lumps[AASLUMP_EDGES*2+1],sizeof(aasEdge_s),debugName,"edges");
	bError |= AAS_CopyLump(edgeIndex,data,len,lumps[AASLUMP_EDGEINDEX*2],lumps[AASLUMP_EDGEINDEX*2+1],sizeof(int),debugName,"edgeindex");
	bError |= AAS_CopyLump(faces,data,len,lumps[AASLUMP_FACES*2],lumps[AASLUMP_FACES*2+1],sizeof(aasFace_s),debugName,"faces");
	bError |= AAS_CopyLump(faceIndex,data,len,lumps[AASLUMP_FACEINDEX*2],lumps[AASLUMP_FACEINDEX*2+1],sizeof(int),debugName,"faceindex");
	bError |= AAS_CopyLump(areas,data,len,lumps[AASLUMP_AREAS*2],lumps[AASLUMP_AREAS*2+1],sizeof(aasArea_s),debugName,"areas");
	bError |= AAS_CopyLump(areaSettings,data,len,lumps[AASLUMP_AREASETTINGS*2],lumps[AASLUMP_AREASETTINGS*2+1],areaSettingsSize,debugName,"areasettings");
	// reachability is 42 bytes of data padded to 44
	bError |= AAS_CopyLump(reachabilities,data,len,lumps[AASLUMP_REACHABILITY*2],lumps[AASLUMP_REACHABILITY*2+1],44,debugName,"reachability");
	bError |= AAS_CopyLump(nodes,data,len,lumps[AASLUMP_NODES*2],lumps[AASLUMP_NODES*2+1],sizeof(aasNode_s),debugName,"nodes");
	bError |= AAS_CopyLump(portals,data,len,lumps[AASLUMP_PORTALS*2],lumps[AASLUMP_PORTALS*2+1],sizeof(aasPortal_s),debugName,"portals");
	bError |= AAS_CopyLump(portalIndex,data,len,lumps[AASLUMP_PORTALINDEX*2],lumps[AASLUMP_PORTALINDEX*2+1],sizeof(int),debugName,"portalindex");
	bError |= AAS_CopyLump(clusters,data,len,lumps[AASLUMP_CLUSTERS*2],lumps[AASLUMP_CLUSTERS*2+1],sizeof(aasCluster_s),debugName,"clusters");
	if(bError) {
		clear();
		return true;
	}
	if(areaSettings.size() != areas.size()) {
		g_core->RedWarning("aasFile_c::loadFromMemory: %s has %i areas but %i area settings\n",debugName,areas.size(),areaSettings.size());
		clear();
		return true;
	}
	// validate references used by queries
	for(u32 i = 0; i < areaSettings.size(); i++) {
		const aasAreaSettings_s &s = areaSettings[i];
		if(s.firstReachableArea < 0 || s.numReachableAreas < 0 || u32(s.firstReachableArea + s.numReachableAreas) > reachabilities.size()) {
			g_core->RedWarning("aasFile_c::loadFromMemory: %s area %i has bad reachability range\n",debugName,i);
			clear();
			return true;
		}
	}
	this->fileName = debugName;
	return false;
}
bool aasFile_c::loadFile(const char *fname) {
	byte *data;
	int len = g_vfs->FS_ReadFile(fname,(void**)&data);
	if(len <= 0 || data == 0) {
		return true;
	}
	bool bError = loadFromMemory(data,len,fname);
	g_vfs->FS_FreeFile(data);
	return bError;
}
int aasFile_c::pointAreaNum(const vec3_c &p) const {
	if(nodes.size() < 2)
		return 0;
	// node 0 is the solid leaf, node 1 is the root
	int nodeNum = 1;
	u32 safety = 0;
	while(nodeNum > 0) {
		if(u32(nodeNum) >= nodes.size() || ++safety > 4096)
			return 0;
		const aasNode_s &n = nodes[nodeNum];
		if(n.planeNum < 0 || u32(n.planeNum) >= planes.size())
			return 0;
		const aasPlane_s &pl = planes[n.planeNum];
		float d = p.x * pl.normal[0] + p.y * pl.normal[1] + p.z * pl.normal[2] - pl.dist;
		nodeNum = (d > 0) ? n.children[0] : n.children[1];
	}
	if(nodeNum == 0)
		return 0; // solid
	int areaNum = -nodeNum;
	if(u32(areaNum) >= areas.size())
		return 0;
	return areaNum;
}
int aasFile_c::pointAreaNumNear(const vec3_c &p) const {
	// entity origins are often exactly on the floor or slightly inside it
	static const float offsets[] = { 0.f, 8.f, 24.f, -8.f, 40.f };
	for(u32 i = 0; i < sizeof(offsets)/sizeof(offsets[0]); i++) {
		vec3_c test = p;
		test.z += offsets[i];
		int a = pointAreaNum(test);
		if(a > 0)
			return a;
	}
	return 0;
}
