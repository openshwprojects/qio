// metal/cubeMapShader.metal - unified skybox & reflection cubemap shader for Apple Metal
#include "qioCommon.metal"

struct CubeFSInput {
	float4 pos         [[position]];
	float3 localPos;
	float3 localNormal;
	float3 worldPos;
};

vertex CubeFSInput VSMain(
	QioVSInput3D input [[stage_in]],
	constant QioUniforms &u [[buffer(1)]])
{
	CubeFSInput o;
	float4 lp = float4(input.position, 1.0f);
	o.pos = QioMulMat4(u.u_mvpCol0, u.u_mvpCol1, u.u_mvpCol2, u.u_mvpCol3, lp);
	o.localPos = input.position;
	o.localNormal = input.normal;
	o.worldPos = QioMulMat4(u.u_entCol0, u.u_entCol1, u.u_entCol2, u.u_entCol3, lp).xyz;
	return o;
}

fragment float4 FSMain(
	CubeFSInput input [[stage_in]],
	constant QioUniforms &u [[buffer(1)]],
	texturecube<float> t_cubeMap [[texture(6)]],
	sampler s_clampSampler [[sampler(2)]])
{
	if (QioHasPerm(u, RBPF_HAS_CLIP_PLANE)) {
		QioApplyClipPlane(u, input.worldPos);
	}
	float3 absViewer = QioMulMat4(u.u_entCol0, u.u_entCol1, u.u_entCol2, u.u_entCol3, float4(u.u_viewOrigin.xyz, 1.0f)).xyz;
	float3 eyeRay = normalize(input.worldPos - absViewer);

	float3 sampleDir = eyeRay;
	if (u.u_permFlags.z != 0u) {
		float3 worldNormal = normalize(QioMulMat3(u.u_entRotCol0, u.u_entRotCol1, u.u_entRotCol2, input.localNormal));
		sampleDir = reflect(eyeRay, worldNormal);
	}

	float4 col = t_cubeMap.sample(s_clampSampler, sampleDir);
	if (QioHasPerm(u, RBPF_HAS_MATERIAL_COLOR)) {
		col *= u.u_materialColor;
	}
	return col;
}
