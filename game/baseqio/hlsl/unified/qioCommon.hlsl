// hlsl/unified/qioCommon.hlsl - unified cross-API shader definitions (DX9 SM3, DX10 SM4, DX11 SM5, Vulkan SPIR-V)
#ifndef QIO_COMMON_HLSL
#define QIO_COMMON_HLSL

#ifndef QIO_HLSL_API
#define QIO_HLSL_API 11
#endif

#ifndef AF_NONE
#define AF_NONE 0
#define AF_GT0 1
#define AF_LT128 2
#define AF_GE128 3
#define AF_D3_ALPHATEST 4
#endif

// Permutation bit constants matching rbPermFlags_e in rbUniformData.h
#define RBPF_HAS_LIGHTMAP          (1u << 0)
#define RBPF_ONLY_LIGHTMAP         (1u << 1)
#define RBPF_HAS_VERTEX_COLORS     (1u << 2)
#define RBPF_HAS_TEXGEN_ENV        (1u << 3)
#define RBPF_HAS_ALPHAFUNC         (1u << 4)
#define RBPF_HAS_MATERIAL_COLOR    (1u << 5)
#define RBPF_HAS_BUMP_MAP          (1u << 6)
#define RBPF_HAS_BUMP_HEIGHT_MAP   (1u << 7)
#define RBPF_HAS_HEIGHT_MAP        (1u << 8)
#define RBPF_HAS_DELUXEMAP         (1u << 9)
#define RBPF_HAS_SPECULAR_MAP      (1u << 10)
#define RBPF_HAS_SUNLIGHT          (1u << 11)
#define RBPF_HAS_DIR_SHADOW_MAP    (1u << 12)
#define RBPF_HAS_SHADOW_LOD1       (1u << 13)
#define RBPF_HAS_SHADOW_LOD2       (1u << 14)
#define RBPF_HAS_MIN_SHADOW        (1u << 15)
#define RBPF_ENABLE_SHADOW_BLUR    (1u << 16)
#define RBPF_IS_SPOTLIGHT          (1u << 17)
#define RBPF_SPOT_SHADOW_MAP       (1u << 18)
#define RBPF_POINT_SHADOW_MAP      (1u << 19)
#define RBPF_IS_TWO_SIDED          (1u << 20)
#define RBPF_HAS_LIGHT_COLOR       (1u << 21)
#define RBPF_HAS_CLIP_PLANE        (1u << 22)
#define RBPF_HAS_BLEND_BOX         (1u << 23)
#define RBPF_SKIP_SPECULAR         (1u << 24)
#define RBPF_IGNORE_ANGLE_FACTOR   (1u << 25)
#define RBPF_IGNORE_DIST_FACTOR    (1u << 26)
#define RBPF_SHOW_SPLITS           (1u << 27)
#define RBPF_SHOW_SPOT_SHADOWS     (1u << 28)
#define RBPF_SHOW_POINT_SHADOWS    (1u << 29)

