// metal/qioCommon.metal - unified Apple Metal Shading Language (MSL) definitions for Qio
#ifndef QIO_COMMON_METAL
#define QIO_COMMON_METAL

#include <metal_stdlib>
using namespace metal;

#define AF_NONE         0
#define AF_GT0          1
#define AF_LT128        2
#define AF_GE128        3
#define AF_D3_ALPHATEST 4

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

// 960-byte (60 x 16-byte vector) uniform buffer matching rbUniformBuffer_s at [[buffer(1)]]
struct QioUniforms {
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

// Standard 68-byte rVert_c vertex descriptor input at [[buffer(0)]]
struct QioVSInput3D {
	float3 position [[attribute(0)]];
	float3 normal   [[attribute(1)]];
	float4 color    [[attribute(2)]];
	float2 tc       [[attribute(3)]];
	float2 lc       [[attribute(4)]];
	float3 tangent  [[attribute(5)]];
	float3 binormal [[attribute(6)]];
};

// Standard 20-byte r2dVert_s vertex descriptor input at [[buffer(0)]]
struct QioVSInput2D {
	float3 position [[attribute(0)]];
	float2 tc       [[attribute(1)]];
};

inline bool QioHasPerm(constant QioUniforms &u, uint bit) {
	return (u.u_permFlags.x & bit) != 0u;
}

inline float4 QioMulMat4(float4 c0, float4 c1, float4 c2, float4 c3, float4 v) {
	return c0 * v.x + c1 * v.y + c2 * v.z + c3 * v.w;
}

inline float3 QioMulMat3(float4 c0, float4 c1, float4 c2, float3 v) {
	return c0.xyz * v.x + c1.xyz * v.y + c2.xyz * v.z;
}

inline float2 QioTransformTexCoord(constant QioUniforms &u, float2 tc) {
	float4 r = QioMulMat4(u.u_texMatCol0, u.u_texMatCol1, u.u_texMatCol2, u.u_texMatCol3, float4(tc.x, tc.y, 0.0f, 1.0f));
	return r.xy;
}

inline float2 QioCalcEnvTexCoord(constant QioUniforms &u, float3 vertXYZ, float3 vertNormal) {
	float3 dir = normalize(u.u_viewOrigin.xyz - vertXYZ);
	float twoDot = 2.0f * dot(vertNormal, dir);
	float3 reflected = vertNormal * twoDot - dir;
	return float2(0.5f + reflected.y * 0.5f, 0.5f - reflected.z * 0.5f);
}

inline void QioApplyAlphaTest(constant QioUniforms &u, float alphaVal) {
	int af = int(u.u_alphaClipParams.x + 0.5f);
	if (af == AF_GT0) {
		if (alphaVal <= 0.0f) discard_fragment();
	} else if (af == AF_LT128) {
		if (alphaVal >= 0.5f) discard_fragment();
	} else if (af == AF_GE128) {
		if (alphaVal < 0.5f) discard_fragment();
	} else if (af == AF_D3_ALPHATEST) {
		if (alphaVal < u.u_alphaClipParams.y) discard_fragment();
	}
}

inline void QioApplyClipPlane(constant QioUniforms &u, float3 worldPos) {
	float d = dot(worldPos, u.u_clipPlane.xyz) + u.u_clipPlane.w;
	if (d < 0.0f) {
		discard_fragment();
	}
}

inline float2 QioReliefRayCast(
	texture2d<float> heightTex,
	sampler smp,
	float2 tc,
	float3 ray)
{
	float height = 1.0f;
	float stepSize = 0.1f;
	float tHeight = heightTex.sample(smp, tc, level(0.0f)).a;
	float rz = (abs(ray.z) < 0.001f) ? 0.001f : ray.z;
	float2 delta = float2(-ray.x, -ray.y) * 0.05f / rz;

	for (int i = 1; i <= 10; i++) {
		if (tHeight <= height) {
			height = 1.0f - stepSize * float(i);
			float2 sampleUV = tc - delta * height;
			tHeight = heightTex.sample(smp, sampleUV, level(0.0f)).a;
		}
	}
	height += stepSize;
	for (int j = 0; j < 5; j++) {
		stepSize *= 0.5f;
		height -= stepSize;
		float2 sampleUV = tc - delta * height;
		tHeight = heightTex.sample(smp, sampleUV, level(0.0f)).a;
		if (tHeight >= height) {
			height += stepSize;
		}
	}
	return tc - delta * height;
}

#endif // QIO_COMMON_METAL
