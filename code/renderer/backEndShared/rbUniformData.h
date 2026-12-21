/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// rbUniformData.h - canonical cross-API shader types, permutation flags, and uniform buffer
#ifndef __RB_UNIFORM_DATA_H__
#define __RB_UNIFORM_DATA_H__

#include <shared/typedefs.h>
#include <string.h>

enum rbShaderType_e {
	RB_SHADER_GENERIC = 0,
	RB_SHADER_PER_PIXEL_LIGHTING,
	RB_SHADER_CUBEMAP,
	RB_SHADER_BLENDMAP,
	RB_SHADER_2D,
	RB_SHADER_DEPTH_PASS,
	RB_SHADER_SHOW_NORMALS,
	RB_NUM_SHADER_TYPES
};

enum rbPermFlags_e {
	RBPF_HAS_LIGHTMAP          = (1u << 0),
	RBPF_ONLY_LIGHTMAP         = (1u << 1),
	RBPF_HAS_VERTEX_COLORS     = (1u << 2),
	RBPF_HAS_TEXGEN_ENV        = (1u << 3),
	RBPF_HAS_ALPHAFUNC         = (1u << 4),
	RBPF_HAS_MATERIAL_COLOR    = (1u << 5),
	RBPF_HAS_BUMP_MAP          = (1u << 6),
	RBPF_HAS_BUMP_HEIGHT_MAP   = (1u << 7),
	RBPF_HAS_HEIGHT_MAP        = (1u << 8),
	RBPF_HAS_DELUXEMAP         = (1u << 9),
	RBPF_HAS_SPECULAR_MAP      = (1u << 10),
	RBPF_HAS_SUNLIGHT          = (1u << 11),
	RBPF_HAS_DIR_SHADOW_MAP    = (1u << 12),
	RBPF_HAS_SHADOW_LOD1       = (1u << 13),
	RBPF_HAS_SHADOW_LOD2       = (1u << 14),
	RBPF_HAS_MIN_SHADOW        = (1u << 15),
	RBPF_ENABLE_SHADOW_BLUR    = (1u << 16),
	RBPF_IS_SPOTLIGHT          = (1u << 17),
	RBPF_SPOT_SHADOW_MAP       = (1u << 18),
	RBPF_POINT_SHADOW_MAP      = (1u << 19),
	RBPF_IS_TWO_SIDED          = (1u << 20),
	RBPF_HAS_LIGHT_COLOR       = (1u << 21),
	RBPF_HAS_CLIP_PLANE        = (1u << 22),
	RBPF_HAS_BLEND_BOX         = (1u << 23),
	RBPF_SKIP_SPECULAR         = (1u << 24),
	RBPF_IGNORE_ANGLE_FACTOR   = (1u << 25),
	RBPF_IGNORE_DIST_FACTOR    = (1u << 26),
	RBPF_SHOW_SPLITS           = (1u << 27),
	RBPF_SHOW_SPOT_SHADOWS     = (1u << 28),
	RBPF_SHOW_POINT_SHADOWS    = (1u << 29),
	RBPF_DEPTH_POINT_DISTANCE  = (1u << 30),
	RBPF_USE_SHADOW_CUBEMAP    = (1u << 31)
};

enum rbCubeMapMode_e {
	RBCUBE_SKYBOX = 0,
	RBCUBE_REFLECTION = 1,
	RBCUBE_STATIC_STAGE = 2
};

enum rbPostProcessMode_e {
	RBPOST_NONE = 0,
	RBPOST_BLUR_H = 1,
	RBPOST_BLUR_V = 2,
	RBPOST_BLOOM = 3
};

struct rbShaderPermutation_s {
	rbShaderType_e shaderType;
	u32 flags;
	s32 reliefMappingMode;
	s32 cubeMapMode;
	s32 postProcessMode;

	rbShaderPermutation_s() {
		clear();
	}
	void clear() {
		shaderType = RB_SHADER_GENERIC;
		flags = 0;
		reliefMappingMode = 0;
		cubeMapMode = 0;
		postProcessMode = 0;
	}
	bool equals(const rbShaderPermutation_s &other) const {
		return shaderType == other.shaderType &&
			flags == other.flags &&
			reliefMappingMode == other.reliefMappingMode &&
			cubeMapMode == other.cubeMapMode &&
			postProcessMode == other.postProcessMode;
	}
};

