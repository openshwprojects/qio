/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// rbImageUtils.cpp - shared texture format conversion, mipmap generation, and screenshot helpers
#include "rbImageUtils.h"
#include <string.h>
#if defined(_M_IX86) || defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#define RB_IMAGE_USE_SSE2 1
#endif

u32 RB_CalcMipLevelCount(u32 w, u32 h) {
	if (w == 0 || h == 0) {
		return 1;
	}
	u32 count = 1;
	u32 cw = w;
	u32 ch = h;
	while (cw > 1 || ch > 1) {
		cw = (cw > 1) ? (cw >> 1) : 1;
		ch = (ch > 1) ? (ch >> 1) : 1;
		count++;
	}
	return count;
}

void RB_ConvertRGBToRGBA(const byte *srcRGB, byte *dstRGBA, u32 numPixels) {
	const byte *in = srcRGB;
	byte *out = dstRGBA;
	for (u32 i = 0; i < numPixels; i++) {
		out[0] = in[0];
		out[1] = in[1];
		out[2] = in[2];
		out[3] = 255;
		in += 3;
		out += 4;
	}
}

void RB_CopyRowsRGBA(const byte *srcRGBA, u32 w, u32 h, byte *dst, u32 dstRowPitch, bool swapRB) {
	const u32 rowBytes = w * 4;
	if (!swapRB && dstRowPitch == rowBytes) {
		memcpy(dst, srcRGBA, rowBytes * h);
		return;
	}
	for (u32 y = 0; y < h; y++) {
		const byte *srcRow = srcRGBA + y * rowBytes;
		byte *dstRow = dst + y * dstRowPitch;
		if (!swapRB) {
			memcpy(dstRow, srcRow, rowBytes);
		} else {
			for (u32 x = 0; x < w; x++) {
				dstRow[x * 4 + 0] = srcRow[x * 4 + 2];
				dstRow[x * 4 + 1] = srcRow[x * 4 + 1];
				dstRow[x * 4 + 2] = srcRow[x * 4 + 0];
				dstRow[x * 4 + 3] = srcRow[x * 4 + 3];
			}
		}
	}
}

void RB_ReadRowsToRGBA(const byte *src, u32 srcRowPitch, u32 w, u32 h, byte *dstRGBA, bool swapRB) {
	const u32 rowBytes = w * 4;
	for (u32 y = 0; y < h; y++) {
		const byte *srcRow = src + y * srcRowPitch;
		byte *dstRow = dstRGBA + y * rowBytes;
		if (!swapRB) {
			memcpy(dstRow, srcRow, rowBytes);
		} else {
			for (u32 x = 0; x < w; x++) {
				dstRow[x * 4 + 0] = srcRow[x * 4 + 2];
				dstRow[x * 4 + 1] = srcRow[x * 4 + 1];
				dstRow[x * 4 + 2] = srcRow[x * 4 + 0];
				dstRow[x * 4 + 3] = srcRow[x * 4 + 3];
			}
		}
	}
}

