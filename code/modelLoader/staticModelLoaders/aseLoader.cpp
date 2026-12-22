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
// aseLoader.cpp
#include <assert.h>
#include <shared/parser.h>
#include <shared/array.h>
#include <shared/autoCvar.h>
#include <math/vec3.h>
#include <math/vec2.h>
#include <api/coreAPI.h>
#include <api/vfsAPI.h>
#include <api/staticModelCreatorAPI.h>
#include "staticModelLoadHelper.h"

static aCvar_c ase_verboseLoading("ase_verboseLoading","0");
static aCvar_c ase_printUnknownTokens("ase_printUnknownTokens","0");

static const char *ase_d3Prefix = "//doom3/base/";
static const u32 ase_d3PrefixLen = 13;

static const char *ase_preyPrefix = "C:/Prey/base/";
static const u32 ase_preyPrefixLen = 13;

static const char *ase_prey2Prefix = "D:/Prey/base/";
static const u32 ase_prey2PrefixLen = 13;

static const char *ase_q4Prefix = "C:/Ritual/Q4ritual/game/q4base/";
static const u32 ase_q4PrefixLen = 31;

static const char *ase_q4Prefix2 = "//q4base/";
static const u32 ase_q4PrefixLen2 = 9;

static const char *ase_xrealPrefix = "//base/";
static const u32 ase_xrealPrefixLen = 7;

namespace {

struct aseMaterial_s {
	str matName;
	str bitmapName;
	const char *getGameBitMatName() const {
		if(bitmapName.length() == 0) {
			return matName;
		}
		if(!_strnicmp(ase_preyPrefix, bitmapName, ase_preyPrefixLen)) {
			return bitmapName.c_str() + ase_preyPrefixLen;
		}
		if(!_strnicmp(ase_prey2Prefix, bitmapName, ase_prey2PrefixLen)) {
			return bitmapName.c_str() + ase_prey2PrefixLen;
		}
		if(!_strnicmp(ase_q4Prefix, bitmapName, ase_q4PrefixLen)) {
			return bitmapName.c_str() + ase_q4PrefixLen;
		}
		if(!_strnicmp(ase_d3Prefix, bitmapName, ase_d3PrefixLen)) {
			return bitmapName.c_str() + ase_d3PrefixLen;
		}
		if(!_strnicmp(ase_q4Prefix2, bitmapName, ase_q4PrefixLen2)) {
			return bitmapName.c_str() + ase_q4PrefixLen2;
		}
		if(!_strnicmp(ase_xrealPrefix, bitmapName, ase_xrealPrefixLen)) {
			return bitmapName.c_str() + ase_xrealPrefixLen;
		}
		return bitmapName;
	}
};

struct rTriangle32_s {
	u32 indexes[3];
};

struct aseParsedGeometry_s {
	str fname;
	u32 fileLen;
	u64 contentHash;
	bool valid;
	arraySTD_c<vec3_c> positions;
	arraySTD_c<vec2_c> texCoords;
	arraySTD_c<str> rawMtlNames;
	arraySTD_c<staticModelTri_s> tris;

	aseParsedGeometry_s() : fileLen(0), contentHash(0), valid(false) {}

