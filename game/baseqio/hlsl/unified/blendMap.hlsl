// hlsl/unified/blendMap.hlsl - unified 4-channel terrain splatting shader
#include "qioCommon.hlsl"

#ifdef QIO_DYNAMIC_PERM
	#define HAS_BLENDBOX_COND QIO_PERM(RBPF_HAS_BLEND_BOX)
	#define HAS_CLIP_COND     QIO_PERM(RBPF_HAS_CLIP_PLANE)
#else
	#define HAS_BLENDBOX_COND S_HAS_BLENDBOX
	#define HAS_CLIP_COND     S_HAS_CLIP
#endif

struct BlendPSInput {
	float4 pos      : QIO_SV_POSITION;
	float2 tc       : TEXCOORD0;
	float3 localPos : TEXCOORD1;
	float3 worldPos : TEXCOORD2;
};

BlendPSInput VSMain(QioVSInput3D input) {
	BlendPSInput o;
	float4 lp = float4(input.position, 1.0);
	o.pos = QioMulMat4(u_mvpCol0, u_mvpCol1, u_mvpCol2, u_mvpCol3, lp);
	o.tc = QioTransformTexCoord(input.tc);
	o.localPos = input.position;
	o.worldPos = QioMulMat4(u_entCol0, u_entCol1, u_entCol2, u_entCol3, lp).xyz;
	return o;
}

float4 PSMain(BlendPSInput input) : QIO_SV_TARGET {
	if (HAS_CLIP_COND) {
		QioApplyClipPlane(input.worldPos);
	}
	float4 r = QIO_SAMPLE_2D(t_lightMap, input.tc);
	float4 g = QIO_SAMPLE_2D(t_bumpMap, input.tc);
	float4 b = QIO_SAMPLE_2D(t_heightMap, input.tc);

	float2 blendUV = input.tc;
	if (HAS_BLENDBOX_COND) {
		float3 size = max(u_blendBoxMaxs.xyz - u_blendBoxMins.xyz, float3(0.001, 0.001, 0.001));
		float3 local = input.localPos - u_blendBoxMins.xyz;
		blendUV = float2(local.x / size.x, local.y / size.y);
		if (blendUV.x < 0.0 || blendUV.y < 0.0 || blendUV.x > 1.0 || blendUV.y > 1.0) {
			discard;
		}
	}
	float4 blend = QIO_SAMPLE_2D(t_colorMap, blendUV);
	return blend.x * r + blend.y * g + blend.z * b;
}
