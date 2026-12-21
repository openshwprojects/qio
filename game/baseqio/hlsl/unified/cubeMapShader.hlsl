// hlsl/unified/cubeMapShader.hlsl - unified skybox & reflection cubemap shader
#include "qioCommon.hlsl"

#ifdef QIO_DYNAMIC_PERM
	#define HAS_CLIP_COND QIO_PERM(RBPF_HAS_CLIP_PLANE)
	#define HAS_MCOL_COND QIO_PERM(RBPF_HAS_MATERIAL_COLOR)
#else
	#define HAS_CLIP_COND S_HAS_CLIP
	#define HAS_MCOL_COND S_HAS_MATCOLOR
#endif

struct CubePSInput {
	float4 pos         : QIO_SV_POSITION;
	float3 localPos    : TEXCOORD0;
	float3 localNormal : TEXCOORD1;
	float3 worldPos    : TEXCOORD2;
};

CubePSInput VSMain(QioVSInput3D input) {
	CubePSInput o;
	float4 lp = float4(input.position, 1.0);
	o.pos = QioMulMat4(u_mvpCol0, u_mvpCol1, u_mvpCol2, u_mvpCol3, lp);
	o.localPos = input.position;
	o.localNormal = input.normal;
	o.worldPos = QioMulMat4(u_entCol0, u_entCol1, u_entCol2, u_entCol3, lp).xyz;
	return o;
}

float4 PSMain(CubePSInput input) : QIO_SV_TARGET {
	if (HAS_CLIP_COND) {
		QioApplyClipPlane(input.worldPos);
	}
	float3 absViewer = QioMulMat4(u_entCol0, u_entCol1, u_entCol2, u_entCol3, float4(u_viewOrigin.xyz, 1.0)).xyz;
	float3 eyeRay = normalize(input.worldPos - absViewer);

	float3 sampleDir = eyeRay;
	if (QIO_CUBE_MODE != 0) {
		float3 worldNormal = normalize(QioMulMat3(u_entRotCol0, u_entRotCol1, u_entRotCol2, input.localNormal));
		sampleDir = reflect(eyeRay, worldNormal);
	}

	float4 col = QIO_SAMPLE_CUBE(t_cubeMap, sampleDir);
	if (HAS_MCOL_COND) {
		col *= u_materialColor;
	}
	return col;
}
