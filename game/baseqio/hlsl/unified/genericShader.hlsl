// hlsl/unified/genericShader.hlsl - unified 3D material stage shader
#include "qioCommon.hlsl"

#ifdef QIO_DYNAMIC_PERM
	#define HAS_LM_COND      QIO_PERM(RBPF_HAS_LIGHTMAP)
	#define ONLY_LM_COND     QIO_PERM(RBPF_ONLY_LIGHTMAP)
	#define HAS_VCOL_COND    QIO_PERM(RBPF_HAS_VERTEX_COLORS)
	#define HAS_ENV_COND     QIO_PERM(RBPF_HAS_TEXGEN_ENV)
	#define HAS_ALPHA_COND   QIO_PERM(RBPF_HAS_ALPHAFUNC)
	#define HAS_MCOL_COND    QIO_PERM(RBPF_HAS_MATERIAL_COLOR)
	#define HAS_BUMP_COND    QIO_PERM(RBPF_HAS_BUMP_MAP)
	#define HAS_HMAP_COND    QIO_PERM(RBPF_HAS_HEIGHT_MAP)
	#define HAS_DLX_COND     QIO_PERM(RBPF_HAS_DELUXEMAP)
	#define HAS_SUN_COND     QIO_PERM(RBPF_HAS_SUNLIGHT)
	#define HAS_DSM_COND     QIO_PERM(RBPF_HAS_DIR_SHADOW_MAP)
	#define HAS_LOD1_COND    QIO_PERM(RBPF_HAS_SHADOW_LOD1)
	#define HAS_LOD2_COND    QIO_PERM(RBPF_HAS_SHADOW_LOD2)
	#define HAS_MINSH_COND   QIO_PERM(RBPF_HAS_MIN_SHADOW)
	#define HAS_SMBLUR_COND  QIO_PERM(RBPF_ENABLE_SHADOW_BLUR)
	#define HAS_CLIP_COND    QIO_PERM(RBPF_HAS_CLIP_PLANE)
	#define HAS_SPLITS_COND  QIO_PERM(RBPF_SHOW_SPLITS)
#else
	#define HAS_LM_COND      S_HAS_LIGHTMAP
	#define ONLY_LM_COND     S_ONLY_LIGHTMAP
	#define HAS_VCOL_COND    S_HAS_VCOL
	#define HAS_ENV_COND     S_HAS_TEXGEN_ENV
	#define HAS_ALPHA_COND   S_HAS_ALPHAFUNC
	#define HAS_MCOL_COND    S_HAS_MATCOLOR
	#define HAS_BUMP_COND    S_HAS_BUMP
	#define HAS_HMAP_COND    S_HAS_HEIGHT
	#define HAS_DLX_COND     S_HAS_DELUXE
	#define HAS_SUN_COND     S_HAS_SUN
	#define HAS_DSM_COND     S_HAS_DIR_SM
	#define HAS_LOD1_COND    S_HAS_SM_LOD1
	#define HAS_LOD2_COND    S_HAS_SM_LOD2
	#define HAS_MINSH_COND   S_HAS_MIN_SHADOW
	#define HAS_SMBLUR_COND  S_SM_BLUR
	#define HAS_CLIP_COND    S_HAS_CLIP
	#define HAS_SPLITS_COND  S_SHOW_SPLITS
#endif

struct GenericPSInput {
	float4 pos          : QIO_SV_POSITION;
	float2 tc           : TEXCOORD0;
	float2 lc           : TEXCOORD1;
	float4 color        : COLOR0;
	float3 localNormal  : TEXCOORD2;
	float3 worldPos     : TEXCOORD3;
	float3 tbnEyeDir    : TEXCOORD4;
	float3 tangent      : TEXCOORD5;
	float3 binormal     : TEXCOORD6;
	float3 localPos     : TEXCOORD7;
};

