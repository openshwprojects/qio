// hlsl/unified/showNormalColors.hlsl - debug surface normal visualization shader
#include "qioCommon.hlsl"

struct NormalPSInput {
	float4 pos    : QIO_SV_POSITION;
	float3 normal : TEXCOORD0;
};

NormalPSInput VSMain(QioVSInput3D input) {
	NormalPSInput o;
	o.pos = QioMulMat4(u_mvpCol0, u_mvpCol1, u_mvpCol2, u_mvpCol3, float4(input.position, 1.0));
	o.normal = input.normal;
	return o;
}

float4 PSMain(NormalPSInput input) : QIO_SV_TARGET {
	float3 n = normalize(input.normal) * 0.5 + 0.5;
	return float4(n, 1.0);
}
