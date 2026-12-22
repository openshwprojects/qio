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
// 3dsLoader.cpp - Autodesk .3ds model files loader
#include <api/coreAPI.h>
#include <api/staticModelCreatorAPI.h>
#include <api/vfsAPI.h>
#include <shared/readStream.h>
#include <shared/str.h>
#include <shared/array.h>
#include <shared/autoCvar.h>
#include <shared/hashTableTemplate.h>
#include <math/aabb.h>
#include "staticModelLoadHelper.h"

#pragma pack(push, 1)
struct g3dsChunk_s {
	u16 ident;
	u32 len;
};
#pragma pack(pop)

static aCvar_c g3ds_verbose("3ds_verbose", "0");

namespace {

static vec3_c MOD_Read3DSColor(readStream_c &s, const g3dsChunk_s &parentChunk) {
	vec3_c ret(0, 0, 0);
	u32 end = s.getPos() + parentChunk.len - 6;
	while(s.getPos() < end) {
		g3dsChunk_s c;
		s.readData(&c, sizeof(c));
		u32 cEnd = s.getPos() + c.len - 6;
		if(c.ident == 0x0010 || c.ident == 0x0013) {
			ret.x = s.readFloat();
			ret.y = s.readFloat();
			ret.z = s.readFloat();
		} else if(c.ident == 0x0011 || c.ident == 0x0012) {
			ret.x = float((unsigned char)s.readByte()) / 255.f;
			ret.y = float((unsigned char)s.readByte()) / 255.f;
			ret.z = float((unsigned char)s.readByte()) / 255.f;
		}
		if(s.getPos() != cEnd) {
			s.setPos(cEnd);
		}
	}
	return ret;
}

static float MOD_Read3DSPercent(readStream_c &s, const g3dsChunk_s &parentChunk) {
	float ret = 0.0f;
	u32 end = s.getPos() + parentChunk.len - 6;
	while(s.getPos() < end) {
		g3dsChunk_s c;
		s.readData(&c, sizeof(c));
		u32 cEnd = s.getPos() + c.len - 6;
		if(c.ident == 0x0030) {
			ret = float(s.readS16());
		} else if(c.ident == 0x0031) {
			ret = s.readFloat();
		}
		if(s.getPos() != cEnd) {
			s.setPos(cEnd);
		}
	}
	return ret;
}

struct tmp3DSMaterial_s {
	str name;
	str diffuseName;
	str qioMaterial;
	tmp3DSMaterial_s *hashNext;

	const char *getName() const {
		return name;
	}
	tmp3DSMaterial_s *getHashNext() const {
		return hashNext;
	}
	void setHashNext(tmp3DSMaterial_s *nhn) {
		hashNext = nhn;
	}
};

struct g3dsParsedGeometry_s {
	str fname;
	u32 fileLen;
	u64 contentHash;
	bool valid;
	arraySTD_c<vec3_c> positions;
	arraySTD_c<vec2_c> texCoords;
	arraySTD_c<str> rawMtlNames;
	arraySTD_c<staticModelTri_s> tris;