#if QIO_HLSL_API == 9
	#define QIO_SV_POSITION POSITION
	#define QIO_SV_TARGET   COLOR0

	float4 u_mvpCol0        : register(c0);
	float4 u_mvpCol1        : register(c1);
	float4 u_mvpCol2        : register(c2);
	float4 u_mvpCol3        : register(c3);

	float4 u_mvCol0         : register(c4);
	float4 u_mvCol1         : register(c5);
	float4 u_mvCol2         : register(c6);
	float4 u_mvCol3         : register(c7);

	float4 u_entCol0        : register(c8);
	float4 u_entCol1        : register(c9);
	float4 u_entCol2        : register(c10);
	float4 u_entCol3        : register(c11);

	float4 u_entRotCol0     : register(c12);
	float4 u_entRotCol1     : register(c13);
	float4 u_entRotCol2     : register(c14);
	float4 u_entRotCol3     : register(c15);

	float4 u_texMatCol0     : register(c16);
	float4 u_texMatCol1     : register(c17);
	float4 u_texMatCol2     : register(c18);
	float4 u_texMatCol3     : register(c19);

	float4 u_shadow0Col0    : register(c20);
	float4 u_shadow0Col1    : register(c21);
	float4 u_shadow0Col2    : register(c22);
	float4 u_shadow0Col3    : register(c23);

	float4 u_shadow1Col0    : register(c24);
	float4 u_shadow1Col1    : register(c25);
	float4 u_shadow1Col2    : register(c26);
	float4 u_shadow1Col3    : register(c27);

	float4 u_shadow2Col0    : register(c28);
	float4 u_shadow2Col1    : register(c29);
	float4 u_shadow2Col2    : register(c30);
	float4 u_shadow2Col3    : register(c31);

	float4 u_shadow3Col0    : register(c32);
	float4 u_shadow3Col1    : register(c33);
	float4 u_shadow3Col2    : register(c34);
	float4 u_shadow3Col3    : register(c35);

	float4 u_shadow4Col0    : register(c36);
	float4 u_shadow4Col1    : register(c37);
	float4 u_shadow4Col2    : register(c38);
	float4 u_shadow4Col3    : register(c39);

	float4 u_shadow5Col0    : register(c40);
	float4 u_shadow5Col1    : register(c41);
	float4 u_shadow5Col2    : register(c42);
	float4 u_shadow5Col3    : register(c43);

	float4 u_viewOrigin           : register(c44);
	float4 u_materialColor        : register(c45);
	float4 u_sunDirection         : register(c46);
	float4 u_sunColor             : register(c47);
	float4 u_lightOriginRadius    : register(c48);
	float4 u_lightDirSpotCos      : register(c49);
	float4 u_lightColorShininess  : register(c50);
	float4 u_alphaClipParams      : register(c51);
	float4 u_clipPlane            : register(c52);
	float4 u_blendBoxMins         : register(c53);
	float4 u_blendBoxMaxs         : register(c54);
	float4 u_shadowLod0Mins       : register(c55);
	float4 u_shadowLod0Maxs       : register(c56);
	float4 u_shadowLod1Mins       : register(c57);
	float4 u_shadowLod1Maxs       : register(c58);

	sampler2D   t_colorMap    : register(s0);
	sampler2D   t_lightMap    : register(s1);
	sampler2D   t_bumpMap     : register(s2);
	sampler2D   t_heightMap   : register(s3);
	sampler2D   t_deluxeMap   : register(s4);
	sampler2D   t_specularMap : register(s5);
	samplerCUBE t_cubeMap     : register(s6);
	sampler2D   t_shadow0     : register(s7);
	sampler2D   t_shadow1     : register(s8);
	sampler2D   t_shadow2     : register(s9);
	sampler2D   t_shadow3     : register(s10);
	sampler2D   t_shadow4     : register(s11);
	sampler2D   t_shadow5     : register(s12);

	#define QIO_SAMPLE_2D(tex, uv)       tex2D(tex, uv)
	#define QIO_SAMPLE_2D_LOD0(tex, uv)  tex2Dlod(tex, float4(uv, 0.0, 0.0))
	#define QIO_SAMPLE_CUBE(tex, dir)    texCUBE(tex, dir)
	#define QIO_SAMPLE_SHADOW(tex, uv)   tex2Dlod(tex, float4(uv, 0.0, 0.0)).r