	void reset() {
		fname.clear();
		fileLen = 0;
		contentHash = 0;
		valid = false;
		positions.clear();
		texCoords.clear();
		rawMtlNames.clear();
		tris.clear();
	}
};

static aseParsedGeometry_s g_cachedAseGeometry;

struct asePendingTriRange_s {
	u32 firstTri;
	u32 numTris;
};

static bool ASE_ParseBuffer(const char *fname, const char *rawText, u32 fileLen, u64 contentHash, aseParsedGeometry_s &outGeom) {
	outGeom.reset();

	parser_c p;
	p.setup(rawText);
	p.setDebugFileName(fname);

	int materialCount = -1;
	int matNum = -1;
	int inGroup = 0;
	str groupName;
	arraySTD_c<aseMaterial_s> aseMaterials;
	arraySTD_c<asePendingTriRange_s> pendingTriRanges;

	// Slot 0 is default material for any mesh missing *MATERIAL_REF
	outGeom.rawMtlNames.push_back(str("defaultMaterial"));

	arraySTD_c<rTriangle32_s> vFaces;
	arraySTD_c<rTriangle32_s> texFaces;

	while(p.atEOF() == false) {
		if(p.atWord("*3DSMAX_ASCIIEXPORT")) {
			p.getInteger();
		} else if(p.atWord("*COMMENT")) {
			p.getToken();
		} else if(p.atWord("*SCENE")) {
			p.skipCurlyBracedBlock();
		} else if(p.atWord("*MATERIAL_LIST")) {
			if(p.atWord("{") == false) {
				g_core->RedWarning("MOD_LoadASE: expected '{' to follow \"*MATERIAL_LIST\", found %s in line %i of ASE file %s\n",
					p.getToken(), p.getCurrentLineNumber(), fname);
				return true;
			}
			while(p.atWord("}") == false) {
				if(p.atWord("*MATERIAL_COUNT")) {
					materialCount = p.getInteger();
					if(materialCount > 0) {
						aseMaterials.resize(materialCount);
					}
					matNum = -1;
				} else if(p.atWord("*MATERIAL")) {
					int checkIndex = p.getInteger();
					matNum++;
					if(checkIndex != matNum || matNum >= aseMaterials.size()) {
						g_core->RedWarning("MOD_LoadASE: expected material index %i, found %i in line %i of ASE file %s\n",
							matNum, checkIndex, p.getCurrentLineNumber(), fname);
						return true;
					}
					aseMaterial_s &aseMat = aseMaterials[matNum];
					if(p.atWord("{") == false) {
						g_core->RedWarning("MOD_LoadASE: expected '{' to follow \"*MATERIAL %i\", found %s in line %i of ASE file %s\n",
							checkIndex, p.getToken(), p.getCurrentLineNumber(), fname);
						return true;
					}
					while(p.atWord("}") == false) {
						if(p.atWord("*MATERIAL_NAME")) {
							aseMat.matName = p.getToken();
							aseMat.matName.backSlashesToSlashes();
						} else if(p.atWord("*MAP_DIFFUSE")) {
							if(p.atWord("{") == false) {
								g_core->RedWarning("MOD_LoadASE: expected '{' to follow \"*MAP_DIFFUSE\", found %s in line %i of ASE file %s\n",
									p.getToken(), p.getCurrentLineNumber(), fname);
								return true;
							}
							while(p.atWord("}") == false) {
								if(p.atWord("*BITMAP")) {
									aseMat.bitmapName = p.getToken();
									aseMat.bitmapName.backSlashesToSlashes();
									aseMat.bitmapName.stripExtension();
								} else if(p.atWord("{")) {
									p.skipCurlyBracedBlock(false);
								} else {
									p.getToken();
								}
							}
						} else if(p.atWord("{")) {
							p.skipCurlyBracedBlock(false);
						} else {
							p.getToken();
						}
					}
				} else if(p.atWord("{")) {
					p.skipCurlyBracedBlock(false);
				} else {
					p.getToken();
				}
			}
		} else if(p.atWord("*GROUP")) {
			if(inGroup) {
				g_core->RedWarning("MOD_LoadASE: WARNING: group inside a group at line %i of file %s\n", p.getCurrentLineNumber(), fname);
			}
			groupName = p.getToken();
			inGroup++;
			if(p.atWord("{") == false) {
				g_core->RedWarning("MOD_LoadASE: expected '{' to follow group %s at line %i of file %s, found %s\n",
					groupName.c_str(), p.getCurrentLineNumber(), fname, p.getToken());
				return true;
			}
		} else if(p.atWord("*GEOMOBJECT")) {
			if(p.atWord("{") == false) {
				g_core->RedWarning("MOD_LoadASE: expected '{' to follow \"*GEOMOBJECT\", found %s in line %i of ASE file %s\n",
					p.getToken(), p.getCurrentLineNumber(), fname);
				return true;
			}
			pendingTriRanges.clear();
			while(p.atWord("}") == false) {
				if(p.atWord("*NODE_NAME") || p.atWord("*NODE_PARENT")) {
					p.getToken();
				} else if(p.atWord("*NODE_TM")) {
					p.skipCurlyBracedBlock();
				} else if(p.atWord("*MESH")) {
					int meshVertCount = 0;
					int meshTVertCount = 0;
					int meshFaceCount = 0;
					int meshTVFaceCount = 0;
					u32 basePos = outGeom.positions.size();
					u32 baseTC = outGeom.texCoords.size();
					vFaces.clear();
					texFaces.clear();

					if(p.atWord("{") == false) {
						g_core->RedWarning("MOD_LoadASE: expected '{' to follow \"*MESH\", found %s in line %i of ASE file %s\n",
							p.getToken(), p.getCurrentLineNumber(), fname);
						return true;
					}
					while(p.atWord("}") == false) {
						if(p.atWord("*TIMEVALUE") || p.atWord("*MESH_NUMCFACES") || p.atWord("*MESH_NUMCVERTEX")) {
							p.getInteger();
						} else if(p.atWord("*MESH_NUMVERTEX")) {
							meshVertCount = p.getInteger();
						} else if(p.atWord("*MESH_NUMFACES")) {
							meshFaceCount = p.getInteger();
						} else if(p.atWord("*MESH_NUMTVFACES")) {
							meshTVFaceCount = p.getInteger();
						} else if(p.atWord("*MESH_NUMTVERTEX")) {
							meshTVertCount = p.getInteger();
						} else if(p.atWord("*MESH_VERTEX_LIST")) {
							if(p.atWord("{") == false) {
								g_core->RedWarning("MOD_LoadASE: expected '{' to follow \"*MESH_VERTEX_LIST\", found %s in line %i of ASE file %s\n",
									p.getToken(), p.getCurrentLineNumber(), fname);
								return true;
							}
							outGeom.positions.resize(basePos + (u32)meshVertCount);
							vec3_c *dstXYZ = outGeom.positions.getArray() + basePos;
							for(u32 j = 0; j < (u32)meshVertCount; j++) {
								if(p.atWord("*MESH_VERTEX") == false) {
									g_core->RedWarning("MOD_LoadASE: expected \"*MESH_VERTEX\" at vert %i in line %i of ASE file %s\n",
										j, p.getCurrentLineNumber(), fname);
									return true;
								}
								u32 checkVertIndex = (u32)p.getInteger();
								if(checkVertIndex != j) {
									g_core->RedWarning("MOD_LoadASE: expected vertex index %i in line %i of ASE file %s\n",
										j, p.getCurrentLineNumber(), fname);
									return true;
								}
								p.getFloatMat(&dstXYZ[j].x, 3);
							}
							if(p.atWord("}") == false) {
								g_core->RedWarning("MOD_LoadASE: expected '}' after \"*MESH_VERTEX_LIST\" in line %i of ASE file %s\n",
									p.getCurrentLineNumber(), fname);
								return true;
							}
						} else if(p.atWord("*MESH_FACE_LIST")) {
							if(p.atWord("{") == false) {
								g_core->RedWarning("MOD_LoadASE: expected '{' to follow \"*MESH_FACE_LIST\", found %s in line %i of ASE file %s\n",
									p.getToken(), p.getCurrentLineNumber(), fname);
								return true;
							}
							vFaces.resize((u32)meshFaceCount);
							rTriangle32_s *tri = vFaces.getArray();
							for(u32 j = 0; j < (u32)meshFaceCount; j++, tri++) {
								if(p.atWord("*MESH_FACE") == false) {
									g_core->RedWarning("MOD_LoadASE: expected \"*MESH_FACE\" at face %i in line %i of ASE file %s\n",
										j, p.getCurrentLineNumber(), fname);
									return true;
								}
								// Parses "0:" directly without heap string allocation
								u32 checkFaceIndex = (u32)p.getInteger();
								if(checkFaceIndex != j) {
									g_core->RedWarning("MOD_LoadASE: expected face index %i in line %i of ASE file %s\n",
										j, p.getCurrentLineNumber(), fname);
									return true;
								}
								if(p.atWord("A:") == false) {
									g_core->RedWarning("MOD_LoadASE: expected \"A:\" at face %i in line %i of ASE file %s\n",
										j, p.getCurrentLineNumber(), fname);
									return true;
								}
								tri->indexes[0] = (u32)p.getInteger();
								if(p.atWord("B:") == false) {
									g_core->RedWarning("MOD_LoadASE: expected \"B:\" at face %i in line %i of ASE file %s\n",
										j, p.getCurrentLineNumber(), fname);
									return true;
								}
								tri->indexes[1] = (u32)p.getInteger();
								if(p.atWord("C:") == false) {
									g_core->RedWarning("MOD_LoadASE: expected \"C:\" at face %i in line %i of ASE file %s\n",
										j, p.getCurrentLineNumber(), fname);
									return true;
								}
								tri->indexes[2] = (u32)p.getInteger();
								p.skipLine();
							}
							if(p.atWord("}") == false) {
								g_core->RedWarning("MOD_LoadASE: expected '}' after \"*MESH_FACE_LIST\" in line %i of ASE file %s\n",
									p.getCurrentLineNumber(), fname);
								return true;
							}
						} else if(p.atWord("*MESH_TVERTLIST")) {
							if(p.atWord("{") == false) {
								g_core->RedWarning("MOD_LoadASE: expected '{' to follow \"*MESH_TVERTLIST\", found %s in line %i of ASE file %s\n",
									p.getToken(), p.getCurrentLineNumber(), fname);
								return true;
							}
							outGeom.texCoords.resize(baseTC + (u32)meshTVertCount);
							vec2_c *dstTC = outGeom.texCoords.getArray() + baseTC;
							for(u32 j = 0; j < (u32)meshTVertCount; j++) {
								if(p.atWord("*MESH_TVERT") == false) {
									g_core->RedWarning("MOD_LoadASE: expected \"*MESH_TVERT\" at tvert %i in line %i of ASE file %s\n",
										j, p.getCurrentLineNumber(), fname);
									return true;
								}
								u32 checkVertIndex = (u32)p.getInteger();
								if(checkVertIndex != j) {
									g_core->RedWarning("MOD_LoadASE: expected tvert index %i in line %i of ASE file %s\n",
										j, p.getCurrentLineNumber(), fname);
									return true;
								}
								dstTC[j].x = p.getFloat();
								dstTC[j].y = -p.getFloat();
								p.getFloat(); // discard W
							}
							if(p.atWord("}") == false) {
								g_core->RedWarning("MOD_LoadASE: expected '}' after \"*MESH_TVERTLIST\" in line %i of ASE file %s\n",
									p.getCurrentLineNumber(), fname);
								return true;
							}
						} else if(p.atWord("*MESH_TFACELIST")) {
							if(p.atWord("{") == false) {
								g_core->RedWarning("MOD_LoadASE: expected '{' to follow \"*MESH_TFACELIST\", found %s in line %i of ASE file %s\n",
									p.getToken(), p.getCurrentLineNumber(), fname);
								return true;
							}
							texFaces.resize((u32)meshTVFaceCount);
							rTriangle32_s *tvFace = texFaces.getArray();
							for(u32 j = 0; j < (u32)meshTVFaceCount; j++, tvFace++) {
								if(p.atWord("*MESH_TFACE") == false) {
									g_core->RedWarning("MOD_LoadASE: expected \"*MESH_TFACE\" at tface %i in line %i of ASE file %s\n",
										j, p.getCurrentLineNumber(), fname);
									return true;
								}
								u32 checkFaceIndex = (u32)p.getInteger();
								if(checkFaceIndex != j) {
									g_core->RedWarning("MOD_LoadASE: expected texFace index %i in line %i of ASE file %s\n",
										j, p.getCurrentLineNumber(), fname);
									return true;
								}
								tvFace->indexes[0] = (u32)p.getInteger();
								tvFace->indexes[1] = (u32)p.getInteger();
								tvFace->indexes[2] = (u32)p.getInteger();
							}
							if(p.atWord("}") == false) {
								g_core->RedWarning("MOD_LoadASE: expected '}' after \"*MESH_TFACELIST\" in line %i of ASE file %s\n",
									p.getCurrentLineNumber(), fname);
								return true;
							}
						} else if(p.atWord("{")) {
							p.skipCurlyBracedBlock(false);
						} else {
							const char *unknownToken = p.getToken();
							if(ase_printUnknownTokens.getInt()) {
								g_core->RedWarning("MOD_LoadASE: skipping unknown token %s at line %i of file %s\n", unknownToken, p.getCurrentLineNumber(), fname);
							}
						}
					}

					if(meshVertCount > 0 && vFaces.size() > 0) {
						if(meshTVFaceCount == 0 || meshTVertCount == 0 || texFaces.size() != vFaces.size()) {
							g_core->RedWarning("MOD_LoadASE: surface has no texCoords\n");
						} else {
							asePendingTriRange_s range;
							range.firstTri = outGeom.tris.size();
							range.numTris = texFaces.size();
							outGeom.tris.reserve(range.firstTri + range.numTris);
							const rTriangle32_s *xyzFace = vFaces.getArray();
							const rTriangle32_s *texFace = texFaces.getArray();
							for(u32 j = 0; j < range.numTris; j++, xyzFace++, texFace++) {
								if(xyzFace->indexes[0] >= (u32)meshVertCount ||
									xyzFace->indexes[1] >= (u32)meshVertCount ||
									xyzFace->indexes[2] >= (u32)meshVertCount ||
									texFace->indexes[0] >= (u32)meshTVertCount ||
									texFace->indexes[1] >= (u32)meshTVertCount ||
									texFace->indexes[2] >= (u32)meshTVertCount) {
									continue;
								}
								staticModelTri_s tri;
								// Preserve (2, 1, 0) winding from legacy MOD_LoadASE
								tri.posIdx[0] = basePos + xyzFace->indexes[2];
								tri.posIdx[1] = basePos + xyzFace->indexes[1];
								tri.posIdx[2] = basePos + xyzFace->indexes[0];
								tri.tcIdx[0] = (s32)(baseTC + texFace->indexes[2]);
								tri.tcIdx[1] = (s32)(baseTC + texFace->indexes[1]);
								tri.tcIdx[2] = (s32)(baseTC + texFace->indexes[0]);
								tri.rawMtlIdx = 0;
								outGeom.tris.push_back(tri);
							}
							range.numTris = outGeom.tris.size() - range.firstTri;
							pendingTriRanges.push_back(range);
						}
					}
				} else if(p.atWord("*PROP_MOTIONBLUR") || p.atWord("*PROP_CASTSHADOW") || p.atWord("*PROP_RECVSHADOW")) {
					p.getInteger();
				} else if(p.atWord("*MATERIAL_REF")) {
					int refMatIndex = p.getInteger();
					if(refMatIndex >= 0 && refMatIndex < aseMaterials.size()) {
						const aseMaterial_s &aseMat = aseMaterials[refMatIndex];
						const char *gameMatName = aseMat.getGameBitMatName();
						if(ase_verboseLoading.getInt()) {
							g_core->Print("using aseMaterial_s with matname field \"%s\" and bitmap field \"%s\"\n",
								aseMat.matName.c_str(), aseMat.bitmapName.c_str());
						}
						u32 mtlIdx = StaticModel_FindOrAddMaterial(outGeom.rawMtlNames, gameMatName);
						staticModelTri_s *trisPtr = outGeom.tris.getArray();
						for(u32 rIdx = 0; rIdx < pendingTriRanges.size(); rIdx++) {
							u32 endTri = pendingTriRanges[rIdx].firstTri + pendingTriRanges[rIdx].numTris;
							for(u32 tIdx = pendingTriRanges[rIdx].firstTri; tIdx < endTri; tIdx++) {
								trisPtr[tIdx].rawMtlIdx = mtlIdx;
							}
						}
						pendingTriRanges.clear();
					} else {
						g_core->RedWarning("MOD_LoadASE: MATERIAL_REF index %i at line %i of file %s is out of range <0,%i)\n",
							refMatIndex, p.getCurrentLineNumber(), fname, aseMaterials.size());
					}
				} else if(p.atWord("{")) {
					p.skipCurlyBracedBlock(false);
				} else {
					if(p.atEOF()) {
						g_core->RedWarning("MOD_LoadASE: unexpected end of file %s\n", fname);
						break;
					}
					const char *unknownToken = p.getToken();
					if(ase_printUnknownTokens.getInt()) {
						g_core->RedWarning("MOD_LoadASE: skipping unknown token %s at line %i of file %s\n", unknownToken, p.getCurrentLineNumber(), fname);
					}
				}
			}
		} else if(p.atWord("}")) {
			if(inGroup) {
				inGroup--;
			} else {
				g_core->RedWarning("MOD_LoadASE: skipping unexpected '}' at line %i of file %s\n", p.getCurrentLineNumber(), fname);
			}
		} else if(p.atWord("{")) {
			p.skipCurlyBracedBlock(false);
		} else {
			const char *unknownToken = p.getToken();
			if(ase_printUnknownTokens.getInt()) {
				g_core->RedWarning("MOD_LoadASE: skipping unknown token %s at line %i of file %s\n", unknownToken, p.getCurrentLineNumber(), fname);
			}
		}
	}

	outGeom.fname = fname;
	outGeom.fileLen = fileLen;
	outGeom.contentHash = contentHash;
	outGeom.valid = true;
	return false;
}

} // namespace

