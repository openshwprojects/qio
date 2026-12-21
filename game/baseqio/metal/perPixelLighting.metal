// metal/perPixelLighting.metal - unified dynamic point & spot lighting shader for Apple Metal
#include "qioCommon.metal"

struct LightFSInput {
	float4 pos         [[position]];
	float2 tc;
	float3 localPos;
	float3 localNormal;
	float3 worldPos;
	float3 tbnEyeDir;
	float3 tangent;
	float3 binormal;
};

constant float3 kPointCubeNormals[6] = {
	float3( 1.0f,  0.0f,  0.0f),
	float3(-1.0f,  0.0f,  0.0f),
	float3( 0.0f, -1.0f,  0.0f),
	float3( 0.0f,  1.0f,  0.0f),
	float3( 0.0f,  0.0f, -1.0f),
	float3( 0.0f,  0.0f,  1.0f)
};

vertex LightFSInput VSMain(
	QioVSInput3D input [[stage_in]],
	constant QioUniforms &u [[buffer(1)]])
{
	LightFSInput o;
	float4 lp = float4(input.position, 1.0f);
	o.pos = QioMulMat4(u.u_mvpCol0, u.u_mvpCol1, u.u_mvpCol2, u.u_mvpCol3, lp);
	o.worldPos = QioMulMat4(u.u_entCol0, u.u_entCol1, u.u_entCol2, u.u_entCol3, lp).xyz;
	o.tc = QioTransformTexCoord(u, input.tc);
	o.localPos = input.position;
	o.localNormal = input.normal;
	o.tangent = input.tangent;
	o.binormal = input.binormal;

	float3 dirEye = u.u_viewOrigin.xyz - input.position;
	o.tbnEyeDir = float3(
		dot(input.tangent, dirEye),
		dot(input.binormal, dirEye),
		dot(input.normal, dirEye));
	return o;
}

static inline int SelectCubeSide(float3 v) {
	float minDot = 0.0f;
	int best = 0;
	for (int i = 0; i < 6; i++) {
		float d = dot(kPointCubeNormals[i], v);
		if (d < minDot) {
			minDot = d;
			best = i;
		}
	}
	return best;
}

static inline float SampleShadowTexBySide(
	int side,
	float2 uv,
	texture2d<float> t_shadow0,
	texture2d<float> t_shadow1,
	texture2d<float> t_shadow2,
	texture2d<float> t_shadow3,
	texture2d<float> t_shadow4,
	texture2d<float> t_shadow5,
	sampler s_clampSampler)
{
	if (side == 0) return t_shadow0.sample(s_clampSampler, uv, level(0.0f)).r;
	if (side == 1) return t_shadow1.sample(s_clampSampler, uv, level(0.0f)).r;
	if (side == 2) return t_shadow2.sample(s_clampSampler, uv, level(0.0f)).r;
	if (side == 3) return t_shadow3.sample(s_clampSampler, uv, level(0.0f)).r;
	if (side == 4) return t_shadow4.sample(s_clampSampler, uv, level(0.0f)).r;
	return t_shadow5.sample(s_clampSampler, uv, level(0.0f)).r;
}

static inline float SampleLightShadowSide(
	constant QioUniforms &u,
	int side,
	float4 sc,
	bool doBlur,
	texture2d<float> t_shadow0,
	texture2d<float> t_shadow1,
	texture2d<float> t_shadow2,
	texture2d<float> t_shadow3,
	texture2d<float> t_shadow4,
	texture2d<float> t_shadow5,
	sampler s_clampSampler)
{
	if (sc.w <= 0.0f) return 1.0f;
	float bias = 0.002f;
	if (!doBlur) {
		float3 proj = sc.xyz / sc.w;
		if (proj.x < 0.0f || proj.x > 1.0f || proj.y < 0.0f || proj.y > 1.0f) return 1.0f;
		float d = SampleShadowTexBySide(side, proj.xy, t_shadow0, t_shadow1, t_shadow2, t_shadow3, t_shadow4, t_shadow5, s_clampSampler);
		return (proj.z - bias <= d) ? 1.0f : 0.0f;
	}
	float invSize = 1.0f / max(u.u_sunColor.w, 64.0f);
	float sum = 0.0f;
	for (int iy = -1; iy <= 1; iy++) {
		for (int ix = -1; ix <= 1; ix++) {
			float3 proj = (sc.xyz + float3(float(ix) * invSize * sc.w, float(iy) * invSize * sc.w, 0.0f)) / sc.w;
			float d = SampleShadowTexBySide(side, proj.xy, t_shadow0, t_shadow1, t_shadow2, t_shadow3, t_shadow4, t_shadow5, s_clampSampler);
			sum += (proj.z - bias <= d) ? 1.0f : 0.0f;
		}
	}
	return sum / 9.0f;
}