#else
	#define QIO_SV_POSITION SV_Position
	#define QIO_SV_TARGET   SV_Target

	#if QIO_HLSL_API == 12
	#define QIO_VK_BINDING(b, s) [[vk::binding(b, s)]]
	#define QIO_DYNAMIC_PERM 1
	#else
	#define QIO_VK_BINDING(b, s)
	#endif

	QIO_VK_BINDING(0, 0) cbuffer QioUniforms : register(b0) {
		float4 u_mvpCol0;        float4 u_mvpCol1;        float4 u_mvpCol2;        float4 u_mvpCol3;
		float4 u_mvCol0;         float4 u_mvCol1;         float4 u_mvCol2;         float4 u_mvCol3;
		float4 u_entCol0;        float4 u_entCol1;        float4 u_entCol2;        float4 u_entCol3;
		float4 u_entRotCol0;     float4 u_entRotCol1;     float4 u_entRotCol2;     float4 u_entRotCol3;
		float4 u_texMatCol0;     float4 u_texMatCol1;     float4 u_texMatCol2;     float4 u_texMatCol3;
		float4 u_shadow0Col0;    float4 u_shadow0Col1;    float4 u_shadow0Col2;    float4 u_shadow0Col3;
		float4 u_shadow1Col0;    float4 u_shadow1Col1;    float4 u_shadow1Col2;    float4 u_shadow1Col3;
		float4 u_shadow2Col0;    float4 u_shadow2Col1;    float4 u_shadow2Col2;    float4 u_shadow2Col3;
		float4 u_shadow3Col0;    float4 u_shadow3Col1;    float4 u_shadow3Col2;    float4 u_shadow3Col3;
		float4 u_shadow4Col0;    float4 u_shadow4Col1;    float4 u_shadow4Col2;    float4 u_shadow4Col3;
		float4 u_shadow5Col0;    float4 u_shadow5Col1;    float4 u_shadow5Col2;    float4 u_shadow5Col3;

		float4 u_viewOrigin;
		float4 u_materialColor;
		float4 u_sunDirection;
		float4 u_sunColor;
		float4 u_lightOriginRadius;
		float4 u_lightDirSpotCos;
		float4 u_lightColorShininess;
		float4 u_alphaClipParams;
		float4 u_clipPlane;
		float4 u_blendBoxMins;
		float4 u_blendBoxMaxs;
		float4 u_shadowLod0Mins;
		float4 u_shadowLod0Maxs;
		float4 u_shadowLod1Mins;
		float4 u_shadowLod1Maxs;
		uint4  u_permFlags;
	};

	QIO_VK_BINDING(1, 0)  Texture2D   t_colorMap    : register(t0);
	QIO_VK_BINDING(2, 0)  Texture2D   t_lightMap    : register(t1);
	QIO_VK_BINDING(3, 0)  Texture2D   t_bumpMap     : register(t2);
	QIO_VK_BINDING(4, 0)  Texture2D   t_heightMap   : register(t3);
	QIO_VK_BINDING(5, 0)  Texture2D   t_deluxeMap   : register(t4);
	QIO_VK_BINDING(6, 0)  Texture2D   t_specularMap : register(t5);
	QIO_VK_BINDING(7, 0)  TextureCube t_cubeMap     : register(t6);
	QIO_VK_BINDING(8, 0)  Texture2D   t_shadow0     : register(t7);
	QIO_VK_BINDING(9, 0)  Texture2D   t_shadow1     : register(t8);
	QIO_VK_BINDING(10, 0) Texture2D   t_shadow2     : register(t9);
	QIO_VK_BINDING(11, 0) Texture2D   t_shadow3     : register(t10);
	QIO_VK_BINDING(12, 0) Texture2D   t_shadow4     : register(t11);
	QIO_VK_BINDING(13, 0) Texture2D   t_shadow5     : register(t12);

	QIO_VK_BINDING(14, 0) SamplerState s_colorSampler  : register(s0);
	QIO_VK_BINDING(15, 0) SamplerState s_lightSampler  : register(s1);
	QIO_VK_BINDING(16, 0) SamplerState s_clampSampler  : register(s2);

	#define QIO_SAMPLE_2D(tex, uv)       (tex).Sample(s_colorSampler, (uv))
	#define QIO_SAMPLE_LM(tex, uv)       (tex).Sample(s_lightSampler, (uv))
	#define QIO_SAMPLE_2D_LOD0(tex, uv)  (tex).SampleLevel(s_colorSampler, (uv), 0.0)
	#define QIO_SAMPLE_CUBE(tex, dir)    (tex).Sample(s_clampSampler, (dir))
	#define QIO_SAMPLE_SHADOW(tex, uv)   (tex).SampleLevel(s_clampSampler, (uv), 0.0).r
#endif

#ifndef QIO_SAMPLE_LM
#define QIO_SAMPLE_LM(tex, uv) QIO_SAMPLE_2D(tex, uv)
#endif

// Static vs dynamic permutation helpers
#ifdef QIO_DYNAMIC_PERM
	#define QIO_PERM(bit) ((u_permFlags.x & (bit)) != 0u)
	#define QIO_RELIEF_ENABLED (u_permFlags.y > 0u)
	#define QIO_CUBE_MODE (u_permFlags.z)
	#define QIO_POST_MODE (u_permFlags.w)
