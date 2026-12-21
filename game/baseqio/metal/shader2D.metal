// metal/shader2D.metal - unified 2D UI/HUD/font and screen blur/bloom post-process shader for Apple Metal
#include "qioCommon.metal"

struct FSInput2D {
	float4 pos [[position]];
	float2 tc;
};

constant float kBlurWeights1D[8] = {
	0.15957691f,
	0.14730806f,
	0.11587662f,
	0.07767442f,
	0.04436833f,
	0.02159639f,
	0.00895781f,
	0.00442991f
};

vertex FSInput2D VSMain(
	QioVSInput2D input [[stage_in]],
	constant QioUniforms &u [[buffer(1)]])
{
	FSInput2D o;
	float4 lp = float4(input.position.xy, 0.0f, 1.0f);
	o.pos = QioMulMat4(u.u_mvpCol0, u.u_mvpCol1, u.u_mvpCol2, u.u_mvpCol3, lp);
	o.tc = QioTransformTexCoord(u, input.tc);
	return o;
}

static inline float4 SampleGaussianBlur1D(
	texture2d<float> t_colorMap,
	sampler s_colorSampler,
	float2 uv,
	float2 stepDir)
{
	float4 acc = t_colorMap.sample(s_colorSampler, uv) * kBlurWeights1D[0];
	for (int i = 1; i <= 7; i++) {
		float2 ofs = stepDir * float(i);
		acc += t_colorMap.sample(s_colorSampler, uv + ofs) * kBlurWeights1D[i];
		acc += t_colorMap.sample(s_colorSampler, uv - ofs) * kBlurWeights1D[i];
	}
	return acc;
}

fragment float4 FSMain(
	FSInput2D input [[stage_in]],
	constant QioUniforms &u [[buffer(1)]],
	texture2d<float> t_colorMap [[texture(0)]],
	texture2d<float> t_lightMap [[texture(1)]],
	sampler s_colorSampler [[sampler(0)]])
{
	uint postMode = u.u_permFlags.w;
	if (postMode == 1u) {
		float stepX = 0.002f * max(u.u_alphaClipParams.z, 0.01f);
		return SampleGaussianBlur1D(t_colorMap, s_colorSampler, input.tc, float2(stepX, 0.0f));
	}
	if (postMode == 2u) {
		float stepY = 0.002f * max(u.u_alphaClipParams.z, 0.01f);
		return SampleGaussianBlur1D(t_colorMap, s_colorSampler, input.tc, float2(0.0f, stepY));
	}
	if (postMode == 3u) {
		float4 color = t_colorMap.sample(s_colorSampler, input.tc);
		float4 quarterCol = t_lightMap.sample(s_colorSampler, input.tc);
		float luminance = dot(float3(0.2125f, 0.7154f, 0.0721f), color.rgb) * 0.25f;
		float avgLum = max(u.u_alphaClipParams.w, 0.05f);
		if (luminance > avgLum) {
			float exposure = 0.5f / avgLum;
			color.rgb = 1.0f - exp2(-color.rgb * exposure) + quarterCol.rgb * 0.25f;
			color.a = 1.0f;
		}
		return color;
	}

	float4 col = t_colorMap.sample(s_colorSampler, input.tc);
	if (QioHasPerm(u, RBPF_HAS_ALPHAFUNC)) {
		QioApplyAlphaTest(u, col.a);
	}
	if (QioHasPerm(u, RBPF_HAS_MATERIAL_COLOR)) {
		col *= u.u_materialColor;
	}
	return col;
}