fragment float4 FSMain(
	LightFSInput input [[stage_in]],
	constant QioUniforms &u [[buffer(1)]],
	texture2d<float> t_colorMap    [[texture(0)]],
	texture2d<float> t_bumpMap     [[texture(2)]],
	texture2d<float> t_heightMap   [[texture(3)]],
	texture2d<float> t_specularMap [[texture(5)]],
	texture2d<float> t_shadow0     [[texture(7)]],
	texture2d<float> t_shadow1     [[texture(8)]],
	texture2d<float> t_shadow2     [[texture(9)]],
	texture2d<float> t_shadow3     [[texture(10)]],
	texture2d<float> t_shadow4     [[texture(11)]],
	texture2d<float> t_shadow5     [[texture(12)]],
	sampler s_colorSampler [[sampler(0)]],
	sampler s_clampSampler [[sampler(2)]])
{
	if (QioHasPerm(u, RBPF_HAS_CLIP_PLANE)) {
		QioApplyClipPlane(u, input.worldPos);
	}

	bool hasHMap = QioHasPerm(u, RBPF_HAS_HEIGHT_MAP);
	bool hasBumpH = QioHasPerm(u, RBPF_HAS_BUMP_HEIGHT_MAP);
	float2 texCoord = input.tc;
	if (hasHMap || hasBumpH) {
		float3 eyeDir = normalize(input.tbnEyeDir);
		if (u.u_permFlags.y > 0u) {
			texCoord = hasBumpH
				? QioReliefRayCast(t_bumpMap, s_colorSampler, texCoord, eyeDir)
				: QioReliefRayCast(t_heightMap, s_colorSampler, texCoord, eyeDir);
		} else {
			float4 ofs = (hasBumpH ? t_bumpMap.sample(s_colorSampler, texCoord) : t_heightMap.sample(s_colorSampler, texCoord)) * 0.05f - 0.02f;
			texCoord = ofs.xy * eyeDir.xy + texCoord;
		}
	}

	float3 lightToVert = u.u_lightOriginRadius.xyz - input.localPos;
	float dist = length(lightToVert);
	float radius = u.u_lightOriginRadius.w;
	if (dist > radius || radius <= 0.0f) {
		return float4(0.0f, 0.0f, 0.0f, 0.0f);
	}
	float3 lightDir = lightToVert / max(dist, 0.0001f);

	if (QioHasPerm(u, RBPF_IS_SPOTLIGHT)) {
		float spotDot = dot(lightDir, u.u_lightDirSpotCos.xyz);
		if (-spotDot < u.u_lightDirSpotCos.w) {
			return float4(0.0f, 0.0f, 0.0f, 0.0f);
		}
	}

	float3 useNormal = normalize(input.localNormal);
	if (QioHasPerm(u, RBPF_HAS_BUMP_MAP)) {
		float3 bumpN = (t_bumpMap.sample(s_colorSampler, texCoord).xyz - 0.5f) * 2.0f;
		useNormal = normalize(input.tangent * bumpN.x + input.binormal * bumpN.y + input.localNormal * bumpN.z);
	}

	float angleFactor = dot(useNormal, lightDir);
	if (QioHasPerm(u, RBPF_IS_TWO_SIDED)) {
		angleFactor = abs(angleFactor);
	}
	if (angleFactor <= 0.0f) {
		return float4(0.0f, 0.0f, 0.0f, 0.0f);
	}
	if (QioHasPerm(u, RBPF_IGNORE_ANGLE_FACTOR)) angleFactor = 1.0f;

	float distanceFactor = 1.0f - (dist / radius);
	if (QioHasPerm(u, RBPF_IGNORE_DIST_FACTOR)) distanceFactor = 1.0f;

	bool hasSpotSM = QioHasPerm(u, RBPF_SPOT_SHADOW_MAP);
	bool hasPointSM = QioHasPerm(u, RBPF_POINT_SHADOW_MAP);
	bool doBlur = QioHasPerm(u, RBPF_ENABLE_SHADOW_BLUR);
	float shadow = 1.0f;
	if (hasSpotSM) {
		float4 sc = QioMulMat4(u.u_shadow0Col0, u.u_shadow0Col1, u.u_shadow0Col2, u.u_shadow0Col3, float4(input.localPos, 1.0f));
		shadow = SampleLightShadowSide(u, 0, sc, doBlur, t_shadow0, t_shadow1, t_shadow2, t_shadow3, t_shadow4, t_shadow5, s_clampSampler);
	} else if (hasPointSM) {
		float3 lightWorld = QioMulMat4(u.u_entCol0, u.u_entCol1, u.u_entCol2, u.u_entCol3, float4(u.u_lightOriginRadius.xyz, 1.0f)).xyz;
		int side = SelectCubeSide(lightWorld - input.worldPos);
		float4 lp = float4(input.localPos, 1.0f);
		float4 sc;
		if (side == 0) sc = QioMulMat4(u.u_shadow0Col0, u.u_shadow0Col1, u.u_shadow0Col2, u.u_shadow0Col3, lp);
		else if (side == 1) sc = QioMulMat4(u.u_shadow1Col0, u.u_shadow1Col1, u.u_shadow1Col2, u.u_shadow1Col3, lp);
		else if (side == 2) sc = QioMulMat4(u.u_shadow2Col0, u.u_shadow2Col1, u.u_shadow2Col2, u.u_shadow2Col3, lp);
		else if (side == 3) sc = QioMulMat4(u.u_shadow3Col0, u.u_shadow3Col1, u.u_shadow3Col2, u.u_shadow3Col3, lp);
		else if (side == 4) sc = QioMulMat4(u.u_shadow4Col0, u.u_shadow4Col1, u.u_shadow4Col2, u.u_shadow4Col3, lp);
		else sc = QioMulMat4(u.u_shadow5Col0, u.u_shadow5Col1, u.u_shadow5Col2, u.u_shadow5Col3, lp);
		shadow = SampleLightShadowSide(u, side, sc, doBlur, t_shadow0, t_shadow1, t_shadow2, t_shadow3, t_shadow4, t_shadow5, s_clampSampler);
	}

	float4 texColor = t_colorMap.sample(s_colorSampler, texCoord);
	if (QioHasPerm(u, RBPF_HAS_ALPHAFUNC)) {
		QioApplyAlphaTest(u, texColor.a);
	}

	float4 finalCol;
	if (QioHasPerm(u, RBPF_HAS_SPECULAR_MAP)) {
		float3 viewVec = normalize(u.u_viewOrigin.xyz - input.localPos);
		float3 reflVec = normalize(-reflect(lightDir, useNormal));
		float shininess = u.u_lightColorShininess.w;
		float4 specSample = t_specularMap.sample(s_colorSampler, texCoord);
		float4 specFinal = (shininess > 0.0f)
			? (specSample * pow(max(0.0f, dot(reflVec, viewVec)), shininess))
			: float4(0.0f, 0.0f, 0.0f, 0.0f);
		finalCol = (texColor + specFinal) * (angleFactor * distanceFactor * shadow);
	} else {
		finalCol = texColor * (angleFactor * distanceFactor * shadow);
	}

	if (QioHasPerm(u, RBPF_HAS_LIGHT_COLOR)) {
		finalCol.rgb *= u.u_lightColorShininess.xyz;
	}
	if (QioHasPerm(u, RBPF_SHOW_SPOT_SHADOWS) && hasSpotSM && shadow < 0.5f) {
		finalCol += float4(1.0f, 0.0f, 0.0f, 1.0f);
	}
	if (QioHasPerm(u, RBPF_SHOW_POINT_SHADOWS) && hasPointSM && shadow < 0.5f) {
		finalCol += float4(0.0f, 1.0f, 0.0f, 1.0f);
	}
	return finalCol;
}