#else
	#ifdef HAS_LIGHTMAP
		#define S_HAS_LIGHTMAP 1
	#else
		#define S_HAS_LIGHTMAP 0
	#endif
	#ifdef ONLY_USE_LIGHTMAP
		#define S_ONLY_LIGHTMAP 1
	#else
		#define S_ONLY_LIGHTMAP 0
	#endif
	#ifdef HAS_VERTEXCOLORS
		#define S_HAS_VCOL 1
	#else
		#define S_HAS_VCOL 0
	#endif
	#ifdef HAS_TEXGEN_ENVIROMENT
		#define S_HAS_TEXGEN_ENV 1
	#else
		#define S_HAS_TEXGEN_ENV 0
	#endif
	#ifdef HAS_ALPHAFUNC
		#define S_HAS_ALPHAFUNC 1
	#else
		#define S_HAS_ALPHAFUNC 0
	#endif
	#ifdef HAS_MATERIAL_COLOR
		#define S_HAS_MATCOLOR 1
	#else
		#define S_HAS_MATCOLOR 0
	#endif
	#ifdef HAS_BUMP_MAP
		#define S_HAS_BUMP 1
	#else
		#define S_HAS_BUMP 0
	#endif
	#ifdef HAS_BUMP_HEIGHTMAP_MAP
		#define S_HAS_BUMPH 1
	#else
		#define S_HAS_BUMPH 0
	#endif
	#ifdef HAS_HEIGHT_MAP
		#define S_HAS_HEIGHT 1
	#else
		#define S_HAS_HEIGHT 0
	#endif
	#ifdef HAS_DELUXEMAP
		#define S_HAS_DELUXE 1
	#else
		#define S_HAS_DELUXE 0
	#endif
	#ifdef HAS_SPECULAR_MAP
		#define S_HAS_SPEC 1
	#else
		#define S_HAS_SPEC 0
	#endif
	#ifdef HAS_SUNLIGHT
		#define S_HAS_SUN 1
	#else
		#define S_HAS_SUN 0
	#endif
	#ifdef HAS_DIRECTIONAL_SHADOW_MAPPING
		#define S_HAS_DIR_SM 1
	#else
		#define S_HAS_DIR_SM 0
	#endif
	#ifdef HAS_SHADOWMAP_LOD1
		#define S_HAS_SM_LOD1 1
	#else
		#define S_HAS_SM_LOD1 0
	#endif
	#ifdef HAS_SHADOWMAP_LOD2
		#define S_HAS_SM_LOD2 1
	#else
		#define S_HAS_SM_LOD2 0
	#endif
	#ifdef HAS_MIN_SHADOW
		#define S_HAS_MIN_SHADOW 1
	#else
		#define S_HAS_MIN_SHADOW 0
	#endif
	#ifdef ENABLE_SHADOW_MAPPING_BLUR
		#define S_SM_BLUR 1
	#else
		#define S_SM_BLUR 0
	#endif
	#ifdef LIGHT_IS_SPOTLIGHT
		#define S_IS_SPOT 1
	#else
		#define S_IS_SPOT 0
	#endif
	#ifdef SHADOW_MAPPING_SPOTLIGHT
		#define S_SPOT_SM 1
	#else
		#define S_SPOT_SM 0
	#endif
	#ifdef SHADOW_MAPPING_POINT_LIGHT
		#define S_POINT_SM 1
	#else
		#define S_POINT_SM 0
	#endif
	#ifdef MATERIAL_TWO_SIDED
		#define S_TWO_SIDED 1
	#else
		#define S_TWO_SIDED 0
	#endif
	#ifdef HAS_LIGHT_COLOR
		#define S_HAS_LCOL 1
	#else
		#define S_HAS_LCOL 0
	#endif
	#ifdef HAS_CLIP_PLANE
		#define S_HAS_CLIP 1
	#else
		#define S_HAS_CLIP 0
	#endif
	#ifdef HAS_BLEND_BOX
		#define S_HAS_BLENDBOX 1
	#else
		#define S_HAS_BLENDBOX 0
	#endif
	#ifdef DEBUG_IGNOREANGLEFACTOR
		#define S_IGN_ANGLE 1
	#else
		#define S_IGN_ANGLE 0
	#endif
	#ifdef DEBUG_IGNOREDISTANCEFACTOR
		#define S_IGN_DIST 1
	#else
		#define S_IGN_DIST 0
	#endif
	#ifdef DEBUG_SHADOWMAPPING_SHOW_SPLITS
		#define S_SHOW_SPLITS 1
	#else
		#define S_SHOW_SPLITS 0
	#endif
	#ifdef DEBUG_SHOW_SPOTLIGHT_SHADOWS
		#define S_SHOW_SPOT_SM 1
	#else
		#define S_SHOW_SPOT_SM 0
	#endif
	#ifdef DEBUG_SHOW_POINTLIGHT_SHADOWS
		#define S_SHOW_POINT_SM 1
	#else
		#define S_SHOW_POINT_SM 0
	#endif
	#ifdef USE_RELIEF_MAPPING
		#define QIO_RELIEF_ENABLED (1)
	#else
		#define QIO_RELIEF_ENABLED (0)
	#endif
	#ifndef QIO_CUBEMAP_MODE
		#define QIO_CUBEMAP_MODE 0
	#endif
	#ifndef QIO_POSTPROCESS_MODE
		#define QIO_POSTPROCESS_MODE 0
	#endif
	#define QIO_CUBE_MODE (QIO_CUBEMAP_MODE)
	#define QIO_POST_MODE (QIO_POSTPROCESS_MODE)
