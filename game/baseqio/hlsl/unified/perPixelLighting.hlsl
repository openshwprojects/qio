// hlsl/unified/perPixelLighting.hlsl - unified dynamic point & spot lighting shader
#include "qioCommon.hlsl"

#ifdef QIO_DYNAMIC_PERM
	#define HAS_ALPHA_COND     QIO_PERM(RBPF_HAS_ALPHAFUNC)
	#define HAS_BUMP_COND      QIO_PERM(RBPF_HAS_BUMP_MAP)
	#define HAS_BUMPH_COND     QIO_PERM(RBPF_HAS_BUMP_HEIGHT_MAP)
	#define HAS_HMAP_COND      QIO_PERM(RBPF_HAS_HEIGHT_MAP)
	#define HAS_SPEC_COND      QIO_PERM(RBPF_HAS_SPECULAR_MAP)
	#define IS_SPOT_COND       QIO_PERM(RBPF_IS_SPOTLIGHT)
	#define HAS_SPOT_SM_COND   QIO_PERM(RBPF_SPOT_SHADOW_MAP)
	#define HAS_POINT_SM_COND  QIO_PERM(RBPF_POINT_SHADOW_MAP)
	#define HAS_SMBLUR_COND    QIO_PERM(RBPF_ENABLE_SHADOW_BLUR)
	#define IS_TWOSIDED_COND   QIO_PERM(RBPF_IS_TWO_SIDED)
	#define HAS_LCOL_COND      QIO_PERM(RBPF_HAS_LIGHT_COLOR)
	#define HAS_CLIP_COND      QIO_PERM(RBPF_HAS_CLIP_PLANE)
	#define IGN_ANGLE_COND     QIO_PERM(RBPF_IGNORE_ANGLE_FACTOR)
	#define IGN_DIST_COND      QIO_PERM(RBPF_IGNORE_DIST_FACTOR)
	#define SHOW_SPOT_SM_COND  QIO_PERM(RBPF_SHOW_SPOT_SHADOWS)
	#define SHOW_POINT_SM_COND QIO_PERM(RBPF_SHOW_POINT_SHADOWS)
#else
	#define HAS_ALPHA_COND     S_HAS_ALPHAFUNC
	#define HAS_BUMP_COND      S_HAS_BUMP
	#define HAS_BUMPH_COND     S_HAS_BUMPH
	#define HAS_HMAP_COND      S_HAS_HEIGHT
	#define HAS_SPEC_COND      S_HAS_SPEC
	#define IS_SPOT_COND       S_IS_SPOT
	#define HAS_SPOT_SM_COND   S_SPOT_SM
	#define HAS_POINT_SM_COND  S_POINT_SM
	#define HAS_SMBLUR_COND    S_SM_BLUR
	#define IS_TWOSIDED_COND   S_TWO_SIDED
	#define HAS_LCOL_COND      S_HAS_LCOL
	#define HAS_CLIP_COND      S_HAS_CLIP
	#define IGN_ANGLE_COND     S_IGN_ANGLE
	#define IGN_DIST_COND      S_IGN_DIST
	#define SHOW_SPOT_SM_COND  S_SHOW_SPOT_SM
	#define SHOW_POINT_SM_COND S_SHOW_POINT_SM
#endif

struct LightPSInput {
	float4 pos         : QIO_SV_POSITION;
	float2 tc          : TEXCOORD0;
	float3 localPos    : TEXCOORD1;
	float3 localNormal : TEXCOORD2;
	float3 worldPos    : TEXCOORD3;
	float3 tbnEyeDir   : TEXCOORD4;
	float3 tangent     : TEXCOORD5;
	float3 binormal    : TEXCOORD6;
};

LightPSInput VSMain(QioVSInput3D input) {
	LightPSInput o;
	float4 lp = float4(input.position, 1.0);
	o.pos = QioMulMat4(u_mvpCol0, u_mvpCol1, u_mvpCol2, u_mvpCol3, lp);
	o.worldPos = QioMulMat4(u_entCol0, u_entCol1, u_entCol2, u_entCol3, lp).xyz;
	o.tc = QioTransformTexCoord(input.tc);
	o.localPos = input.position;
	o.localNormal = input.normal;
	o.tangent = input.tangent;
	o.binormal = input.binormal;

	float3 dirEye = u_viewOrigin.xyz - input.position;
	o.tbnEyeDir = float3(
		dot(input.tangent, dirEye),
		dot(input.binormal, dirEye),
		dot(input.normal, dirEye));
	return o;
}

