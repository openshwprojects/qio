// metal/blendMap.metal - unified 4-channel terrain splatting shader for Apple Metal
#include "qioCommon.metal"

struct BlendFSInput {
	float4 pos      [[position]];
	float2 tc;
	float3 localPos;
	float3 worldPos;
};

vertex BlendFSInput VSMain(
	QioVSInput3D input [[stage_in]],
	constant QioUniforms &u [[buffer(1)]])
{
	BlendFSInput o;
	float4 lp = float4(input.position, 1.0f);
	o.pos = QioMulMat4(u.u_mvpCol0, u.u_mvpCol1, u.u_mvpCol2, u.u_mvpCol3, lp);
	o.tc = QioTransformTexCoord(u, input.tc);
	o.localPos = input.position;
	o.worldPos = QioMulMat4(u.u_entCol0, u.u_entCol1, u.u_entCol2, u.u_entCol3, lp).xyz;
	return o;
}

fragment float4 FSMain(
	BlendFSInput input [[stage_in]],
	constant QioUniforms &u [[buffer(1)]],
	texture2d<float> t_colorMap  [[texture(0)]],
	texture2d<float> t_lightMap  [[texture(1)]],
	texture2d<float> t_bumpMap   [[texture(2)]],
	texture2d<float> t_heightMap [[texture(3)]],
	sampler s_colorSampler [[sampler(0)]])
{
	if (QioHasPerm(u, RBPF_HAS_CLIP_PLANE)) {
		QioApplyClipPlane(u, input.worldPos);
	}
	float4 r = t_lightMap.sample(s_colorSampler, input.tc);
	float4 g = t_bumpMap.sample(s_colorSampler, input.tc);
	float4 b = t_heightMap.sample(s_colorSampler, input.tc);

	float2 blendUV = input.tc;
	if (QioHasPerm(u, RBPF_HAS_BLEND_BOX)) {
		float3 size = max(u.u_blendBoxMaxs.xyz - u.u_blendBoxMins.xyz, float3(0.001f, 0.001f, 0.001f));
		float3 local = input.localPos - u.u_blendBoxMins.xyz;
		blendUV = float2(local.x / size.x, local.y / size.y);
		if (blendUV.x < 0.0f || blendUV.y < 0.0f || blendUV.x > 1.0f || blendUV.y > 1.0f) {
			discard_fragment();
		}
	}
	float4 blend = t_colorMap.sample(s_colorSampler, blendUV);
	return blend.x * r + blend.y * g + blend.z * b;
}