bool MOD_LoadASE(const char *fname, staticModelCreatorAPI_i *out) {
	if(fname == 0 || fname[0] == 0 || out == 0 || g_vfs == 0) {
		return true;
	}
	byte *rawBuf = 0;
	u32 fileLen = g_vfs->FS_ReadFile(fname, (void**)&rawBuf);
	if(rawBuf == 0) {
		g_core->RedWarning("MOD_LoadASE: cannot open %s\n", fname);
		return true;
	}

	str normalizedName = fname;
	normalizedName.backSlashesToSlashes();
	u64 contentHash = StaticModel_ComputeBytesHash64(rawBuf, fileLen);

	if(!g_cachedAseGeometry.valid ||
		g_cachedAseGeometry.fileLen != fileLen ||
		g_cachedAseGeometry.contentHash != contentHash ||
		_stricmp(g_cachedAseGeometry.fname.c_str(), normalizedName.c_str()) != 0) {
		if(ASE_ParseBuffer(normalizedName.c_str(), (const char*)rawBuf, fileLen, contentHash, g_cachedAseGeometry)) {
			g_cachedAseGeometry.reset();
			g_vfs->FS_FreeFile(rawBuf);
			return true;
		}
	}
	g_vfs->FS_FreeFile(rawBuf);

	if(!out->hasPerSurfaceFunctionsImplemented()) {
		StaticModel_EmitWeldedCollisionMesh(g_cachedAseGeometry.positions, g_cachedAseGeometry.tris, out);
	} else {
		StaticModel_EmitDirectRenderSurfaces(
			g_cachedAseGeometry.positions,
			g_cachedAseGeometry.texCoords,
			g_cachedAseGeometry.tris,
			g_cachedAseGeometry.rawMtlNames,
			out,
			true);
	}
	return false;
}