#if defined(QIO_DYNAMIC_PERM) || S_SPOT_SM || S_POINT_SM
int SelectCubeSide(float3 v) {
	static const float3 normals[6] = {
		float3( 1.0,  0.0,  0.0),
		float3(-1.0,  0.0,  0.0),
		float3( 0.0, -1.0,  0.0),
		float3( 0.0,  1.0,  0.0),
		float3( 0.0,  0.0, -1.0),
		float3( 0.0,  0.0,  1.0)
	};
	float minDot = 0.0;
	int best = 0;
	[unroll]
	for (int i = 0; i < 6; i++) {
		float d = dot(normals[i], v);
		if (d < minDot) {
			minDot = d;
			best = i;
		}
	}
	return best;
}

float SampleLightShadowSide(int side, float4 sc, bool doBlur) {
	if (sc.w <= 0.0) return 1.0;
	float bias = 0.002;
	if (!doBlur) {
		float3 proj = sc.xyz / sc.w;
		if (proj.x < 0.0 || proj.x > 1.0 || proj.y < 0.0 || proj.y > 1.0) return 1.0;
		float d = 1.0;
		if (side == 0) d = QIO_SAMPLE_SHADOW(t_shadow0, proj.xy);
		else if (side == 1) d = QIO_SAMPLE_SHADOW(t_shadow1, proj.xy);
		else if (side == 2) d = QIO_SAMPLE_SHADOW(t_shadow2, proj.xy);
		else if (side == 3) d = QIO_SAMPLE_SHADOW(t_shadow3, proj.xy);
		else if (side == 4) d = QIO_SAMPLE_SHADOW(t_shadow4, proj.xy);
		else d = QIO_SAMPLE_SHADOW(t_shadow5, proj.xy);
		return (proj.z - bias <= d) ? 1.0 : 0.0;
	}
	float invSize = 1.0 / max(u_sunColor.w, 64.0);
	float sum = 0.0;
	[unroll]
	for (int iy = -1; iy <= 1; iy++) {
		[unroll]
		for (int ix = -1; ix <= 1; ix++) {
			float3 proj = (sc.xyz + float3((float)ix * invSize * sc.w, (float)iy * invSize * sc.w, 0.0)) / sc.w;
			float d = 1.0;
			if (side == 0) d = QIO_SAMPLE_SHADOW(t_shadow0, proj.xy);
			else if (side == 1) d = QIO_SAMPLE_SHADOW(t_shadow1, proj.xy);
			else if (side == 2) d = QIO_SAMPLE_SHADOW(t_shadow2, proj.xy);
			else if (side == 3) d = QIO_SAMPLE_SHADOW(t_shadow3, proj.xy);
			else if (side == 4) d = QIO_SAMPLE_SHADOW(t_shadow4, proj.xy);
			else d = QIO_SAMPLE_SHADOW(t_shadow5, proj.xy);
			sum += (proj.z - bias <= d) ? 1.0 : 0.0;
		}
	}
	return sum / 9.0;
}
#endif