// 16-byte aligned cross-API uniform buffer (960 bytes = 60 x float4).
// Matrices are stored as 4 column float4 vectors matching Qio's matrix_c::_v[16] layout.
struct rbUniformBuffer_s {
	float mvpMatrix[16];            // 0..3
	float modelViewMatrix[16];      // 4..7
	float entityMatrix[16];         // 8..11
	float entityRotationMatrix[16]; // 12..15
	float texMatrix0[16];           // 16..19
	float shadowMatrix0[16];        // 20..23
	float shadowMatrix1[16];        // 24..27
	float shadowMatrix2[16];        // 28..31
	float shadowMatrix3[16];        // 32..35
	float shadowMatrix4[16];        // 36..39
	float shadowMatrix5[16];        // 40..43

	float viewOrigin[4];            // 44: xyz = camOriginEntitySpace, w = timeNowSeconds
	float materialColor[4];         // 45: rgba combined surface * stage color
	float sunDirection[4];          // 46: xyz = sunDirection (entity space), w = sunMinShadow
	float sunColor[4];              // 47: xyz = sunColor, w = shadowMapSize
	float lightOriginRadius[4];     // 48: xyz = lightOrigin (entity space), w = lightRadius
	float lightDirSpotCos[4];       // 49: xyz = lightDir (entity space), w = spotLightMaxCos
	float lightColorShininess[4];   // 50: xyz = lightColor, w = shininess
	float alphaClipParams[4];       // 51: x = alphaFuncType, y = alphaFuncVal, z = blurScale, w = avgLum
	float clipPlane[4];             // 52: xyz = world clip plane normal, w = dist
	float blendBoxMins[4];          // 53: xyz = blendMapBounds.mins, w = viewportW
	float blendBoxMaxs[4];          // 54: xyz = blendMapBounds.maxs, w = viewportH
	float shadowLod0Mins[4];        // 55: xyz = sunShadowBounds[0].mins
	float shadowLod0Maxs[4];        // 56: xyz = sunShadowBounds[0].maxs
	float shadowLod1Mins[4];        // 57: xyz = sunShadowBounds[1].mins
	float shadowLod1Maxs[4];        // 58: xyz = sunShadowBounds[1].maxs
	u32 permFlags[4];               // 59: [0]=flags, [1]=reliefMode, [2]=cubeMapMode, [3]=postProcessMode

	void clear() {
		memset(this, 0, sizeof(*this));
	}
};

// Number of float4 registers used by SM 3.0 (DX9) before the integer permFlags vector
#define RB_UNIFORM_DX9_FLOAT4_COUNT 59

// Canonical texture binding slots across DX9, DX10, DX11, Vulkan, and Metal
enum rbTexSlot_e {
	RB_TEXSLOT_COLORMAP = 0,       // diffuse colormap (or lightmap/deluxemap when solo, or blendMap in blend shader)
	RB_TEXSLOT_LIGHTMAP = 1,       // BSP lightmap (or blendChannelRed, or bloom quarter-res RT)
	RB_TEXSLOT_BUMPMAP = 2,        // normal map (or blendChannelGreen)
	RB_TEXSLOT_HEIGHTMAP = 3,      // height map (or blendChannelBlue)
	RB_TEXSLOT_DELUXEMAP = 4,      // deluxemap
	RB_TEXSLOT_SPECULARMAP = 5,    // specular map
	RB_TEXSLOT_CUBEMAP = 6,        // skybox / reflection / env cubemap
	RB_TEXSLOT_SHADOW0 = 7,        // directional shadow LOD0 / spotlight shadow / point side 0
	RB_TEXSLOT_SHADOW1 = 8,        // directional shadow LOD1 / point side 1
	RB_TEXSLOT_SHADOW2 = 9,        // directional shadow LOD2 / point side 2
	RB_TEXSLOT_SHADOW3 = 10,       // point side 3
	RB_TEXSLOT_SHADOW4 = 11,       // point side 4
	RB_TEXSLOT_SHADOW5 = 12,       // point side 5
	RB_NUM_TEXSLOTS = 13
};

#endif // __RB_UNIFORM_DATA_H__
