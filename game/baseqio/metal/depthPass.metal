// metal/depthPass.metal - unified depth pre-pass and shadow-map depth shader for Apple Metal
#include "qioCommon.metal"

struct DepthFSInput {
	float4 pos      [[position]];
	float2 tc;
	float3 worldPos;
	float2 depthZW;
};

vertex DepthFSInput VSMain(
	QioVSInput3D input [[stage_in]],
	constant QioUniforms &u [[buffer(1)]])
{
	DepthFSInput o;
	float4 lp = float4(input.position, 1.0f);
	o.pos = QioMulMat4(u.u_mvpCol0, u.u_mvpCol1, u.u_mvpCol2, u.u_mvpCol3, lp);
	o.tc = input.tc;
	o.worldPos = QioMulMat4(u.u_entCol0, u.u_entCol1, u.u_entCol2, u.u_entCol3, lp).xyz;
	o.depthZW = o.pos.zw;
	return o;
}

fragment float4 FSMain(
	DepthFSInput input [[stage_in]],
	constant QioUniforms &u [[buffer(1)]],
	texture2d<float> t_colorMap [[texture(0)]],
	sampler s_colorSampler [[sampler(0)]])
{
	if (QioHasPerm(u, RBPF_HAS_CLIP_PLANE)) {
		QioApplyClipPlane(u, input.worldPos);
	}
	if (QioHasPerm(u, RBPF_HAS_ALPHAFUNC)) {
		float4 c = t_colorMap.sample(s_colorSampler, input.tc);
		QioApplyAlphaTest(u, c.a);
	}
	float d = (input.depthZW.y != 0.0f) ? (input.depthZW.x / input.depthZW.y) : 0.0f;
	return float4(d, d, d, 1.0f) * u.u_materialColor.a + u.u_materialColor * (1.0f - u.u_materialColor.a);
}
