/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// rbImageUtils.h - shared texture format conversion, mipmap generation, and screenshot helpers
#ifndef __RB_IMAGE_UTILS_H__
#define __RB_IMAGE_UTILS_H__

#include <shared/typedefs.h>
#include <shared/array.h>

struct rbMipLevel_s {
	u32 width;
	u32 height;
	u32 byteOffset;
	u32 byteSize;
};

// Count number of mip levels from (w, h) down to 1x1
u32 RB_CalcMipLevelCount(u32 w, u32 h);

// Build full RGBA8 box-filtered mipmap chain into outData and level descriptors into outLevels
void RB_BuildMipChainRGBA(const byte *srcRGBA, u32 w, u32 h, arraySTD_c<byte> &outData, arraySTD_c<rbMipLevel_s> &outLevels, bool swapRBToBGRA = false);

// Convert 24-bit RGB pixels to 32-bit RGBA (alpha = 255)
void RB_ConvertRGBToRGBA(const byte *srcRGB, byte *dstRGBA, u32 numPixels);

// Copy RGBA (or BGRA-swizzled) rows into a pitched destination buffer
void RB_CopyRowsRGBA(const byte *srcRGBA, u32 w, u32 h, byte *dst, u32 dstRowPitch, bool swapRB = false);

// Copy pitched GPU readback (RGBA or BGRA) into tightly packed RGBA
void RB_ReadRowsToRGBA(const byte *src, u32 srcRowPitch, u32 w, u32 h, byte *dstRGBA, bool swapRB = false);

// Allocate and format a bottom-to-top 24-bit RGB buffer (Qio IMG_WriteTGA convention)
// from a top-to-bottom 32-bit RGBA or BGRA GPU readback surface.
byte *RB_AllocBottomUpRGBFromTopDown32(const byte *src, u32 srcRowPitch, u32 w, u32 h, bool srcIsBGRA);

#endif // __RB_IMAGE_UTILS_H__