GenericPSInput VSMain(QioVSInput3D input) {
	GenericPSInput o;
	float4 localPos = float4(input.position, 1.0);
	o.pos = QioMulMat4(u_mvpCol0, u_mvpCol1, u_mvpCol2, u_mvpCol3, localPos);
	o.worldPos = QioMulMat4(u_entCol0, u_entCol1, u_entCol2, u_entCol3, localPos).xyz;
	o.localPos = input.position;

	float2 rawTC = input.tc;
	if (HAS_ENV_COND) {
		rawTC = QioCalcEnvTexCoord(input.position, input.normal);
	}
	o.tc = QioTransformTexCoord(rawTC);
	o.lc = input.lc;
	o.color = input.color;
	o.localNormal = input.normal;
	o.tangent = input.tangent;
	o.binormal = input.binormal;

	if (HAS_HMAP_COND) {
		float3 dirEye = u_viewOrigin.xyz - input.position;
		o.tbnEyeDir = float3(
			dot(input.tangent, dirEye),
			dot(input.binormal, dirEye),
			dot(input.normal, dirEye));
	} else {
		o.tbnEyeDir = float3(0.0, 0.0, 1.0);
	}
	return o;
}

#if defined(QIO_DYNAMIC_PERM) || S_HAS_DIR_SM
float SampleDirShadowSingle(int lod, float4 sc) {
	if (sc.w <= 0.0) return 1.0;
	float3 proj = sc.xyz / sc.w;
	if (proj.x < 0.0 || proj.x > 1.0 || proj.y < 0.0 || proj.y > 1.0 || proj.z < 0.0 || proj.z > 1.0) {
		return 1.0;
	}
	float bias = 0.0015;
	float d = (lod == 0) ? QIO_SAMPLE_SHADOW(t_shadow0, proj.xy)
		: ((lod == 1) ? QIO_SAMPLE_SHADOW(t_shadow1, proj.xy) : QIO_SAMPLE_SHADOW(t_shadow2, proj.xy));
	return (proj.z - bias <= d) ? 1.0 : 0.0;
}

float SampleDirShadow(int lod, float4 sc, bool doBlur) {
	if (!doBlur) {
		return SampleDirShadowSingle(lod, sc);
	}
	static const float2 poissonDisk[4] = {
		float2(-0.94201624, -0.39906216),
		float2( 0.94558609, -0.76890725),
		float2(-0.09418410, -0.92938870),
		float2( 0.34495938,  0.29387760)
	};
	float s = 0.0;
	[unroll]
	for (int i = 0; i < 4; i++) {
		float4 c = sc + float4(poissonDisk[i].x / 700.0 * sc.w, poissonDisk[i].y / 700.0 * sc.w, 0.0, 0.0);
		s += SampleDirShadowSingle(lod, c);
	}
	return s * 0.25;
}

bool InsideAABB(float3 p, float3 mins, float3 maxs) {
	return (p.x > mins.x && p.y > mins.y && p.z > mins.z &&
	        p.x < maxs.x && p.y < maxs.y && p.z < maxs.z);
}
#endif