	g3dsParsedGeometry_s() : fileLen(0), contentHash(0), valid(false) {}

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

static g3dsParsedGeometry_s g_cached3dsGeometry;

static bool MOD_Parse3DSStream(const char *fname, readStream_c &s, u64 contentHash, g3dsParsedGeometry_s &outGeom) {
	outGeom.reset();
	str dir = fname;
	dir.toDir();

	const g3dsChunk_s *h = (const g3dsChunk_s *)s.getCurDataPtr();
	if(h->ident != 0x4d4d) {
		g_core->RedWarning("MOD_Load3DS: %s has bad ident %i\n", fname, h->ident);
		return true;
	}
	if(h->len != s.getTotalLen()) {
		g_core->RedWarning("MOD_Load3DS: %s has bad len in header (%i, total file size is %i)\n", fname, h->len, s.getTotalLen());
		return true;
	}
	s.skipBytes(6);

	hashTableTemplateExt_c<tmp3DSMaterial_s> readMats;
	const bool verbose = (g3ds_verbose.getInt() != 0);

	g3dsChunk_s c;
	u32 headerEnd = s.getPos() + h->len - 6;
	while(s.getPos() < headerEnd) {
		s.readData(&c, sizeof(c));
		if(c.ident == 0x0002) {
			u32 version = s.readU32();
			if(verbose) {
				g_core->Print("MOD_Load3DS: version %i\n", version);
			}
		} else if(c.ident == 0x3D3D) {
			u32 editorChunkEnd = s.getPos() + c.len - 6;
			while(editorChunkEnd > s.getPos()) {
				g3dsChunk_s ec;
				s.readData(&ec, sizeof(ec));
				u32 ecChunkEnd = s.getPos() + ec.len - 6;
				if(ec.ident == 0x3D3E) {
					s.readU32();
				} else if(ec.ident == 0xAFFF) {
					str lastMatName;
					str lastDiffMapName;
					u32 materialBlockEnd = s.getPos() + ec.len - 6;
					while(materialBlockEnd > s.getPos()) {
						g3dsChunk_s mc;
						s.readData(&mc, sizeof(mc));
						u32 mcEnd = s.getPos() + mc.len - 6;
						if(mc.ident == 0xA000) {
							lastMatName = s.readByteString();
						} else if(mc.ident == 0xA020) {
							MOD_Read3DSColor(s, mc);
						} else if(mc.ident == 0xA200) {
							u32 diffuseMapEnd = s.getPos() + mc.len - 6;
							while(diffuseMapEnd > s.getPos()) {
								g3dsChunk_s dmc;
								s.readData(&dmc, sizeof(dmc));
								u32 dmcEnd = s.getPos() + dmc.len - 6;
								if(dmc.ident == 0xA300) {
									lastDiffMapName = s.readByteString();
									lastDiffMapName.backSlashesToSlashes();
								}
								if(s.getPos() != dmcEnd) {
									s.setPos(dmcEnd);
								}
							}
						} else if(mc.ident == 0xA010 || mc.ident == 0xA030) {
							MOD_Read3DSColor(s, mc);
						} else if(mc.ident == 0xA040 || mc.ident == 0xA041 || mc.ident == 0xA050 || mc.ident == 0xA052 || mc.ident == 0xA053) {
							MOD_Read3DSPercent(s, mc);
						}
						if(s.getPos() != mcEnd) {
							s.setPos(mcEnd);
						}
					}
					if(lastMatName.length() && lastDiffMapName.length()) {
						tmp3DSMaterial_s *n = new tmp3DSMaterial_s;
						n->name = lastMatName;
						n->diffuseName = lastDiffMapName;
						n->qioMaterial = dir;
						n->qioMaterial.append(n->diffuseName);
						n->qioMaterial.backSlashesToSlashes();
						readMats.addObject(n);
					}
				} else if(ec.ident == 0x0100) {
					s.readFloat();
				} else if(ec.ident == 0x4000) {
					s.readByteString();
					u32 bObjectEnd = ecChunkEnd;
					while(s.getPos() < bObjectEnd) {
						g3dsChunk_s boc;
						s.readData(&boc, sizeof(boc));
						u32 bocEnd = s.getPos() + boc.len - 6;
						if(boc.ident == 0x4100) {
							arraySTD_c<u32> indices;
							u32 basePos = outGeom.positions.size();
							u32 numLocalPos = 0;
							s32 baseTC = -1;
							u32 numLocalTC = 0;
							u32 bMeshEnd = bocEnd;
							while(s.getPos() < bMeshEnd) {
								g3dsChunk_s meshc;
								s.readData(&meshc, sizeof(meshc));
								u32 meshChunkEnd = s.getPos() + meshc.len - 6;
								if(meshc.ident == 0x4110) {
									u16 numVerts = s.readU16();
									numLocalPos = numVerts;
									outGeom.positions.resize(basePos + numVerts);
									s.readData(outGeom.positions.getArray() + basePos, numVerts * sizeof(vec3_c));
								} else if(meshc.ident == 0x4140) {
									u16 numTexCoords = s.readU16();
									baseTC = (s32)outGeom.texCoords.size();
									numLocalTC = numTexCoords;
									outGeom.texCoords.resize((u32)baseTC + numTexCoords);
									s.readData(outGeom.texCoords.getArray() + baseTC, numTexCoords * sizeof(vec2_c));
								} else if(meshc.ident == 0x4120) {
									u32 triDataEnd = meshChunkEnd;
									u16 numFaces = s.readU16();
									indices.resize((u32)numFaces * 3);
									for(u32 i = 0; i < numFaces; i++) {
										indices[i * 3 + 0] = s.readU16();
										indices[i * 3 + 1] = s.readU16();
										indices[i * 3 + 2] = s.readU16();
										s.readU16(); // face flags
									}
									while(s.getPos() < triDataEnd) {
										g3dsChunk_s tric;
										s.readData(&tric, sizeof(tric));
										u32 tricEnd = s.getPos() + tric.len - 6;
										if(tric.ident == 0x4130) {
											const char *mtlName = s.readByteString();
											tmp3DSMaterial_s *f = readMats.getEntry(mtlName);
											u16 numEntries = s.readU16();
											const char *qioMatName = f ? f->qioMaterial.c_str() : "noMaterial";
											u32 mtlIdx = StaticModel_FindOrAddMaterial(outGeom.rawMtlNames, qioMatName);
											outGeom.tris.reserve(outGeom.tris.size() + numEntries);
											for(u32 i = 0; i < numEntries; i++) {
												u16 faceIndex = s.readU16();
												if(faceIndex >= numFaces) {
													continue;
												}
												u32 v0 = indices[faceIndex * 3 + 0];
												u32 v1 = indices[faceIndex * 3 + 1];
												u32 v2 = indices[faceIndex * 3 + 2];
												if(v0 >= numLocalPos || v1 >= numLocalPos || v2 >= numLocalPos) {
													continue;
												}
												staticModelTri_s tri;
												// Preserve legacy (v2, v1, v0) winding
												tri.posIdx[0] = basePos + v2;
												tri.posIdx[1] = basePos + v1;
												tri.posIdx[2] = basePos + v0;
												if(baseTC >= 0 && v0 < numLocalTC && v1 < numLocalTC && v2 < numLocalTC) {
													tri.tcIdx[0] = baseTC + (s32)v2;
													tri.tcIdx[1] = baseTC + (s32)v1;
													tri.tcIdx[2] = baseTC + (s32)v0;
												} else {
													tri.tcIdx[0] = -1;
													tri.tcIdx[1] = -1;
													tri.tcIdx[2] = -1;
												}
												tri.rawMtlIdx = mtlIdx;
												outGeom.tris.push_back(tri);
											}
										}
										if(s.getPos() != tricEnd) {
											s.setPos(tricEnd);
										}
									}
								}
								if(s.getPos() != meshChunkEnd) {
									s.setPos(meshChunkEnd);
								}
							}
						}
						if(s.getPos() != bocEnd) {
							s.setPos(bocEnd);
						}
					}
				}
				if(s.getPos() != ecChunkEnd) {
					s.setPos(ecChunkEnd);
				}
			}
		} else {
			u32 cEnd = s.getPos() + c.len - 6;
			s.setPos(cEnd);
		}
	}

	for(u32 i = 0; i < readMats.size(); i++) {
		delete readMats[i];
	}

	outGeom.fname = fname;
	outGeom.fileLen = s.getTotalLen();
	outGeom.contentHash = contentHash;
	outGeom.valid = true;
	return false;
}

} // namespace

bool MOD_Load3DS(const char *fname, class staticModelCreatorAPI_i *out) {
	if(fname == 0 || fname[0] == 0 || out == 0) {
		return true;
	}
	readStream_c s;
	if(s.loadFromFile(fname)) {
		g_core->RedWarning("MOD_Load3DS: cannot open %s\n", fname);
		return true;
	}

	str normalizedName = fname;
	normalizedName.backSlashesToSlashes();
	const u32 fileLen = s.getTotalLen();
	const u64 contentHash = StaticModel_ComputeBytesHash64((const byte*)s.getDataPtr(), fileLen);

	if(!g_cached3dsGeometry.valid ||
		g_cached3dsGeometry.fileLen != fileLen ||
		g_cached3dsGeometry.contentHash != contentHash ||
		_stricmp(g_cached3dsGeometry.fname.c_str(), normalizedName.c_str()) != 0) {
		if(MOD_Parse3DSStream(normalizedName.c_str(), s, contentHash, g_cached3dsGeometry)) {
			g_cached3dsGeometry.reset();
			return true;
		}
	}

	if(!out->hasPerSurfaceFunctionsImplemented()) {
		StaticModel_EmitWeldedCollisionMesh(g_cached3dsGeometry.positions, g_cached3dsGeometry.tris, out);
	} else {
		StaticModel_EmitDirectRenderSurfaces(
			g_cached3dsGeometry.positions,
			g_cached3dsGeometry.texCoords,
			g_cached3dsGeometry.tris,
			g_cached3dsGeometry.rawMtlNames,
			out,
			true);
	}
	return false;
}