#endif

// Column-major 4x4 * float4 matching Qio's matrix_c::transformVec4
float4 QioMulMat4(float4 c0, float4 c1, float4 c2, float4 c3, float4 v) {
	return c0 * v.x + c1 * v.y + c2 * v.z + c3 * v.w;
}

float3 QioMulMat3(float4 c0, float4 c1, float4 c2, float3 v) {
	return c0.xyz * v.x + c1.xyz * v.y + c2.xyz * v.z;
}

float2 QioTransformTexCoord(float2 tc) {
	float4 r = QioMulMat4(u_texMatCol0, u_texMatCol1, u_texMatCol2, u_texMatCol3, float4(tc.x, tc.y, 0.0, 1.0));
	return r.xy;
}

float2 QioCalcEnvTexCoord(float3 vertXYZ, float3 vertNormal) {
	float3 dir = normalize(u_viewOrigin.xyz - vertXYZ);
	float twoDot = 2.0 * dot(vertNormal, dir);
	float3 reflected = vertNormal * twoDot - dir;
	return float2(0.5 + reflected.y * 0.5, 0.5 - reflected.z * 0.5);
}

void QioApplyAlphaTest(float alphaVal) {
	int af = (int)(u_alphaClipParams.x + 0.5);
	if (af == AF_GT0) {
		if (alphaVal <= 0.0) discard;
	} else if (af == AF_LT128) {
		if (alphaVal >= 0.5) discard;
	} else if (af == AF_GE128) {
		if (alphaVal < 0.5) discard;
	} else if (af == AF_D3_ALPHATEST) {
		if (alphaVal < u_alphaClipParams.y) discard;
	}
}

void QioApplyClipPlane(float3 worldPos) {
	float d = dot(worldPos, u_clipPlane.xyz) + u_clipPlane.w;
	if (d < 0.0) {
		discard;
	}
}

#if defined(QIO_DYNAMIC_PERM) || S_HAS_HEIGHT || S_HAS_BUMPH
// Relief mapping raycast matching game/baseqio/glsl/reliefMappingRayCast.inc
float2 QioReliefRayCast(float2 tc, float3 ray, bool useBumpAlpha) {
	float height = 1.0;
	float stepSize = 0.1;
	float tHeight = useBumpAlpha ? QIO_SAMPLE_2D_LOD0(t_bumpMap, tc).a : QIO_SAMPLE_2D_LOD0(t_heightMap, tc).a;
	float rz = (abs(ray.z) < 0.001) ? 0.001 : ray.z;
	float2 delta = float2(-ray.x, -ray.y) * 0.05 / rz;

	[unroll]
	for (int i = 1; i <= 10; i++) {
		if (tHeight <= height) {
			height = 1.0 - stepSize * (float)i;
			float2 sampleUV = tc - delta * height;
			tHeight = useBumpAlpha ? QIO_SAMPLE_2D_LOD0(t_bumpMap, sampleUV).a : QIO_SAMPLE_2D_LOD0(t_heightMap, sampleUV).a;
		}
	}
	height += stepSize;
	[unroll]
	for (int j = 0; j < 5; j++) {
		stepSize *= 0.5;
		height -= stepSize;
		float2 sampleUV = tc - delta * height;
		tHeight = useBumpAlpha ? QIO_SAMPLE_2D_LOD0(t_bumpMap, sampleUV).a : QIO_SAMPLE_2D_LOD0(t_heightMap, sampleUV).a;
		if (tHeight >= height) {
			height += stepSize;
		}
	}
	return tc - delta * height;
}
#endif

// Standard 68-byte rVert_c vertex shader input
struct QioVSInput3D {
	float3 position : POSITION;
	float3 normal   : NORMAL;
	float4 color    : COLOR0;
	float2 tc       : TEXCOORD0;
	float2 lc       : TEXCOORD1;
	float3 tangent  : TANGENT;
	float3 binormal : BINORMAL;
};

// Standard 20-byte r2dVert_s vertex shader input
struct QioVSInput2D {
	float3 position : POSITION;
	float2 tc       : TEXCOORD0;
};

#endif // QIO_COMMON_HLSL
