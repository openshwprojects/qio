/*
============================================================================
Copyright (C) 2026 Qio contributors.

This file is part of Qio source code.

Qio source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.
============================================================================
*/
// img_iwi.cpp - Infinity Ward Image (.iwi v5 / v6) texture loader (Call of Duty 2)
#include "img_local.h"
#include <string.h>
#include <shared/str.h>
#include <api/vfsAPI.h>
#include <api/coreAPI.h>

enum iwiPixelFormat_e {
	IWI_FMT_ARGB32       = 0x01,
	IWI_FMT_RGB24        = 0x02,
	IWI_FMT_GA16         = 0x03,
	IWI_FMT_A8           = 0x04,
	IWI_FMT_L8           = 0x05,
	IWI_FMT_WAVELET_ARGB = 0x06,
	IWI_FMT_WAVELET_RGB  = 0x07,
	IWI_FMT_DXT1         = 0x0B,
	IWI_FMT_DXT3         = 0x0C,
	IWI_FMT_DXT5         = 0x0D,
};

static u16 IWI_ReadU16LE(const byte *p) {
	return (u16)(p[0] | (p[1] << 8));
}

static u32 IWI_ReadU32LE(const byte *p) {
	return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static void IWI_UnpackRGB565(u16 c, byte &r, byte &g, byte &b) {
	u32 rv = (c >> 11) & 0x1Fu;
	u32 gv = (c >> 5) & 0x3Fu;
	u32 bv = c & 0x1Fu;
	r = (byte)((rv << 3) | (rv >> 2));
	g = (byte)((gv << 2) | (gv >> 4));
	b = (byte)((bv << 3) | (bv >> 2));
}

static void IWI_DecodeColorBlock(const byte *cblk, bool allow1BitAlpha, byte pal[4][4]) {
	u16 c0 = IWI_ReadU16LE(cblk + 0);
	u16 c1 = IWI_ReadU16LE(cblk + 2);
	IWI_UnpackRGB565(c0, pal[0][0], pal[0][1], pal[0][2]);
	pal[0][3] = 255;
	IWI_UnpackRGB565(c1, pal[1][0], pal[1][1], pal[1][2]);
	pal[1][3] = 255;

	if (!allow1BitAlpha || c0 > c1) {
		for (int k = 0; k < 3; k++) {
			pal[2][k] = (byte)((2u * pal[0][k] + pal[1][k] + 1u) / 3u);
			pal[3][k] = (byte)((pal[0][k] + 2u * pal[1][k] + 1u) / 3u);
		}
		pal[2][3] = 255;
		pal[3][3] = 255;
	} else {
		for (int k = 0; k < 3; k++) {
			pal[2][k] = (byte)((pal[0][k] + pal[1][k]) >> 1);
			pal[3][k] = 0;
		}
		pal[2][3] = 255;
		pal[3][3] = 0;
	}
}

static bool IWI_DecodeDXT(const byte *src, u32 srcLen, u32 w, u32 h, int fmt, byte *dstRGBA) {
	const u32 blocksX = (w + 3u) >> 2;
	const u32 blocksY = (h + 3u) >> 2;
	const u32 blockBytes = (fmt == IWI_FMT_DXT1) ? 8u : 16u;
	if (srcLen < blocksX * blocksY * blockBytes) {
		return false;
	}

	const byte *bp = src;
	for (u32 by = 0; by < blocksY; by++) {
		for (u32 bx = 0; bx < blocksX; bx++, bp += blockBytes) {
			byte alphas[16];
			const byte *colorPtr = bp;
			if (fmt == IWI_FMT_DXT3) {
				for (int i = 0; i < 8; i++) {
					byte lo = bp[i] & 0x0Fu;
					byte hi = (bp[i] >> 4) & 0x0Fu;
					alphas[i * 2 + 0] = (byte)(lo | (lo << 4));
					alphas[i * 2 + 1] = (byte)(hi | (hi << 4));
				}
				colorPtr = bp + 8;
			} else if (fmt == IWI_FMT_DXT5) {
				byte aLut[8];
				byte a0 = bp[0];
				byte a1 = bp[1];
				aLut[0] = a0;
				aLut[1] = a1;
				if (a0 > a1) {
					for (int k = 2; k < 8; k++) {
						aLut[k] = (byte)(((8 - k) * a0 + (k - 1) * a1 + 3) / 7);
					}
				} else {
					for (int k = 2; k < 6; k++) {
						aLut[k] = (byte)(((6 - k) * a0 + (k - 1) * a1 + 2) / 5);
					}
					aLut[6] = 0;
					aLut[7] = 255;
				}
				unsigned __int64 bits = 0;
				for (int i = 0; i < 6; i++) {
					bits |= ((unsigned __int64)bp[2 + i]) << (8 * i);
				}
				for (int i = 0; i < 16; i++) {
					alphas[i] = aLut[(bits >> (3 * i)) & 0x07u];
				}
				colorPtr = bp + 8;
			}

			byte pal[4][4];
			IWI_DecodeColorBlock(colorPtr, fmt == IWI_FMT_DXT1, pal);
			u32 cbits = IWI_ReadU32LE(colorPtr + 4);
			for (u32 py = 0; py < 4; py++) {
				u32 dy = (by << 2) + py;
				if (dy >= h) {
					cbits >>= 8;
					continue;
				}
				for (u32 px = 0; px < 4; px++) {
					u32 cidx = cbits & 0x03u;
					cbits >>= 2;
					u32 dx = (bx << 2) + px;
					if (dx >= w) {
						continue;
					}
					byte *outPx = dstRGBA + (dy * w + dx) * 4u;
					outPx[0] = pal[cidx][0];
					outPx[1] = pal[cidx][1];
					outPx[2] = pal[cidx][2];
					outPx[3] = (fmt == IWI_FMT_DXT1) ? pal[cidx][3] : alphas[py * 4 + px];
				}
			}
		}
	}
	return true;
}

static void IWI_SynthesizeWaveletFallback(u32 w, u32 h, bool hasAlpha, byte *dstRGBA) {
	for (u32 y = 0; y < h; y++) {
		const float fy = (h > 1) ? ((float)y / (float)(h - 1)) : 0.5f;
		const float ey = (fy < 0.5f) ? (fy * 2.f) : ((1.f - fy) * 2.f);
		for (u32 x = 0; x < w; x++) {
			const float fx = (w > 1) ? ((float)x / (float)(w - 1)) : 0.5f;
			const float ex = (fx < 0.5f) ? (fx * 2.f) : ((1.f - fx) * 2.f);
			float edge = (ex < ey) ? ex : ey;
			if (edge > 0.15f) edge = 0.15f;
			float alphaFactor = hasAlpha ? (edge / 0.15f) : 1.f;
			byte *px = dstRGBA + (y * w + x) * 4u;
			px[0] = 22;
			px[1] = 22;
			px[2] = 25;
			px[3] = hasAlpha ? (byte)(228.f * alphaFactor) : 255;
		}
	}
}

bool IMG_DecodeIWIBuffer(const byte *buffer, u32 bufferLen, byte **pic, u32 *width, u32 *height, int cubeFaceIndex) {
	*pic = 0;
	*width = 0;
	*height = 0;
	if (!buffer || bufferLen < 28) {
		return false;
	}
	if (buffer[0] != 'I' || buffer[1] != 'W' || buffer[2] != 'i') {
		return false;
	}

	const byte version = buffer[3];
	u32 hdrSize = 28;
	int fmt = 0;
	byte flags = 0;
	u32 w = 0, h = 0;
	u32 ofs0 = 0, ofs1 = 0;

	if (version == 5) {
		hdrSize = 28;
		fmt = buffer[4];
		flags = buffer[5];
		w = IWI_ReadU16LE(buffer + 6);
		h = IWI_ReadU16LE(buffer + 8);
		ofs0 = IWI_ReadU32LE(buffer + 12);
		ofs1 = IWI_ReadU32LE(buffer + 16);
	} else if (version == 6) {
		if (bufferLen < 32) {
			return false;
		}
		hdrSize = 32;
		fmt = buffer[4];
		flags = buffer[5];
		w = IWI_ReadU16LE(buffer + 8);
		h = IWI_ReadU16LE(buffer + 10);
		ofs0 = IWI_ReadU32LE(buffer + 16);
		ofs1 = IWI_ReadU32LE(buffer + 20);
	} else {
		return false;
	}

	if (w == 0 || h == 0 || w > 8192 || h > 8192) {
		return false;
	}

	u32 mipStart = (ofs0 > ofs1 && ofs1 >= hdrSize && ofs1 < bufferLen) ? ofs1 : hdrSize;
	u32 mipEnd = (ofs0 >= mipStart && ofs0 <= bufferLen) ? ofs0 : bufferLen;
	if (mipStart >= mipEnd || mipEnd > bufferLen) {
		return false;
	}
	const byte *src = buffer + mipStart;
	u32 srcLen = mipEnd - mipStart;
	if ((flags & 0x04) != 0 && srcLen >= 6 && (srcLen % 6) == 0) {
		u32 singleFaceLen = srcLen / 6;
		int face = (cubeFaceIndex >= 0 && cubeFaceIndex < 6) ? cubeFaceIndex : 0;
		src += (u32)face * singleFaceLen;
		srcLen = singleFaceLen;
	}
	const u32 numPixels = w * h;

	byte *out = (byte *)malloc(numPixels * 4u);
	if (!out) {
		return false;
	}

	bool ok = false;
	if (fmt == IWI_FMT_ARGB32) {
		if (srcLen >= numPixels * 4u) {
			for (u32 i = 0; i < numPixels; i++) {
				out[i * 4 + 0] = src[i * 4 + 2];
				out[i * 4 + 1] = src[i * 4 + 1];
				out[i * 4 + 2] = src[i * 4 + 0];
				out[i * 4 + 3] = src[i * 4 + 3];
			}
			ok = true;
		}
	} else if (fmt == IWI_FMT_RGB24) {
		if (srcLen >= numPixels * 3u) {
			for (u32 i = 0; i < numPixels; i++) {
				out[i * 4 + 0] = src[i * 3 + 2];
				out[i * 4 + 1] = src[i * 3 + 1];
				out[i * 4 + 2] = src[i * 3 + 0];
				out[i * 4 + 3] = 255;
			}
			ok = true;
		}
	} else if (fmt == IWI_FMT_GA16) {
		if (srcLen >= numPixels * 2u) {
			for (u32 i = 0; i < numPixels; i++) {
				byte l = src[i * 2 + 0];
				byte a = src[i * 2 + 1];
				out[i * 4 + 0] = l;
				out[i * 4 + 1] = l;
				out[i * 4 + 2] = l;
				out[i * 4 + 3] = a;
			}
			ok = true;
		}
	} else if (fmt == IWI_FMT_A8) {
		if (srcLen >= numPixels) {
			for (u32 i = 0; i < numPixels; i++) {
				out[i * 4 + 0] = 255;
				out[i * 4 + 1] = 255;
				out[i * 4 + 2] = 255;
				out[i * 4 + 3] = src[i];
			}
			ok = true;
		}
	} else if (fmt == IWI_FMT_L8) {
		if (srcLen >= numPixels) {
			for (u32 i = 0; i < numPixels; i++) {
				byte l = src[i];
				out[i * 4 + 0] = l;
				out[i * 4 + 1] = l;
				out[i * 4 + 2] = l;
				out[i * 4 + 3] = 255;
			}
			ok = true;
		}
	} else if (fmt == IWI_FMT_DXT1 || fmt == IWI_FMT_DXT3 || fmt == IWI_FMT_DXT5) {
		ok = IWI_DecodeDXT(src, srcLen, w, h, fmt, out);
	} else if (fmt == IWI_FMT_WAVELET_ARGB || fmt == IWI_FMT_WAVELET_RGB) {
		IWI_SynthesizeWaveletFallback(w, h, fmt == IWI_FMT_WAVELET_ARGB, out);
		ok = true;
	}

	if (!ok) {
		free(out);
		return false;
	}
	*pic = out;
	*width = w;
	*height = h;
	return true;
}

static void IWI_OrientSkyboxFaceRGBA(byte *rgba, u32 w, u32 h, int faceIdx) {
	if (!rgba || w == 0 || w != h) {
		return;
	}
	const u32 n = w;
	byte *tmp = (byte *)malloc(n * n * 4u);
	if (!tmp) {
		return;
	}
	memcpy(tmp, rgba, n * n * 4u);
	for (u32 dy = 0; dy < n; dy++) {
		for (u32 dx = 0; dx < n; dx++) {
			u32 sx = dx, sy = dy;
			switch (faceIdx) {
			case 0: // +X (_rt): transpose
				sx = dy; sy = dx;
				break;
			case 1: // -X (_lf): anti-transpose
				sx = n - 1 - dy; sy = n - 1 - dx;
				break;
			case 2: // +Y (_bk): vertical flip
				sx = dx; sy = n - 1 - dy;
				break;
			case 3: // -Y (_ft): horizontal flip
				sx = n - 1 - dx; sy = dy;
				break;
			case 4: // +Z (_up): transpose
				sx = dy; sy = dx;
				break;
			default: // -Z (_dn): identity
				sx = dx; sy = dy;
				break;
			}
			const byte *sp = tmp + (sy * n + sx) * 4u;
			byte *dp = rgba + (dy * n + dx) * 4u;
			dp[0] = sp[0]; dp[1] = sp[1]; dp[2] = sp[2]; dp[3] = sp[3];
		}
	}
	free(tmp);
}

static bool IWI_ParseSkyboxSuffix(const char *fname, str &outCubemapIwiPath, int &outFaceIdx) {
	if (!fname || !fname[0]) {
		return false;
	}
	str stem = fname;
	stem.backSlashesToSlashes();
	stem.stripExtension();
	const int len = (int)stem.length();
	if (len <= 3 || stem[len - 3] != '_') {
		return false;
	}
	const char *suf = stem.c_str() + (len - 3);
	if (!_stricmp(suf, "_rt")) outFaceIdx = 0;
	else if (!_stricmp(suf, "_lf")) outFaceIdx = 1;
	else if (!_stricmp(suf, "_bk")) outFaceIdx = 2;
	else if (!_stricmp(suf, "_ft")) outFaceIdx = 3;
	else if (!_stricmp(suf, "_up")) outFaceIdx = 4;
	else if (!_stricmp(suf, "_dn")) outFaceIdx = 5;
	else return false;

	outCubemapIwiPath.setFromTo(stem.c_str(), stem.c_str() + (len - 3));
	outCubemapIwiPath.append("_ft.iwi");
	return true;
}

bool IMG_TryLoadCoD2CubemapFaceIWI(const char *fname, byte **pic, u32 *width, u32 *height, char *outResolvedName, u32 maxResolvedName) {
	if (!g_vfs || !fname) {
		return false;
	}
	str cubeIwiPath;
	int faceIdx = 0;
	if (!IWI_ParseSkyboxSuffix(fname, cubeIwiPath, faceIdx)) {
		return false;
	}
	if (!g_vfs->FS_FileExists(cubeIwiPath.c_str())) {
		return false;
	}
	byte *buf = 0;
	int len = g_vfs->FS_ReadFile(cubeIwiPath.c_str(), (void **)&buf);
	if (!buf || len < 28) {
		if (buf) g_vfs->FS_FreeFile(buf);
		return false;
	}
	const bool isCube = (buf[0] == 'I' && buf[1] == 'W' && buf[2] == 'i' && (buf[5] & 0x04) != 0);
	bool ok = false;
	if (isCube && IMG_DecodeIWIBuffer(buf, (u32)len, pic, width, height, faceIdx)) {
		IWI_OrientSkyboxFaceRGBA(*pic, *width, *height, faceIdx);
		ok = true;
	}
	g_vfs->FS_FreeFile(buf);
	if (ok && outResolvedName && maxResolvedName > 0) {
		strncpy(outResolvedName, fname, maxResolvedName - 1);
		outResolvedName[maxResolvedName - 1] = 0;
	}
	return ok;
}

bool IMG_LoadIWI(const char *fname, const byte *buffer, u32 bufferLen, byte **pic, u32 *width, u32 *height) {
	// If this is a CoD2 wavelet-encoded asset (e.g. images/logo_cod2.iwi) and an uncompressed/DXT
	// companion (<stem>_sm.iwi, e.g. images/logo_cod2_sm.iwi) exists in VFS, prefer the real companion texture.
	if (fname && buffer && bufferLen >= 28 && buffer[0] == 'I' && buffer[1] == 'W' && buffer[2] == 'i') {
		if ((buffer[5] & 0x04) != 0) {
			str cubePath;
			int faceIdx = 3;
			if (!IWI_ParseSkyboxSuffix(fname, cubePath, faceIdx)) {
				faceIdx = 3;
			}
			if (IMG_DecodeIWIBuffer(buffer, bufferLen, pic, width, height, faceIdx)) {
				IWI_OrientSkyboxFaceRGBA(*pic, *width, *height, faceIdx);
				return false;
			}
		}
		const byte fmt = buffer[4];
		if ((fmt == IWI_FMT_WAVELET_ARGB || fmt == IWI_FMT_WAVELET_RGB) && g_vfs) {
			str alt = fname;
			alt.stripExtension();
			alt.append("_sm.iwi");
			if (g_vfs->FS_FileExists(alt.c_str())) {
				byte *altBuf = 0;
				u32 altLen = g_vfs->FS_ReadFile(alt.c_str(), (void **)&altBuf);
				if (altBuf && altLen >= 28 && altBuf[4] != IWI_FMT_WAVELET_ARGB && altBuf[4] != IWI_FMT_WAVELET_RGB) {
					bool altOk = IMG_DecodeIWIBuffer(altBuf, altLen, pic, width, height, 0);
					g_vfs->FS_FreeFile(altBuf);
					if (altOk) {
						return false;
					}
				} else if (altBuf) {
					g_vfs->FS_FreeFile(altBuf);
				}
			}
		}
	}
	if (!IMG_DecodeIWIBuffer(buffer, bufferLen, pic, width, height, 0)) {
		if (g_core) {
			g_core->RedWarning("IMG_LoadIWI: failed to decode '%s'\n", fname ? fname : "");
		}
		return true;
	}
	return false;
}
