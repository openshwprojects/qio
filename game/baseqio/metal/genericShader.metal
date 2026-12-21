// metal/genericShader.metal - unified 3D material stage shader for Apple Metal
#include "qioCommon.metal"

struct GenericFSInput {
	float4 pos         [[position]];
	float2 tc;
	float2 lc;
	float4 color;
	float3 localNormal;
	float3 worldPos;
	float3 tbnEyeDir;
	float3 tangent;
	float3 binormal;
	float3 localPos;
};

constant float2 kGenericPoissonDisk[4] = {
	float2(-0.94201624f, -0.39906216f),
	float2( 0.94558609f, -0.76890725f),
	float2(-0.09418410f, -0.92938870f),
	float2( 0.34495938f,  0.29387760f)
};

vertex GenericFSInput VSMain(
	QioVSInput3D input [[stage_in]],
	constant QioUniforms &u [[buffer(1)]])
{
	GenericFSInput o;
	float4 localPos = float4(input.position, 1.0f);
	o.pos = QioMulMat4(u.u_mvpCol0, u.u_mvpCol1, u.u_mvpCol2, u.u_mvpCol3, localPos);
	o.worldPos = QioMulMat4(u.u_entCol0, u.u_entCol1, u.u_entCol2, u.u_entCol3, localPos).xyz;
	o.localPos = input.position;

	float2 rawTC = input.tc;
	if (QioHasPerm(u, RBPF_HAS_TEXGEN_ENV)) {
		rawTC = QioCalcEnvTexCoord(u, input.position, input.normal);
	}
	o.tc = QioTransformTexCoord(u, rawTC);
	o.lc = input.lc;
	o.color = input.color;
	o.localNormal = input.normal;
	o.tangent = input.tangent;
	o.binormal = input.binormal;

	if (QioHasPerm(u, RBPF_HAS_HEIGHT_MAP)) {
		float3 dirEye = u.u_viewOrigin.xyz - input.position;
		o.tbnEyeDir = float3(
			dot(input.tangent, dirEye),
			dot(input.binormal, dirEye),
			dot(input.normal, dirEye));
	} else {
		o.tbnEyeDir = float3(0.0f, 0.0f, 1.0f);
	}
	return o;
}

static inline float SampleDirShadowSingle(
	int lod,
	float4 sc,
	texture2d<float> t_shadow0,
	texture2d<float> t_shadow1,
	texture2d<float> t_shadow2,
	sampler s_clampSampler)
{
	if (sc.w <= 0.0f) return 1.0f;
	float3 proj = sc.xyz / sc.w;
	if (proj.x < 0.0f || proj.x > 1.0f || proj.y < 0.0f || proj.y > 1.0f || proj.z < 0.0f || proj.z > 1.0f) {
		return 1.0f;
	}
	float bias = 0.0015f;
	float d = (lod == 0)
		? t_shadow0.sample(s_clampSampler, proj.xy, level(0.0f)).r
		: ((lod == 1)
			? t_shadow1.sample(s_clampSampler, proj.xy, level(0.0f)).r
			: t_shadow2.sample(s_clampSampler, proj.xy, level(0.0f)).r);
	return (proj.z - bias <= d) ? 1.0f : 0.0f;
}

static inline float SampleDirShadow(
	int lod,
	float4 sc,
	bool doBlur,
	texture2d<float> t_shadow0,
	texture2d<float> t_shadow1,
	texture2d<float> t_shadow2,
	sampler s_clampSampler)
{
	if (!doBlur) {
		return SampleDirShadowSingle(lod, sc, t_shadow0, t_shadow1, t_shadow2, s_clampSampler);
	}
	float s = 0.0f;
	for (int i = 0; i < 4; i++) {
		float4 c = sc + float4(kGenericPoissonDisk[i].x / 700.0f * sc.w, kGenericPoissonDisk[i].y / 700.0f * sc.w, 0.0f, 0.0f);
		s += SampleDirShadowSingle(lod, c, t_shadow0, t_shadow1, t_shadow2, s_clampSampler);
	}
	return s * 0.25f;
}

static inline bool InsideAABB(float3 p, float3 mins, float3 maxs) {
	return (p.x > mins.x && p.y > mins.y && p.z > mins.z &&
	        p.x < maxs.x && p.y < maxs.y && p.z < maxs.z);
}

