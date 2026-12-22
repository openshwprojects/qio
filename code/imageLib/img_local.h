#ifndef __IMG_LOCAL_H__
#define __IMG_LOCAL_H__

#include <shared/typedefs.h>
#include <stdlib.h> // free, malloc

// img_main.cpp
void IMG_GetDefaultImage(byte **outData, u32 *outW, u32 *outH);

// img_devil.cpp
void IMG_InitDevil();
const char *IMG_LoadImageInternal( const char *fname, byte **imageData, u32 *width, u32 *height );
bool IMG_IsImagePresent( const char *fname );
void IMG_PrefetchImages( const char * const *fnames, u32 numImages );

// img_convert.cpp
void IMG_Convert8BitImageToRGBA32(byte **converted, u32 *outWidth, u32 *outHeight, const byte *pixels, u32 width, u32 height, const byte *palette);

// img_utils.cpp
void IMG_HorizontalFlip(byte *data, u32 width, u32 height);
void IMG_VerticalFlip(byte *data, u32 width, u32 height) ;
void IMG_RotatePic(byte *data, u32 width);

// img_write.cpp
bool IMG_WriteTGA(const char *fname, byte *pic, u32 width, u32 height, u32 bpp);

// img_webp.cpp
bool IMG_LoadWEBP(const char *fname, const byte *buffer, const u32 bufferLen, byte **pic, u32 *width, u32 *height);
bool IMG_SaveWEBPLossless(const char *fname, const byte *pic, u32 width, u32 height, u32 bpp);

// img_iwi.cpp
bool IMG_DecodeIWIBuffer(const byte *buffer, u32 bufferLen, byte **pic, u32 *width, u32 *height, int cubeFaceIndex = 0);
bool IMG_LoadIWI(const char *fname, const byte *buffer, u32 bufferLen, byte **pic, u32 *width, u32 *height);
bool IMG_TryLoadCoD2CubemapFaceIWI(const char *fname, byte **pic, u32 *width, u32 *height, char *outResolvedName, u32 maxResolvedName);

#endif // __IMG_LOCAL_H__

