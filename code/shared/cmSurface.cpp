/*
============================================================================
Copyright (C) 2012 V.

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
// cmSurface.cpp - simple trimesh surface for collision detection
#include "cmSurface.h"

#include <api/coreAPI.h>
#include <shared/parser.h>

bool cmSurface_c::parseDoom3ProcModelData(class parser_c &p, const char *fname) {
	u32 numSurfs = p.getInteger();
	if(numSurfs) {
		for(u32 i = 0; i < numSurfs; i++) {
			int sky = -1;
			if(p.atWord("{")==false) {
				// check for extra 'sky' parameter used in Q4 proc files
				str token = p.getToken();
				if(token.isNumerical() && p.atWord("{")) {
					sky = atoi(token);
				} else {
					g_core->RedWarning("cmSurface_c::loadDoom3ProcFileWorldModel: expected '{' to follow \"model\"'s surface in file %s at line %i, found %s\n",
						p.getDebugFileName(),p.getCurrentLineNumber(),p.getToken());
					return true; // error
				}
			}
			str matName = p.getToken();
			u32 numSurfVerts = p.getInteger();
			u32 numSurfIndices = p.getInteger();
			u32 numPrevVerts = verts.size();
			u32 numPrevIndices = indices.size();
			// read verts
			verts.resize(numPrevVerts+numSurfVerts);
			vec3_c *sfVerts = verts.getArray() + numPrevVerts;
			for(u32 i = 0; i < numSurfVerts; i++) {
				if(p.atWord("(")==false) {
					g_core->RedWarning("cmSurface_c::loadDoom3ProcFileWorldModel: expected '(' to follow vertex %i in file %s at line %i, found %s\n",
						i,p.getDebugFileName(),p.getCurrentLineNumber(),p.getToken());
					return true; // error
				}
				p.getFloatMat(sfVerts[i],3);
				const char *curPtr = p.getCurDataPtr();
				const char *closeParen = curPtr ? strchr(curPtr, ')') : 0;
				if(closeParen == 0) {
					g_core->RedWarning("cmSurface_c::loadDoom3ProcFileWorldModel: expected ')' after vertex %i in file %s at line %i\n",
						i,p.getDebugFileName(),p.getCurrentLineNumber());
					return true; // error
				}
				p.setCurDataPtr(closeParen + 1);
			}
			// read triangles
			indices.resize(numPrevIndices+numSurfIndices);
			u32 *sfIndices = indices.getArray() + numPrevIndices;
			for(u32 i = 0; i < numSurfIndices; i++) {
				sfIndices[i] = numPrevVerts+p.getInteger();
			}
			if(p.atWord("}")==false) {
				g_core->RedWarning("cmSurface_c::loadDoom3ProcFileWorldModel: expected closing '}' for \"model\"'s surface block in file %s at line %i, found %s\n",
					p.getDebugFileName(),p.getCurrentLineNumber(),p.getToken());
				return true; // error
			}					
		}
	}
	if(p.atWord("}")==false) {
		g_core->RedWarning("cmSurface_c::loadDoom3ProcFileWorldModel: expected closing '}' for \"model\" block in file %s at line %i, found %s\n",
			p.getDebugFileName(),p.getCurrentLineNumber(),p.getToken());
		return true; // error
	}	
	return false;
}
// load vertices/triangles data directly from Doom3 .proc file
bool cmSurface_c::loadDoom3ProcFileWorldModel(const char *fname) {
	parser_c p;
	if(p.openFile(fname)) {
		g_core->RedWarning("cmSurface_c::loadDoom3ProcFileWorldModel: cannot open %s\n",fname);
		return true; // error
	}

	// check for Doom3 ident first
	if(p.atWord("mapProcFile003") == false) {
		if(p.atWord("PROC")) {
			// Quake4 ident
			str version = p.getToken();
		} else {
			g_core->RedWarning("cmSurface_c::loadDoom3ProcFileWorldModel: %s has bad ident %s, should be %s or %s\n",fname,p.getToken(),"mapProcFile003","PROC");
			return true; // error
		}
	}

	while(p.atEOF() == false) {
		if(p.atWord("model")) {
			if(p.atWord("{")==false) {
				g_core->RedWarning("cmSurface_c::loadDoom3ProcFileWorldModel:  expected '{' to follow \"model\" in file %s at line %i, found %s\n",
					p.getDebugFileName(),p.getCurrentLineNumber(),p.getToken());
				return true; // error
			}
			str modName = p.getToken();
			if(strnicmp(modName,"_area",5)) {
				// skip curly braced block
				p.skipCurlyBracedBlock(false);
			} else {
				if(parseDoom3ProcModelData(p,fname)) 
					return true;
			}
		} else if(p.atWord("interAreaPortals")) {
			p.skipCurlyBracedBlock();
		} else if(p.atWord("nodes")) {
			p.skipCurlyBracedBlock();
		} else if(p.atWord("shadowModel")) {
			p.skipCurlyBracedBlock();
		} else {
			g_core->RedWarning("cmSurface_c::loadDoom3ProcFileWorldModel: skipping unknown token %s in file %s at line %i\n",p.getToken(),fname,p.getCurrentLineNumber());
		}
	}
	// Weld duplicate vertices across _area* surfaces to accelerate Bullet BVH construction
	if(verts.size() > 0 && indices.size() > 0) {
		const u32 numRawVerts = verts.size();
		u32 hashSize = 64;
		while(hashSize < numRawVerts * 2) {
			hashSize <<= 1;
		}
		const u32 hashMask = hashSize - 1;
		arraySTD_c<int> hashBuckets;
		hashBuckets.resize(hashSize);
		hashBuckets.setMemory(0xff); // -1

		arraySTD_c<u32> remap;
		remap.resize(numRawVerts);
		arraySTD_c<vec3_c> welded;
		welded.reserve(numRawVerts);

		const vec3_c *rawV = verts.getArray();
		for(u32 i = 0; i < numRawVerts; i++) {
			const vec3_c &v = rawV[i];
			const u32 *bits = (const u32 *)&v.x;
			u32 slot = ((bits[0] * 73856093u) ^ (bits[1] * 19349663u) ^ (bits[2] * 83492791u)) & hashMask;
			u32 mapped;
			for(;;) {
				int existing = hashBuckets[slot];
				if(existing < 0) {
					mapped = welded.size();
					welded.push_back(v);
					hashBuckets[slot] = (int)mapped;
					break;
				}
				const u32 *ebits = (const u32 *)&welded[(u32)existing].x;
				if(ebits[0] == bits[0] && ebits[1] == bits[1] && ebits[2] == bits[2]) {
					mapped = (u32)existing;
					break;
				}
				slot = (slot + 1) & hashMask;
			}
			remap[i] = mapped;
		}
		if(welded.size() < numRawVerts) {
			u32 *idxArr = indices.getArray();
			for(u32 i = 0; i < indices.size(); i++) {
				idxArr[i] = remap[idxArr[i]];
			}
			verts = welded;
		}
	}
	g_core->Print("cmSurface_c::loadDoom3ProcFileWorldModel: loaded %i tris from %s\n",getNumTris(),fname);
	return false; // OK
}