fragment float4 FSMain(
	GenericFSInput input [[stage_in]],
	constant QioUniforms &u [[buffer(1)]],
	texture2d<float> t_colorMap  [[texture(0)]],
	texture2d<float> t_lightMap  [[texture(1)]],
	texture2d<float> t_bumpMap   [[texture(2)]],
	texture2d<float> t_heightMap [[texture(3)]],
	texture2d<float> t_deluxeMap [[texture(4)]],
	texture2d<float> t_shadow0   [[texture(7)]],
	texture2d<float> t_shadow1   [[texture(8)]],
	texture2d<float> t_shadow2   [[texture(9)]],
	sampler s_colorSampler [[sampler(0)]],
	sampler s_lightSampler [[sampler(1)]],
	sampler s_clampSampler [[sampler(2)]])
{
	if (QioHasPerm(u, RBPF_HAS_CLIP_PLANE)) {
		QioApplyClipPlane(u, input.worldPos);
	}

	if (QioHasPerm(u, RBPF_ONLY_LIGHTMAP)) {
		float4 lmOnly = t_colorMap.sample(s_colorSampler, input.lc);
		if (QioHasPerm(u, RBPF_HAS_MATERIAL_COLOR)) {
			lmOnly *= u.u_materialColor;
		}
		return lmOnly;
	}

	float2 texCoord = input.tc;
	if (QioHasPerm(u, RBPF_HAS_HEIGHT_MAP)) {
		float3 eyeDir = normalize(input.tbnEyeDir);
		if (u.u_permFlags.y > 0u) {
			texCoord = QioReliefRayCast(t_heightMap, s_colorSampler, texCoord, eyeDir);
		} else {
			float4 ofs = t_heightMap.sample(s_colorSampler, texCoord) * 0.05f - 0.02f;
			texCoord = ofs.xy * eyeDir.xy + texCoord;
		}
	}

	float4 baseCol = t_colorMap.sample(s_colorSampler, texCoord);
	if (QioHasPerm(u, RBPF_HAS_ALPHAFUNC)) {
		QioApplyAlphaTest(u, baseCol.a);
	}

	if (QioHasPerm(u, RBPF_HAS_BUMP_MAP) && QioHasPerm(u, RBPF_HAS_DELUXEMAP) && QioHasPerm(u, RBPF_HAS_LIGHTMAP)) {
		float3 deluxeDir = (t_deluxeMap.sample(s_lightSampler, input.lc).xyz - 0.5f) * -2.0f;
		float3 bumpN = (t_bumpMap.sample(s_colorSampler, texCoord).xyz - 0.5f) * 2.0f;
		float3 worldN = -(input.tangent * bumpN.x + input.binormal * bumpN.y + input.localNormal * bumpN.z);
		float angleFactor = dot(normalize(worldN), normalize(deluxeDir));
		if (angleFactor <= 0.0f) {
			return float4(0.0f, 0.0f, 0.0f, 0.0f);
		}
		float4 lit = baseCol * t_lightMap.sample(s_lightSampler, input.lc) * angleFactor;
		if (QioHasPerm(u, RBPF_HAS_MATERIAL_COLOR)) {
			lit *= u.u_materialColor;
		}
		return lit;
	}

	float4 finalCol = baseCol;
	if (QioHasPerm(u, RBPF_HAS_LIGHTMAP)) {
		finalCol *= t_lightMap.sample(s_lightSampler, input.lc);
	}
	if (QioHasPerm(u, RBPF_HAS_VERTEX_COLORS)) {
		finalCol *= input.color;
	}
	if (QioHasPerm(u, RBPF_HAS_MATERIAL_COLOR)) {
		finalCol *= u.u_materialColor;
	}

	if (QioHasPerm(u, RBPF_HAS_SUNLIGHT)) {
		float angleFactor = dot(normalize(input.localNormal), normalize(u.u_sunDirection.xyz));
		if (angleFactor < 0.0f) {
			if (QioHasPerm(u, RBPF_HAS_MIN_SHADOW)) {
				return finalCol * u.u_sunDirection.w;
			}
			return float4(0.0f, 0.0f, 0.0f, 0.0f);
		}
		finalCol.rgb *= angleFactor;

		if (QioHasPerm(u, RBPF_HAS_DIR_SHADOW_MAP)) {
			int splitIdx = 0;
			if (QioHasPerm(u, RBPF_HAS_SHADOW_LOD1)) {
				if (InsideAABB(input.worldPos, u.u_shadowLod0Mins.xyz, u.u_shadowLod0Maxs.xyz)) {
					splitIdx = 0;
				} else if (QioHasPerm(u, RBPF_HAS_SHADOW_LOD2) && !InsideAABB(input.worldPos, u.u_shadowLod1Mins.xyz, u.u_shadowLod1Maxs.xyz)) {
					splitIdx = 2;
				} else {
					splitIdx = 1;
				}
			}
			float4 lp = float4(input.localPos, 1.0f);
			float4 sc;
			if (splitIdx == 0) {
				sc = QioMulMat4(u.u_shadow0Col0, u.u_shadow0Col1, u.u_shadow0Col2, u.u_shadow0Col3, lp);
			} else if (splitIdx == 1) {
				sc = QioMulMat4(u.u_shadow1Col0, u.u_shadow1Col1, u.u_shadow1Col2, u.u_shadow1Col3, lp);
			} else {
				sc = QioMulMat4(u.u_shadow2Col0, u.u_shadow2Col1, u.u_shadow2Col2, u.u_shadow2Col3, lp);
			}
			float shadow = SampleDirShadow(
				splitIdx, sc, QioHasPerm(u, RBPF_ENABLE_SHADOW_BLUR),
				t_shadow0, t_shadow1, t_shadow2, s_clampSampler);
			if (QioHasPerm(u, RBPF_HAS_MIN_SHADOW) && shadow < u.u_sunDirection.w) {
				shadow = u.u_sunDirection.w;
			}
			finalCol.rgb *= shadow;
			if (QioHasPerm(u, RBPF_SHOW_SPLITS)) {
				if (splitIdx == 0) finalCol.rgb *= float3(1.0f, 0.2f, 0.2f);
				else if (splitIdx == 1) finalCol.rgb *= float3(0.2f, 1.0f, 0.2f);
				else finalCol.rgb *= float3(0.2f, 0.2f, 1.0f);
			}
		}
	}

	return finalCol;
}
