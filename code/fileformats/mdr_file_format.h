/*
============================================================================
Copyright (C) 2026 Qio contributors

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
// mdr_file_format.h - Raven Software .mdr (MD4 / RDM5 v2) skeletal model format
// Used in Star Trek: Voyager - Elite Force, Soldier of Fortune II, Jedi Knight II/Academy.
// Supports both compressed (ofsFrames < 0, 24-byte mdrCompBone_s) and raw/uncompressed
// (ofsFrames >= 0, 48-byte mdrBone_s) bone frames.

#ifndef __MDR_FILE_FORMAT_H__
#define __MDR_FILE_FORMAT_H__

#define MDR_IDENT			(('5'<<24)+('M'<<16)+('D'<<8)+'R')
#define MDR_VERSION			2
#define MDR_MAX_BONES		128
#define MDR_PATH_LEN		64
#define MDR_TAG_NAME_LEN	32

#define MC_BITS_X			16
#define MC_BITS_Y			16
#define MC_BITS_Z			16
#define MC_BITS_VECT		16

#define MC_SCALE_X			(1.0f / 64.0f)
#define MC_SCALE_Y			(1.0f / 64.0f)
#define MC_SCALE_Z			(1.0f / 64.0f)
#define MC_SCALE_VECT		(1.0f / (float)((1 << (MC_BITS_VECT - 1)) - 2))
#define MC_COMP_BYTES		24

struct mdrWeight_s {
	int boneIndex;
	float boneWeight;
	vec3_t offset;
};

struct mdrVertex_s {
	vec3_t normal;
	vec2_t texCoords;
	int numWeights;

	const mdrWeight_s *pWeight(u32 weightNum) const {
		return (const mdrWeight_s *)(((const byte *)this) + sizeof(*this) + weightNum * sizeof(mdrWeight_s));
	}
	const mdrVertex_s *pNextVert() const {
		return (const mdrVertex_s *)(((const byte *)this) + sizeof(*this) + this->numWeights * sizeof(mdrWeight_s));
	}
};

struct mdrTriangle_s {
	int indexes[3];
};

struct mdrSurface_s {
	int ident;
	char name[MDR_PATH_LEN];
	char shader[MDR_PATH_LEN];
	int shaderIndex;
	int ofsHeader; // negative byte offset back to mdrHeader_s
	int numVerts;
	int ofsVerts;
	int numTriangles;
	int ofsTriangles;
	int numBoneReferences;
	int ofsBoneReferences;
	int ofsEnd; // byte offset to next surface

	const mdrVertex_s *pFirstVert() const {
		return (const mdrVertex_s *)(((const byte *)this) + ofsVerts);
	}
	const mdrTriangle_s *pTri(u32 triNum) const {
		return (const mdrTriangle_s *)(((const byte *)this) + ofsTriangles + triNum * sizeof(mdrTriangle_s));
	}
	const int *pBoneReferences() const {
		return (const int *)(((const byte *)this) + ofsBoneReferences);
	}
};

struct mdrBone_s {
	float matrix[3][4];
};

struct mdrFrameHeader_s {
	vec3_t bounds[2];
	vec3_t localOrigin;
	float radius;
	char name[16];

	const mdrBone_s *pBone(u32 boneNum) const {
		return (const mdrBone_s *)(((const byte *)this) + sizeof(*this) + boneNum * sizeof(mdrBone_s));
	}
};

struct mdrCompBone_s {
	byte comp[MC_COMP_BYTES];
};

struct mdrCompFrameHeader_s {
	vec3_t bounds[2];
	vec3_t localOrigin;
	float radius;

	const mdrCompBone_s *pCompBone(u32 boneNum) const {
		return (const mdrCompBone_s *)(((const byte *)this) + sizeof(*this) + boneNum * sizeof(mdrCompBone_s));
	}
};

struct mdrLOD_s {
	int numSurfaces;
	int ofsSurfaces;
	int ofsEnd;
};

struct mdrTag_s {
	int boneIndex;
	char name[MDR_TAG_NAME_LEN];
};

struct mdrHeader_s {
	int ident;
	int version;
	char name[MDR_PATH_LEN];

	int numFrames;
	int numBones;
	int ofsFrames; // >= 0: raw mdrFrameHeader_s; < 0: compressed mdrCompFrameHeader_s at -ofsFrames

	int numLODs;
	int ofsLODs;

	int numTags;
	int ofsTags;

	int ofsEnd;
};

inline void MDR_UncompressBoneMatrix(float mat[3][4], const byte comp[MC_COMP_BYTES]) {
	const u16 *words = (const u16 *)comp;
	int val;

	val = (int)words[0] - (1 << (MC_BITS_X - 1));
	mat[0][3] = ((float)val) * MC_SCALE_X;

	val = (int)words[1] - (1 << (MC_BITS_Y - 1));
	mat[1][3] = ((float)val) * MC_SCALE_Y;

	val = (int)words[2] - (1 << (MC_BITS_Z - 1));
	mat[2][3] = ((float)val) * MC_SCALE_Z;

	val = (int)words[3] - (1 << (MC_BITS_VECT - 1));
	mat[0][0] = ((float)val) * MC_SCALE_VECT;
	val = (int)words[4] - (1 << (MC_BITS_VECT - 1));
	mat[0][1] = ((float)val) * MC_SCALE_VECT;
	val = (int)words[5] - (1 << (MC_BITS_VECT - 1));
	mat[0][2] = ((float)val) * MC_SCALE_VECT;

	val = (int)words[6] - (1 << (MC_BITS_VECT - 1));
	mat[1][0] = ((float)val) * MC_SCALE_VECT;
	val = (int)words[7] - (1 << (MC_BITS_VECT - 1));
	mat[1][1] = ((float)val) * MC_SCALE_VECT;
	val = (int)words[8] - (1 << (MC_BITS_VECT - 1));
	mat[1][2] = ((float)val) * MC_SCALE_VECT;

	val = (int)words[9] - (1 << (MC_BITS_VECT - 1));
	mat[2][0] = ((float)val) * MC_SCALE_VECT;
	val = (int)words[10] - (1 << (MC_BITS_VECT - 1));
	mat[2][1] = ((float)val) * MC_SCALE_VECT;
	val = (int)words[11] - (1 << (MC_BITS_VECT - 1));
	mat[2][2] = ((float)val) * MC_SCALE_VECT;
}

#endif // __MDR_FILE_FORMAT_H__
