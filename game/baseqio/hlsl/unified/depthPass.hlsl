// hlsl/unified/depthPass.hlsl - unified depth pre-pass and shadow-map depth shader
#include "qioCommon.hlsl"

#ifdef QIO_DYNAMIC_PERM
	#define HAS_ALPHA_COND QIO_PERM(RBPF_HAS_ALPHAFUNC)
	#define HAS_CLIP_COND  QIO_PERM(RBPF_HAS_CLIP_PLANE)
#else
	#define HAS_ALPHA_COND S_HAS_ALPHAFUNC
	#define HAS_CLIP_COND  S_HAS_CLIP
#endif

struct DepthPSInput {
	float4 pos      : QIO_SV_POSITION;
	float2 tc       : TEXCOORD0;
	float3 worldPos : TEXCOORD1;
	float2 depthZW  : TEXCOORD2;
};

DepthPSInput VSMain(QioVSInput3D input) {
	DepthPSInput o;
	float4 lp = float4(input.position, 1.0);
	o.pos = QioMulMat4(u_mvpCol0, u_mvpCol1, u_mvpCol2, u_mvpCol3, lp);
#if defined(HAS_ALPHAFUNC) || defined(QIO_DYNAMIC_PERM)
	o.tc = input.tc;
#else
	o.tc = float2(0.0, 0.0);
#endif
	o.worldPos = QioMulMat4(u_entCol0, u_entCol1, u_entCol2, u_entCol3, lp).xyz;
	o.depthZW = o.pos.zw;
	return o;
}

float4 PSMain(DepthPSInput input) : QIO_SV_TARGET {
	if (HAS_CLIP_COND) {
		QioApplyClipPlane(input.worldPos);
	}
	if (HAS_ALPHA_COND) {
		float4 c = QIO_SAMPLE_2D(t_colorMap, input.tc);
		QioApplyAlphaTest(c.a);
	}
	float d = (input.depthZW.y != 0.0) ? (input.depthZW.x / input.depthZW.y) : 0.0;
	// For mirror non-mirror black-masking when color writes are enabled, u_materialColor is (0,0,0,0);
	// for DX9 color-channel shadow depth targets, storing d in R (when u_materialColor.a < 0) or materialColor otherwise:
	return float4(d, d, d, 1.0) * u_materialColor.a + u_materialColor * (1.0 - u_materialColor.a);
}