void RB_BuildMipChainRGBA(const byte *srcRGBA, u32 w, u32 h, arraySTD_c<byte> &outData, arraySTD_c<rbMipLevel_s> &outLevels, bool swapRBToBGRA) {
	outLevels.clear();
	if (w == 0 || h == 0 || srcRGBA == 0) {
		outData.clear();
		return;
	}
	const u32 mipCount = RB_CalcMipLevelCount(w, h);
	u32 totalBytes = 0;
	u32 cw = w;
	u32 ch = h;
	for (u32 level = 0; level < mipCount; level++) {
		rbMipLevel_s &desc = outLevels.pushBack();
		desc.width = cw;
		desc.height = ch;
		desc.byteOffset = totalBytes;
		desc.byteSize = cw * ch * 4;
		totalBytes += desc.byteSize;
		cw = (cw > 1) ? (cw >> 1) : 1;
		ch = (ch > 1) ? (ch >> 1) : 1;
	}

	if (outData.size() < totalBytes) {
		outData.resize(totalBytes);
	}
	RB_CopyRowsRGBA(srcRGBA, w, h, outData.getArray() + outLevels[0].byteOffset, w * 4, swapRBToBGRA);

	for (u32 level = 1; level < mipCount; level++) {
		const rbMipLevel_s &prev = outLevels[level - 1];
		const rbMipLevel_s &cur = outLevels[level];
		const byte *prevPixels = outData.getArray() + prev.byteOffset;
		byte *curPixels = outData.getArray() + cur.byteOffset;
		const u32 prevRowBytes = prev.width * 4;
		const u32 curRowBytes = cur.width * 4;

#ifdef RB_IMAGE_USE_SSE2
		if ((cur.width * 2) <= prev.width && (cur.height * 2) <= prev.height) {
			const __m128i zero = _mm_setzero_si128();
			const __m128i roundBias = _mm_set1_epi16(2);
			for (u32 y = 0; y < cur.height; y++) {
				const byte *row0 = prevPixels + (y * 2) * prevRowBytes;
				const byte *row1 = row0 + prevRowBytes;
				byte *dstRow = curPixels + y * curRowBytes;
				u32 x = 0;
				for (; x + 2 <= cur.width; x += 2) {
					__m128i r0 = _mm_loadu_si128((const __m128i *)(row0 + x * 8));
					__m128i r1 = _mm_loadu_si128((const __m128i *)(row1 + x * 8));
					__m128i vsumLo = _mm_add_epi16(_mm_unpacklo_epi8(r0, zero), _mm_unpacklo_epi8(r1, zero));
					__m128i vsumHi = _mm_add_epi16(_mm_unpackhi_epi8(r0, zero), _mm_unpackhi_epi8(r1, zero));
					__m128i evenPairs = _mm_unpacklo_epi64(vsumLo, vsumHi);
					__m128i oddPairs = _mm_unpackhi_epi64(vsumLo, vsumHi);
					__m128i avg4 = _mm_srli_epi16(_mm_add_epi16(_mm_add_epi16(evenPairs, oddPairs), roundBias), 2);
					__m128i packed = _mm_packus_epi16(avg4, avg4);
					_mm_storel_epi64((__m128i *)(dstRow + x * 4), packed);
				}
				for (; x < cur.width; x++) {
					const byte *p00 = row0 + x * 8;
					const byte *p10 = p00 + 4;
					const byte *p01 = row1 + x * 8;
					const byte *p11 = p01 + 4;
					byte *dst = dstRow + x * 4;
					dst[0] = (byte)(((u32)p00[0] + p10[0] + p01[0] + p11[0] + 2) >> 2);
					dst[1] = (byte)(((u32)p00[1] + p10[1] + p01[1] + p11[1] + 2) >> 2);
					dst[2] = (byte)(((u32)p00[2] + p10[2] + p01[2] + p11[2] + 2) >> 2);
					dst[3] = (byte)(((u32)p00[3] + p10[3] + p01[3] + p11[3] + 2) >> 2);
				}
			}
			continue;
		}
#endif

		for (u32 y = 0; y < cur.height; y++) {
			u32 sy0 = y * 2;
			u32 sy1 = sy0 + 1;
			if (sy0 >= prev.height) sy0 = prev.height - 1;
			if (sy1 >= prev.height) sy1 = prev.height - 1;
			for (u32 x = 0; x < cur.width; x++) {
				u32 sx0 = x * 2;
				u32 sx1 = sx0 + 1;
				if (sx0 >= prev.width) sx0 = prev.width - 1;
				if (sx1 >= prev.width) sx1 = prev.width - 1;

				const byte *p00 = prevPixels + (sy0 * prev.width + sx0) * 4;
				const byte *p10 = prevPixels + (sy0 * prev.width + sx1) * 4;
				const byte *p01 = prevPixels + (sy1 * prev.width + sx0) * 4;
				const byte *p11 = prevPixels + (sy1 * prev.width + sx1) * 4;

				byte *dst = curPixels + (y * cur.width + x) * 4;
				dst[0] = (byte)(((u32)p00[0] + p10[0] + p01[0] + p11[0] + 2) >> 2);
				dst[1] = (byte)(((u32)p00[1] + p10[1] + p01[1] + p11[1] + 2) >> 2);
				dst[2] = (byte)(((u32)p00[2] + p10[2] + p01[2] + p11[2] + 2) >> 2);
				dst[3] = (byte)(((u32)p00[3] + p10[3] + p01[3] + p11[3] + 2) >> 2);
			}
		}
	}
}

byte *RB_AllocBottomUpRGBFromTopDown32(const byte *src, u32 srcRowPitch, u32 w, u32 h, bool srcIsBGRA) {
	if (src == 0 || w == 0 || h == 0) {
		return 0;
	}
	byte *pixels = new byte[w * h * 3];
	for (u32 y = 0; y < h; y++) {
		const u32 srcY = h - 1 - y;
		const byte *srcRow = src + srcY * srcRowPitch;
		byte *dstRow = pixels + y * (w * 3);
		if (srcIsBGRA) {
			for (u32 x = 0; x < w; x++) {
				dstRow[x * 3 + 0] = srcRow[x * 4 + 2];
				dstRow[x * 3 + 1] = srcRow[x * 4 + 1];
				dstRow[x * 3 + 2] = srcRow[x * 4 + 0];
			}
		} else {
			for (u32 x = 0; x < w; x++) {
				dstRow[x * 3 + 0] = srcRow[x * 4 + 0];
				dstRow[x * 3 + 1] = srcRow[x * 4 + 1];
				dstRow[x * 3 + 2] = srcRow[x * 4 + 2];
			}
		}
	}
	return pixels;
}
