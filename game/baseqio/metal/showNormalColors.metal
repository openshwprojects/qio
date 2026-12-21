// metal/showNormalColors.metal - debug surface normal visualization shader for Apple Metal
#include "qioCommon.metal"

struct NormalFSInput {
	float4 pos    [[position]];
	float3 normal;
};

vertex NormalFSInput VSMain(
	QioVSInput3D input [[stage_in]],
	constant QioUniforms &u [[buffer(1)]])
{
	NormalFSInput o;
	o.pos = QioMulMat4(u.u_mvpCol0, u.u_mvpCol1, u.u_mvpCol2, u.u_mvpCol3, float4(input.position, 1.0f));
	o.normal = input.normal;
	return o;
}

fragment float4 FSMain(
	NormalFSInput input [[stage_in]],
	constant QioUniforms &u [[buffer(1)]])
{
	(void)u;
	float3 n = normalize(input.normal) * 0.5f + 0.5f;
	return float4(n, 1.0f);
}
