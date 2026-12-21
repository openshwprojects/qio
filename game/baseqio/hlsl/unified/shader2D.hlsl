// hlsl/unified/shader2D.hlsl - unified 2D UI/HUD/font and screen blur/bloom post-process shader
#include "qioCommon.hlsl"

#ifdef QIO_DYNAMIC_PERM
	#define HAS_ALPHA_COND QIO_PERM(RBPF_HAS_ALPHAFUNC)
	#define HAS_MCOL_COND  QIO_PERM(RBPF_HAS_MATERIAL_COLOR)
#else
	#define HAS_ALPHA_COND S_HAS_ALPHAFUNC
	#define HAS_MCOL_COND  S_HAS_MATCOLOR
#endif

struct PSInput2D {
	float4 pos : QIO_SV_POSITION;
	float2 tc  : TEXCOORD0;
};

PSInput2D VSMain(QioVSInput2D input) {
	PSInput2D o;
	float4 lp = float4(input.position.xy, 0.0, 1.0);
	o.pos = QioMulMat4(u_mvpCol0, u_mvpCol1, u_mvpCol2, u_mvpCol3, lp);
	o.tc = QioTransformTexCoord(input.tc);
	return o;
}

float4 SampleGaussianBlur1D(float2 uv, float2 stepDir) {
	static const float weights[8] = {
		0.15957691,
		0.14730806,
		0.11587662,
		0.07767442,
		0.04436833,
		0.02159639,
		0.00895781,
		0.00442991
	};
	float4 acc = QIO_SAMPLE_2D(t_colorMap, uv) * weights[0];
	[unroll]
	for (int i = 1; i <= 7; i++) {
		float2 ofs = stepDir * (float)i;
		acc += QIO_SAMPLE_2D(t_colorMap, uv + ofs) * weights[i];
		acc += QIO_SAMPLE_2D(t_colorMap, uv - ofs) * weights[i];
	}
	return acc;
}

float4 PSMain(PSInput2D input) : QIO_SV_TARGET {
	int postMode = (int)QIO_POST_MODE;
	if (postMode == 1) {
		// Horizontal Gaussian blur
		float stepX = (0.002 * max(u_alphaClipParams.z, 0.01));
		return SampleGaussianBlur1D(input.tc, float2(stepX, 0.0));
	}
	if (postMode == 2) {
		// Vertical Gaussian blur
		float stepY = (0.002 * max(u_alphaClipParams.z, 0.01));
		return SampleGaussianBlur1D(input.tc, float2(0.0, stepY));
	}
	if (postMode == 3) {
		// Bloom tone-map pass matching game/baseqio/glsl/bloom.frag
		float4 color = QIO_SAMPLE_2D(t_colorMap, input.tc);
		float4 quarterCol = QIO_SAMPLE_2D(t_lightMap, input.tc);
		float luminance = dot(float3(0.2125, 0.7154, 0.0721), color.rgb) * 0.25;
		float avgLum = max(u_alphaClipParams.w, 0.05);
		if (luminance > avgLum) {
			float exposure = (0.5 / avgLum);
			color.rgb = 1.0 - exp2(-color.rgb * exposure) + quarterCol.rgb * 0.25;
			color.a = 1.0;
		}
		return color;
	}

	float4 col = QIO_SAMPLE_2D(t_colorMap, input.tc);
	if (HAS_ALPHA_COND) {
		QioApplyAlphaTest(col.a);
	}
	if (HAS_MCOL_COND) {
		col *= u_materialColor;
	}
	return col;
}