float4 PSMain(LightPSInput input) : QIO_SV_TARGET {
	if (HAS_CLIP_COND) {
		QioApplyClipPlane(input.worldPos);
	}

	float2 texCoord = input.tc;
#if defined(QIO_DYNAMIC_PERM) || S_HAS_HEIGHT || S_HAS_BUMPH
	if (HAS_HMAP_COND || HAS_BUMPH_COND) {
		float3 eyeDir = normalize(input.tbnEyeDir);
		if (QIO_RELIEF_ENABLED) {
			texCoord = QioReliefRayCast(texCoord, eyeDir, HAS_BUMPH_COND != 0);
		} else {
			float4 ofs = (HAS_BUMPH_COND ? QIO_SAMPLE_2D(t_bumpMap, texCoord) : QIO_SAMPLE_2D(t_heightMap, texCoord)) * 0.05 - 0.02;
			texCoord = ofs.xy * eyeDir.xy + texCoord;
		}
	}
#endif

	float3 lightToVert = u_lightOriginRadius.xyz - input.localPos;
	float dist = length(lightToVert);
	float radius = u_lightOriginRadius.w;
	if (dist > radius || radius <= 0.0) {
		return float4(0.0, 0.0, 0.0, 0.0);
	}
	float3 lightDir = lightToVert / max(dist, 0.0001);

	if (IS_SPOT_COND) {
		float spotDot = dot(lightDir, u_lightDirSpotCos.xyz);
		if (-spotDot < u_lightDirSpotCos.w) {
			return float4(0.0, 0.0, 0.0, 0.0);
		}
	}

	float3 useNormal = normalize(input.localNormal);
	if (HAS_BUMP_COND) {
		float3 bumpN = (QIO_SAMPLE_2D(t_bumpMap, texCoord).xyz - 0.5) * 2.0;
		useNormal = normalize(input.tangent * bumpN.x + input.binormal * bumpN.y + input.localNormal * bumpN.z);
	}

	float angleFactor = dot(useNormal, lightDir);
	if (IS_TWOSIDED_COND) {
		angleFactor = abs(angleFactor);
	}
	if (angleFactor <= 0.0) {
		return float4(0.0, 0.0, 0.0, 0.0);
	}
	if (IGN_ANGLE_COND) angleFactor = 1.0;

	float distanceFactor = 1.0 - (dist / radius);
	if (IGN_DIST_COND) distanceFactor = 1.0;

	float shadow = 1.0;
#if defined(QIO_DYNAMIC_PERM) || S_SPOT_SM || S_POINT_SM
	if (HAS_SPOT_SM_COND) {
		float4 sc = QioMulMat4(u_shadow0Col0, u_shadow0Col1, u_shadow0Col2, u_shadow0Col3, float4(input.localPos, 1.0));
		shadow = SampleLightShadowSide(0, sc, HAS_SMBLUR_COND != 0);
	} else if (HAS_POINT_SM_COND) {
		float3 lightWorld = QioMulMat4(u_entCol0, u_entCol1, u_entCol2, u_entCol3, float4(u_lightOriginRadius.xyz, 1.0)).xyz;
		int side = SelectCubeSide(lightWorld - input.worldPos);
		float4 lp = float4(input.localPos, 1.0);
		float4 sc;
		if (side == 0) sc = QioMulMat4(u_shadow0Col0, u_shadow0Col1, u_shadow0Col2, u_shadow0Col3, lp);
		else if (side == 1) sc = QioMulMat4(u_shadow1Col0, u_shadow1Col1, u_shadow1Col2, u_shadow1Col3, lp);
		else if (side == 2) sc = QioMulMat4(u_shadow2Col0, u_shadow2Col1, u_shadow2Col2, u_shadow2Col3, lp);
		else if (side == 3) sc = QioMulMat4(u_shadow3Col0, u_shadow3Col1, u_shadow3Col2, u_shadow3Col3, lp);
		else if (side == 4) sc = QioMulMat4(u_shadow4Col0, u_shadow4Col1, u_shadow4Col2, u_shadow4Col3, lp);
		else sc = QioMulMat4(u_shadow5Col0, u_shadow5Col1, u_shadow5Col2, u_shadow5Col3, lp);
		shadow = SampleLightShadowSide(side, sc, HAS_SMBLUR_COND != 0);
	}
#endif

	float4 texColor = QIO_SAMPLE_2D(t_colorMap, texCoord);
	if (HAS_ALPHA_COND) {
		QioApplyAlphaTest(texColor.a);
	}

	float4 finalCol;
	if (HAS_SPEC_COND) {
		float3 viewVec = normalize(u_viewOrigin.xyz - input.localPos);
		float3 reflVec = normalize(-reflect(lightDir, useNormal));
		float shininess = u_lightColorShininess.w;
		float4 specSample = QIO_SAMPLE_2D(t_specularMap, texCoord);
		float4 specFinal = (shininess > 0.0) ? (specSample * pow(max(0.0, dot(reflVec, viewVec)), shininess)) : float4(0.0, 0.0, 0.0, 0.0);
		finalCol = (texColor + specFinal) * (angleFactor * distanceFactor * shadow);
	} else {
		finalCol = texColor * (angleFactor * distanceFactor * shadow);
	}

	if (HAS_LCOL_COND) {
		finalCol.rgb *= u_lightColorShininess.xyz;
	}
	if (SHOW_SPOT_SM_COND && HAS_SPOT_SM_COND && shadow < 0.5) {
		finalCol += float4(1.0, 0.0, 0.0, 1.0);
	}
	if (SHOW_POINT_SM_COND && HAS_POINT_SM_COND && shadow < 0.5) {
		finalCol += float4(0.0, 1.0, 0.0, 1.0);
	}
	return finalCol;
}