float4 PSMain(GenericPSInput input) : QIO_SV_TARGET {
	if (HAS_CLIP_COND) {
		QioApplyClipPlane(input.worldPos);
	}

	if (ONLY_LM_COND) {
		float4 lmOnly = QIO_SAMPLE_2D(t_colorMap, input.lc);
		if (HAS_MCOL_COND) {
			lmOnly *= u_materialColor;
		}
		return lmOnly;
	}

	float2 texCoord = input.tc;
#if defined(QIO_DYNAMIC_PERM) || S_HAS_HEIGHT
	if (HAS_HMAP_COND) {
		float3 eyeDir = normalize(input.tbnEyeDir);
		if (QIO_RELIEF_ENABLED) {
			texCoord = QioReliefRayCast(texCoord, eyeDir, false);
		} else {
			float4 ofs = QIO_SAMPLE_2D(t_heightMap, texCoord) * 0.05 - 0.02;
			texCoord = ofs.xy * eyeDir.xy + texCoord;
		}
	}
#endif

	float4 baseCol = QIO_SAMPLE_2D(t_colorMap, texCoord);
	if (HAS_ALPHA_COND) {
		QioApplyAlphaTest(baseCol.a);
	}

	if (HAS_BUMP_COND && HAS_DLX_COND && HAS_LM_COND) {
		float3 deluxeDir = (QIO_SAMPLE_LM(t_deluxeMap, input.lc).xyz - 0.5) * -2.0;
		float3 bumpN = (QIO_SAMPLE_2D(t_bumpMap, texCoord).xyz - 0.5) * 2.0;
		float3 worldN = -(input.tangent * bumpN.x + input.binormal * bumpN.y + input.localNormal * bumpN.z);
		float angleFactor = dot(normalize(worldN), normalize(deluxeDir));
		if (angleFactor <= 0.0) {
			return float4(0.0, 0.0, 0.0, 0.0);
		}
		float4 lit = baseCol * QIO_SAMPLE_LM(t_lightMap, input.lc) * angleFactor;
		if (HAS_MCOL_COND) lit *= u_materialColor;
		return lit;
	}

	float4 finalCol = baseCol;
	if (HAS_LM_COND) {
		finalCol *= QIO_SAMPLE_LM(t_lightMap, input.lc);
	}
	if (HAS_VCOL_COND) {
		finalCol *= input.color;
	}
	if (HAS_MCOL_COND) {
		finalCol *= u_materialColor;
	}

	if (HAS_SUN_COND) {
		float angleFactor = dot(normalize(input.localNormal), normalize(u_sunDirection.xyz));
		if (angleFactor < 0.0) {
			if (HAS_MINSH_COND) {
				return finalCol * u_sunDirection.w;
			}
			return float4(0.0, 0.0, 0.0, 0.0);
		}
		finalCol.rgb *= angleFactor;

#if defined(QIO_DYNAMIC_PERM) || S_HAS_DIR_SM
		if (HAS_DSM_COND) {
			int splitIdx = 0;
			if (HAS_LOD1_COND) {
				if (InsideAABB(input.worldPos, u_shadowLod0Mins.xyz, u_shadowLod0Maxs.xyz)) {
					splitIdx = 0;
				} else if (HAS_LOD2_COND && !InsideAABB(input.worldPos, u_shadowLod1Mins.xyz, u_shadowLod1Maxs.xyz)) {
					splitIdx = 2;
				} else {
					splitIdx = 1;
				}
			}
			float4 lp = float4(input.localPos, 1.0);
			float4 sc;
			if (splitIdx == 0) {
				sc = QioMulMat4(u_shadow0Col0, u_shadow0Col1, u_shadow0Col2, u_shadow0Col3, lp);
			} else if (splitIdx == 1) {
				sc = QioMulMat4(u_shadow1Col0, u_shadow1Col1, u_shadow1Col2, u_shadow1Col3, lp);
			} else {
				sc = QioMulMat4(u_shadow2Col0, u_shadow2Col1, u_shadow2Col2, u_shadow2Col3, lp);
			}
			float shadow = SampleDirShadow(splitIdx, sc, HAS_SMBLUR_COND != 0);
			if (HAS_MINSH_COND && shadow < u_sunDirection.w) {
				shadow = u_sunDirection.w;
			}
			finalCol.rgb *= shadow;
			if (HAS_SPLITS_COND) {
				if (splitIdx == 0) finalCol.rgb *= float3(1.0, 0.2, 0.2);
				else if (splitIdx == 1) finalCol.rgb *= float3(0.2, 1.0, 0.2);
				else finalCol.rgb *= float3(0.2, 0.2, 1.0);
			}
		}
#endif
	}

	return finalCol;
}
