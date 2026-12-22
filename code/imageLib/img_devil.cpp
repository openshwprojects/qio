/*
============================================================================
Copyright (C) 2012 V.

This file is part of Qio source code.

Qio source code is free software; you can redistribute it 
and/or modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

Qio source code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software Foundation,
Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA,
or simply visit <http://www.gnu.org/licenses/>.
============================================================================
*/
// img_devil.cpp - loading images trough DEVIL library and Windows WIC
#include "img_local.h"
#include <shared/str.h>
#include <shared/array.h>
#include <shared/startupProfile.h>
#include <api/coreAPI.h>
#include <api/vfsAPI.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <wincodec.h>
#endif


struct tgaHeader_s {
	unsigned char 	id_length, colormap_type, image_type;
	unsigned short	colormap_index, colormap_length;
	unsigned char	colormap_size;
	unsigned short	x_origin, y_origin, width, height;
	unsigned char	pixel_size, attributes;
};

static bool IMG_DecodeTGABuffer(const byte *buffer, u32 bufferLen, byte **pic, u32 *width, u32 *height, bool *outTopDown) {
	*pic = 0;
	if(outTopDown) {
		*outTopDown = false;
	}
	if(buffer == 0 || bufferLen < 18) {
		return false;
	}

	const byte *buf_p = buffer;
	const byte *buf_end = buffer + bufferLen;

	tgaHeader_s targa_header;
	targa_header.id_length = *buf_p++;
	targa_header.colormap_type = *buf_p++;
	targa_header.image_type = *buf_p++;
	targa_header.colormap_index = (unsigned short)(buf_p[0] | (buf_p[1] << 8));
	buf_p += 2;
	targa_header.colormap_length = (unsigned short)(buf_p[0] | (buf_p[1] << 8));
	buf_p += 2;
	targa_header.colormap_size = *buf_p++;
	targa_header.x_origin = (unsigned short)(buf_p[0] | (buf_p[1] << 8));
	buf_p += 2;
	targa_header.y_origin = (unsigned short)(buf_p[0] | (buf_p[1] << 8));
	buf_p += 2;
	targa_header.width = (unsigned short)(buf_p[0] | (buf_p[1] << 8));
	buf_p += 2;
	targa_header.height = (unsigned short)(buf_p[0] | (buf_p[1] << 8));
	buf_p += 2;
	targa_header.pixel_size = *buf_p++;
	targa_header.attributes = *buf_p++;

	if(targa_header.image_type != 2 && targa_header.image_type != 10 && targa_header.image_type != 3) {
		return false;
	}
	if(targa_header.colormap_type != 0) {
		return false;
	}
	if((targa_header.pixel_size != 32 && targa_header.pixel_size != 24) && targa_header.image_type != 3) {
		return false;
	}
	if(targa_header.image_type == 3 && targa_header.pixel_size != 8 && targa_header.pixel_size != 24 && targa_header.pixel_size != 32) {
		return false;
	}

	int columns = targa_header.width;
	int rows = targa_header.height;
	if(columns <= 0 || rows <= 0) {
		return false;
	}
	int numPixels = columns * rows;

	if(targa_header.id_length != 0) {
		if(buf_p + targa_header.id_length > buf_end) {
			return false;
		}
		buf_p += targa_header.id_length;
	}

	byte *targa_rgba = (byte *)malloc(numPixels * 4);
	if(targa_rgba == 0) {
		return false;
	}

	if(targa_header.image_type == 2 || targa_header.image_type == 3) {
		u32 bytesPerSrcPixel = (u32)(targa_header.pixel_size >> 3);
		if((size_t)(buf_end - buf_p) < (size_t)numPixels * bytesPerSrcPixel) {
			free(targa_rgba);
			return false;
		}
		for(int row = rows - 1; row >= 0; row--) {
			byte *pixbuf = targa_rgba + row * columns * 4;
			if(targa_header.pixel_size == 32) {
				for(int column = 0; column < columns; column++) {
					byte b = buf_p[0], g = buf_p[1], r = buf_p[2], a = buf_p[3];
					buf_p += 4;
					pixbuf[0] = r; pixbuf[1] = g; pixbuf[2] = b; pixbuf[3] = a;
					pixbuf += 4;
				}
			} else if(targa_header.pixel_size == 24) {
				for(int column = 0; column < columns; column++) {
					byte b = buf_p[0], g = buf_p[1], r = buf_p[2];
					buf_p += 3;
					pixbuf[0] = r; pixbuf[1] = g; pixbuf[2] = b; pixbuf[3] = 255;
					pixbuf += 4;
				}
			} else {
				for(int column = 0; column < columns; column++) {
					byte v = *buf_p++;
					pixbuf[0] = v; pixbuf[1] = v; pixbuf[2] = v; pixbuf[3] = 255;
					pixbuf += 4;
				}
			}
		}
	} else if(targa_header.image_type == 10) {
		unsigned char red = 0, green = 0, blue = 0, alphabyte = 0xff;
		u32 bytesPerSrcPixel = (u32)(targa_header.pixel_size >> 3);
		if(bytesPerSrcPixel != 3 && bytesPerSrcPixel != 4) {
			free(targa_rgba);
			return false;
		}
		for(int row = rows - 1; row >= 0; row--) {
			byte *pixbuf = targa_rgba + row * columns * 4;
			for(int column = 0; column < columns; ) {
				if(buf_p >= buf_end) {
					goto breakOut;
				}
				unsigned char packetHeader = *buf_p++;
				unsigned char packetSize = 1 + (packetHeader & 0x7f);
				if(packetHeader & 0x80) {
					if(buf_p + bytesPerSrcPixel > buf_end) {
						free(targa_rgba);
						return false;
					}
					blue = buf_p[0];
					green = buf_p[1];
					red = buf_p[2];
					alphabyte = (bytesPerSrcPixel == 4) ? buf_p[3] : 255;
					buf_p += bytesPerSrcPixel;

					for(unsigned char j = 0; j < packetSize; j++) {
						pixbuf[0] = red; pixbuf[1] = green; pixbuf[2] = blue; pixbuf[3] = alphabyte;
						pixbuf += 4;
						column++;
						if(column == columns) {
							column = 0;
							if(row > 0)
								row--;
							else
								goto breakOut;
							pixbuf = targa_rgba + row * columns * 4;
						}
					}
				} else {
					for(unsigned char j = 0; j < packetSize; j++) {
						if(buf_p + bytesPerSrcPixel > buf_end) {
							free(targa_rgba);
							return false;
						}
						blue = buf_p[0];
						green = buf_p[1];
						red = buf_p[2];
						alphabyte = (bytesPerSrcPixel == 4) ? buf_p[3] : 255;
						buf_p += bytesPerSrcPixel;

						pixbuf[0] = red; pixbuf[1] = green; pixbuf[2] = blue; pixbuf[3] = alphabyte;
						pixbuf += 4;
						column++;
						if(column == columns) {
							column = 0;
							if(row > 0)
								row--;
							else
								goto breakOut;
							pixbuf = targa_rgba + row * columns * 4;
						}
					}
				}
			}
			breakOut:;
		}
	}

	if(outTopDown && (targa_header.attributes & 0x20)) {
		*outTopDown = true;
	}
	if(width) *width = (u32)columns;
	if(height) *height = (u32)rows;
	*pic = targa_rgba;
	return true;
}

void IMG_LoadTGA(const char *name, byte **pic, byte *buffer, u32 bufferLen, u32 *width, u32 *height) {
	bool topDown = false;
	if(!IMG_DecodeTGABuffer(buffer, bufferLen, pic, width, height, &topDown)) {
		g_core->RedWarning("IMG_LoadTGA: failed to decode TGA file '%s'\n", name);
		*pic = 0;
		return;
	}
	if(topDown) {
		g_core->Print("IMG_LoadTGA: %s TGA file header declares top-down image, ignoring\n", name);
	}
}

#if 1
#define IMAGE_USE_VTF_LIB
#endif 

#ifdef IMAGE_USE_VTF_LIB
#include <VTFLib.h>
#pragma comment( lib, "VTFLib.lib" )

static bool vl_ready = false;
bool IMG_LoadVTF(const char *fname, const byte *buffer, const u32 bufferLen, byte **pic, u32 *width, u32 *height) {
	if(vl_ready==false) {
		vlInitialize();
		vl_ready = true;
	}
	vlUInt img = 1;
	vlCreateImage(&img);
	vlBindImage(img);
	bool res = vlImageLoadLump(buffer,bufferLen,false);
	bool loaded = vlImageIsLoaded();
	vlUInt w = vlImageGetWidth();
	vlUInt h = vlImageGetHeight();
	vlUInt d = vlImageGetDepth();
	vlUInt faceCount = vlImageGetFaceCount();
	vlBool hasThumbnail = vlImageGetHasThumbnail();
	vlUInt frameCount = vlImageGetFrameCount();
	*width = w;
	*height = h;
	VTFImageFormat format = vlImageGetFormat();
	vlByte *data = vlImageGetData(0, 0, 0, 0);
	byte *out = *pic = (byte*)malloc(w*h*4);
	vlImageConvertToRGBA8888(data,out,w,h,format);
	vlDeleteImage(img);
	return false; // ok
}

#endif // IMAGE_USE_VTF_LIB

#include <IL/il.h>

void IMG_InitDevil() {
	//initialize devIL
	ilInit();
	ilOriginFunc(IL_ORIGIN_UPPER_LEFT);
	ilEnable(IL_ORIGIN_SET);
	ilEnable(IL_TYPE_SET);
	ilTypeFunc(IL_UNSIGNED_BYTE);
}

struct imgType_s {
	const char *ext;
};
imgType_s img_types [] = {
	"tga",
	"jpg",
	"bmp",
	"png",
	"dds",
	"ftx",
	"vtf",
	"webp",
	"iwi",
};

int ILTypeForExt(const char *s)
{
	if(!_stricmp(s,"tga"))
		return IL_TGA;
	if(!_stricmp(s,"jpg"))
		return IL_JPG;
	if(!_stricmp(s,"bmp"))
		return IL_BMP;
	if(!_stricmp(s,"dds"))
		return IL_DDS;
	if(!_stricmp(s,"ftx"))
		return IL_FTX;
	if(!_stricmp(s,"png"))
		return IL_PNG;
	if(!_stricmp(s,"vtf"))
		return IL_VTF;
	if(!_stricmp(s,"wal"))
		return IL_WAL;
	if(!_stricmp(s,"gif"))
		return IL_GIF;
	if(!_stricmp(s,"dds"))
		return IL_DDS;
	g_core->Print("WARNING: unknown image file extension %s \n",s);
	return IL_TGA;
}
u32 img_numSupportedImageTypes = sizeof(img_types) / sizeof(img_types[0]);

void IMG_CreateColorImage(float r, float g, float b, byte **imageData, u32 size) {
	u32 numPixels = size*size;
	byte *pic = (byte *)malloc (numPixels*4); 
	byte rb = r * 255.f;
	byte gb = g * 255.f;
	byte bb = b * 255.f;
	for(u32 i = 0; i < numPixels*4; i+=4) {
		pic[i] = rb;
		pic[i+1] = gb;
		pic[i+2] = bb;
		pic[i+3] = 255;
	}
	*imageData = pic;
}
char lastValidFName[512];

static void IMG_NormalizeSlashes(str &s) {
	s.backSlashesToSlashes();
}

static str IMG_MakeLookupKey(const char *fname) {
	str key = fname;
	key.backSlashesToSlashes();
	const char *ext = key.getExt();
	if(ext) {
		key.stripExtension();
	}
	return key;
}

static bool IMG_ResolveExistingVFSPath(const char *fname, str &outResolved) {
	if(fname == 0 || fname[0] == 0 || g_vfs == 0)
		return false;
	outResolved = fname;
	outResolved.backSlashesToSlashes();
	outResolved.defaultExtension("tga");
	if(g_vfs->FS_FileExists(outResolved))
		return true;
	for(u32 i = 0; i < img_numSupportedImageTypes; i++) {
		outResolved.setExtension(img_types[i].ext);
		if(g_vfs->FS_FileExists(outResolved))
			return true;
	}
	return false;
}

bool IMG_IsImagePresent(const char *fname) {
	if(fname == 0 || fname[0] == 0)
		return false;
	if(!_stricmp(fname,"$whiteimage"))
		return true;
	float r, g, b;
	if(sscanf(fname,"(%f %f %f)",&r,&g,&b) == 3)
		return true;
	str resolved;
	return IMG_ResolveExistingVFSPath(fname, resolved);
}

#ifdef _WIN32
static bool IMG_CanDecodeWithWIC(const char *ext) {
	if(ext == 0)
		return false;
	return !_stricmp(ext,"jpg") || !_stricmp(ext,"jpeg") || !_stricmp(ext,"png") || !_stricmp(ext,"bmp");
}

static bool IMG_CanPrefetchDecode(const char *ext) {
	if(ext == 0)
		return false;
	return !_stricmp(ext,"tga") || !_stricmp(ext,"webp") || !_stricmp(ext,"iwi") || IMG_CanDecodeWithWIC(ext);
}

static void IMG_SwizzleBGRAToRGBA(byte *pixels, u32 numPixels, bool forceOpaqueAlpha) {
	u32 *p = (u32*)pixels;
	u32 i = 0;
	if(forceOpaqueAlpha) {
		for(; i + 4 <= numPixels; i += 4, p += 4) {
			u32 c0 = p[0], c1 = p[1], c2 = p[2], c3 = p[3];
			p[0] = 0xFF000000u | (c0 & 0x0000FF00u) | ((c0 & 0x00FF0000u) >> 16) | ((c0 & 0x000000FFu) << 16);
			p[1] = 0xFF000000u | (c1 & 0x0000FF00u) | ((c1 & 0x00FF0000u) >> 16) | ((c1 & 0x000000FFu) << 16);
			p[2] = 0xFF000000u | (c2 & 0x0000FF00u) | ((c2 & 0x00FF0000u) >> 16) | ((c2 & 0x000000FFu) << 16);
			p[3] = 0xFF000000u | (c3 & 0x0000FF00u) | ((c3 & 0x00FF0000u) >> 16) | ((c3 & 0x000000FFu) << 16);
		}
		for(; i < numPixels; i++, p++) {
			u32 c = *p;
			*p = 0xFF000000u | (c & 0x0000FF00u) | ((c & 0x00FF0000u) >> 16) | ((c & 0x000000FFu) << 16);
		}
	} else {
		for(; i + 4 <= numPixels; i += 4, p += 4) {
			u32 c0 = p[0], c1 = p[1], c2 = p[2], c3 = p[3];
			p[0] = (c0 & 0xFF00FF00u) | ((c0 & 0x00FF0000u) >> 16) | ((c0 & 0x000000FFu) << 16);
			p[1] = (c1 & 0xFF00FF00u) | ((c1 & 0x00FF0000u) >> 16) | ((c1 & 0x000000FFu) << 16);
			p[2] = (c2 & 0xFF00FF00u) | ((c2 & 0x00FF0000u) >> 16) | ((c2 & 0x000000FFu) << 16);
			p[3] = (c3 & 0xFF00FF00u) | ((c3 & 0x00FF0000u) >> 16) | ((c3 & 0x000000FFu) << 16);
		}
		for(; i < numPixels; i++, p++) {
			u32 c = *p;
			*p = (c & 0xFF00FF00u) | ((c & 0x00FF0000u) >> 16) | ((c & 0x000000FFu) << 16);
		}
	}
}

static void IMG_ExpandBGR24ToRGBAInPlace(byte *pixels, u32 numPixels, bool swapRB) {
	if(numPixels == 0)
		return;
	const byte *src = pixels + (numPixels - 1) * 3;
	byte *dst = pixels + (numPixels - 1) * 4;
	if(swapRB) {
		for(u32 i = 0; i < numPixels; i++, src -= 3, dst -= 4) {
			byte b = src[0];
			byte g = src[1];
			byte r = src[2];
			dst[0] = r;
			dst[1] = g;
			dst[2] = b;
			dst[3] = 255;
		}
	} else {
		for(u32 i = 0; i < numPixels; i++, src -= 3, dst -= 4) {
			byte r = src[0];
			byte g = src[1];
			byte b = src[2];
			dst[0] = r;
			dst[1] = g;
			dst[2] = b;
			dst[3] = 255;
		}
	}
}

static void IMG_ExpandGray8ToRGBAInPlace(byte *pixels, u32 numPixels) {
	if(numPixels == 0)
		return;
	const byte *src = pixels + (numPixels - 1);
	byte *dst = pixels + (numPixels - 1) * 4;
	for(u32 i = 0; i < numPixels; i++, src--, dst -= 4) {
		byte v = *src;
		dst[0] = v;
		dst[1] = v;
		dst[2] = v;
		dst[3] = 255;
	}
}

static IWICImagingFactory *IMG_CreateWICFactoryForThread(bool *outNeedCoUninit) {
	if(outNeedCoUninit)
		*outNeedCoUninit = false;
	HRESULT hrInit = CoInitializeEx(0, COINIT_MULTITHREADED);
	if(SUCCEEDED(hrInit)) {
		if(outNeedCoUninit)
			*outNeedCoUninit = true;
	} else if(hrInit != RPC_E_CHANGED_MODE) {
		return 0;
	}
	IWICImagingFactory *factory = 0;
	HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, 0, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (LPVOID*)&factory);
	if(FAILED(hr) || factory == 0) {
		static const GUID kClsidWicFactory1 = { 0x317d06e8, 0x5f24, 0x433d, { 0xbd, 0xf7, 0x79, 0xce, 0x68, 0xd8, 0xab, 0xc2 } };
		hr = CoCreateInstance(kClsidWicFactory1, 0, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (LPVOID*)&factory);
	}
	if(FAILED(hr) || factory == 0) {
		if(outNeedCoUninit && *outNeedCoUninit) {
			CoUninitialize();
			*outNeedCoUninit = false;
		}
		return 0;
	}
	return factory;
}

static bool IMG_CreateWICDecoderForExt(IWICImagingFactory *factory, IWICStream *stream, const char *ext, IWICBitmapDecoder **outDecoder) {
	*outDecoder = 0;
	const CLSID *decoderClsid = 0;
	if(ext) {
		if(!_stricmp(ext, "jpg") || !_stricmp(ext, "jpeg")) {
			decoderClsid = &CLSID_WICJpegDecoder;
		} else if(!_stricmp(ext, "png")) {
			decoderClsid = &CLSID_WICPngDecoder;
		} else if(!_stricmp(ext, "bmp")) {
			decoderClsid = &CLSID_WICBmpDecoder;
		}
	}
	if(decoderClsid) {
		IWICBitmapDecoder *dec = 0;
		if(SUCCEEDED(CoCreateInstance(*decoderClsid, 0, CLSCTX_INPROC_SERVER, IID_IWICBitmapDecoder, (LPVOID*)&dec)) && dec) {
			if(SUCCEEDED(dec->Initialize(stream, WICDecodeMetadataCacheOnDemand))) {
				*outDecoder = dec;
				return true;
			}
			dec->Release();
		}
	}
	return SUCCEEDED(factory->CreateDecoderFromStream(stream, 0, WICDecodeMetadataCacheOnDemand, outDecoder)) && (*outDecoder != 0);
}

static bool IMG_DecodeWithWICFactory(IWICImagingFactory *factory, const char *ext, const byte *buf, u32 len, byte **outData, u32 *outW, u32 *outH) {
	if(factory == 0 || buf == 0 || len == 0)
		return false;
	IWICStream *stream = 0;
	IWICBitmapDecoder *decoder = 0;
	IWICBitmapFrameDecode *frame = 0;
	IWICFormatConverter *converter = 0;
	bool ok = false;

	if(SUCCEEDED(factory->CreateStream(&stream)) && stream) {
		if(SUCCEEDED(stream->InitializeFromMemory((BYTE*)buf, (DWORD)len))) {
			if(IMG_CreateWICDecoderForExt(factory, stream, ext, &decoder) && decoder) {
				if(SUCCEEDED(decoder->GetFrame(0, &frame)) && frame) {
					UINT w = 0, h = 0;
					if(SUCCEEDED(frame->GetSize(&w, &h)) && w > 0 && h > 0) {
						u32 numPixels = (u32)w * (u32)h;
						u32 stride32 = (u32)w * 4;
						u32 totalBytes32 = stride32 * (u32)h;
						byte *pixels = (byte*)malloc(totalBytes32);
						if(pixels) {
							WICPixelFormatGUID pf;
							memset(&pf, 0, sizeof(pf));
							frame->GetPixelFormat(&pf);
							if(IsEqualGUID(pf, GUID_WICPixelFormat24bppBGR)) {
								u32 stride24 = (u32)w * 3;
								if(SUCCEEDED(frame->CopyPixels(0, stride24, stride24 * (u32)h, pixels))) {
									IMG_ExpandBGR24ToRGBAInPlace(pixels, numPixels, true);
									ok = true;
								}
							} else if(IsEqualGUID(pf, GUID_WICPixelFormat24bppRGB)) {
								u32 stride24 = (u32)w * 3;
								if(SUCCEEDED(frame->CopyPixels(0, stride24, stride24 * (u32)h, pixels))) {
									IMG_ExpandBGR24ToRGBAInPlace(pixels, numPixels, false);
									ok = true;
								}
							} else if(IsEqualGUID(pf, GUID_WICPixelFormat8bppGray)) {
								if(SUCCEEDED(frame->CopyPixels(0, (u32)w, numPixels, pixels))) {
									IMG_ExpandGray8ToRGBAInPlace(pixels, numPixels);
									ok = true;
								}
							} else if(IsEqualGUID(pf, GUID_WICPixelFormat32bppBGRA)) {
								if(SUCCEEDED(frame->CopyPixels(0, stride32, totalBytes32, pixels))) {
									IMG_SwizzleBGRAToRGBA(pixels, numPixels, false);
									ok = true;
								}
							} else if(IsEqualGUID(pf, GUID_WICPixelFormat32bppBGR)) {
								if(SUCCEEDED(frame->CopyPixels(0, stride32, totalBytes32, pixels))) {
									IMG_SwizzleBGRAToRGBA(pixels, numPixels, true);
									ok = true;
								}
							} else if(SUCCEEDED(factory->CreateFormatConverter(&converter)) && converter) {
								if(SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, 0, 0.0, WICBitmapPaletteTypeCustom))) {
									if(SUCCEEDED(converter->CopyPixels(0, stride32, totalBytes32, pixels))) {
										IMG_SwizzleBGRAToRGBA(pixels, numPixels, false);
										ok = true;
									}
								}
							}
							if(ok) {
								*outData = pixels;
								*outW = (u32)w;
								*outH = (u32)h;
							} else {
								free(pixels);
							}
						}
					}
				}
			}
		}
	}
	if(converter) converter->Release();
	if(frame) frame->Release();
	if(decoder) decoder->Release();
	if(stream) stream->Release();
	return ok;
}

static IWICImagingFactory *IMG_GetMainThreadWICFactory() {
	static IWICImagingFactory *s_mainFactory = 0;
	static bool s_triedInit = false;
	if(!s_triedInit) {
		s_triedInit = true;
		bool needUninit = false;
		s_mainFactory = IMG_CreateWICFactoryForThread(&needUninit);
	}
	return s_mainFactory;
}
#endif // _WIN32

struct imgPrefetchedEntry_s {
	str lookupKey;
	str resolvedPath;
	byte *rgbaData;
	u32 width;
	u32 height;
};

static arraySTD_c<imgPrefetchedEntry_s> g_prefetchedImages;

static bool IMG_TakePrefetchedImage(const char *fname, str &outResolvedPath, byte **outData, u32 *outW, u32 *outH) {
	if(g_prefetchedImages.size() == 0)
		return false;
	str key = IMG_MakeLookupKey(fname);
	for(u32 i = 0; i < g_prefetchedImages.size(); i++) {
		imgPrefetchedEntry_s &e = g_prefetchedImages[i];
		if(!_stricmp(e.lookupKey.c_str(), key.c_str()) || !_stricmp(e.resolvedPath.c_str(), fname)) {
			outResolvedPath = e.resolvedPath;
			*outData = e.rgbaData;
			*outW = e.width;
			*outH = e.height;
			u32 lastIdx = g_prefetchedImages.size() - 1;
			if(i != lastIdx) {
				g_prefetchedImages[i] = g_prefetchedImages[lastIdx];
			}
			g_prefetchedImages.resize(lastIdx);
			return true;
		}
	}
	return false;
}

static bool IMG_HasPrefetchedKey(const char *lookupKey) {
	for(u32 i = 0; i < g_prefetchedImages.size(); i++) {
		if(!_stricmp(g_prefetchedImages[i].lookupKey.c_str(), lookupKey))
			return true;
	}
	return false;
}

#ifdef _WIN32
struct imgDecodeJob_s {
	str lookupKey;
	str resolvedPath;
	str ext;
	byte *compressedBuf;
	u32 compressedLen;
	byte *decodedRGBA;
	u32 width;
	u32 height;
	bool ok;
};

struct imgDecodeBatch_s {
	arraySTD_c<imgDecodeJob_s> jobsStorage;
	imgDecodeJob_s *jobs;
	LONG numJobs;
	volatile LONG nextJob;
	HANDLE workers[8];
	u32 numWorkers;

	imgDecodeBatch_s() : jobs(0), numJobs(0), nextJob(0), numWorkers(0) {
		memset(workers, 0, sizeof(workers));
	}
};

static arraySTD_c<imgDecodeBatch_s*> g_activePrefetchBatches;

static DWORD WINAPI IMG_PrefetchWorkerProc(LPVOID param) {
	imgDecodeBatch_s *batch = (imgDecodeBatch_s*)param;
	bool needCoUninit = false;
	IWICImagingFactory *wicFactory = IMG_CreateWICFactoryForThread(&needCoUninit);

	for(;;) {
		LONG idx = InterlockedIncrement(&batch->nextJob) - 1;
		if(idx >= batch->numJobs)
			break;
		imgDecodeJob_s &job = batch->jobs[idx];
		job.decodedRGBA = 0;
		job.width = 0;
		job.height = 0;
		job.ok = false;

		if(!_stricmp(job.ext.c_str(), "webp")) {
			if(!IMG_LoadWEBP(job.resolvedPath.c_str(), job.compressedBuf, job.compressedLen, &job.decodedRGBA, &job.width, &job.height) && job.decodedRGBA) {
				job.ok = true;
			}
		} else if(!_stricmp(job.ext.c_str(), "iwi")) {
			// Skip wavelet-encoded IWIs in worker thread so main-thread _sm.iwi VFS lookup runs if needed
			if(job.compressedLen >= 28 && job.compressedBuf[4] != 0x06 && job.compressedBuf[4] != 0x07) {
				if(IMG_DecodeIWIBuffer(job.compressedBuf, job.compressedLen, &job.decodedRGBA, &job.width, &job.height) && job.decodedRGBA) {
					job.ok = true;
				}
			}
		} else if(!_stricmp(job.ext.c_str(), "tga")) {
			if(IMG_DecodeTGABuffer(job.compressedBuf, job.compressedLen, &job.decodedRGBA, &job.width, &job.height, 0) && job.decodedRGBA) {
				job.ok = true;
			}
		} else if(wicFactory && IMG_CanDecodeWithWIC(job.ext.c_str())) {
			if(IMG_DecodeWithWICFactory(wicFactory, job.ext.c_str(), job.compressedBuf, job.compressedLen, &job.decodedRGBA, &job.width, &job.height) && job.decodedRGBA) {
				job.ok = true;
			}
		}
	}

	if(wicFactory) {
		wicFactory->Release();
	}
	if(needCoUninit) {
		CoUninitialize();
	}
	return 0;
}

static bool IMG_BatchHasKey(const imgDecodeBatch_s *batch, const char *lookupKey) {
	if(batch == 0 || lookupKey == 0)
		return false;
	for(u32 i = 0; i < batch->jobsStorage.size(); i++) {
		if(!_stricmp(batch->jobsStorage[i].lookupKey.c_str(), lookupKey))
			return true;
	}
	return false;
}

static bool IMG_HasActiveBatchKey(const char *lookupKey) {
	for(u32 b = 0; b < g_activePrefetchBatches.size(); b++) {
		if(IMG_BatchHasKey(g_activePrefetchBatches[b], lookupKey))
			return true;
	}
	return false;
}

static void IMG_FinalizeSingleBatch(imgDecodeBatch_s *batch, bool blockWait) {
	if(batch == 0)
		return;
	if(batch->numWorkers > 0) {
		if(blockWait) {
			QIO_PROFILE_SCOPE("Image.PrefetchWait", g_core->Milliseconds);
			WaitForMultipleObjects(batch->numWorkers, batch->workers, TRUE, INFINITE);
		}
		for(u32 t = 0; t < batch->numWorkers; t++) {
			CloseHandle(batch->workers[t]);
		}
		batch->numWorkers = 0;
	}

	for(u32 i = 0; i < batch->jobsStorage.size(); i++) {
		imgDecodeJob_s &job = batch->jobsStorage[i];
		if(job.compressedBuf && g_vfs) {
			g_vfs->FS_FreeFile(job.compressedBuf);
			job.compressedBuf = 0;
		}
		if(job.ok && job.decodedRGBA) {
			if(!IMG_HasPrefetchedKey(job.lookupKey.c_str())) {
				imgPrefetchedEntry_s &e = g_prefetchedImages.pushBack();
				e.lookupKey = job.lookupKey;
				e.resolvedPath = job.resolvedPath;
				e.rgbaData = job.decodedRGBA;
				e.width = job.width;
				e.height = job.height;
			} else {
				free(job.decodedRGBA);
			}
		}
	}
	delete batch;
}

static void IMG_HarvestPrefetchBatches(bool waitAll, const char *waitForKey) {
	for(u32 b = 0; b < g_activePrefetchBatches.size(); ) {
		imgDecodeBatch_s *batch = g_activePrefetchBatches[b];
		bool mustWait = waitAll || (waitForKey != 0 && IMG_BatchHasKey(batch, waitForKey));
		bool ready = true;
		if(batch->numWorkers > 0 && !mustWait) {
			DWORD res = WaitForMultipleObjects(batch->numWorkers, batch->workers, TRUE, 0);
			ready = (res == WAIT_OBJECT_0);
		}
		if(mustWait || ready) {
			u32 lastIdx = g_activePrefetchBatches.size() - 1;
			if(b != lastIdx) {
				g_activePrefetchBatches[b] = g_activePrefetchBatches[lastIdx];
			}
			g_activePrefetchBatches.resize(lastIdx);
			IMG_FinalizeSingleBatch(batch, mustWait);
		} else {
			b++;
		}
	}
}
#endif // _WIN32

void IMG_PrefetchImages(const char * const *fnames, u32 numImages) {
#ifdef _WIN32
	if(fnames == 0 && numImages == 0) {
		IMG_HarvestPrefetchBatches(true, 0);
		for(u32 i = 0; i < g_prefetchedImages.size(); i++) {
			if(g_prefetchedImages[i].rgbaData) {
				free(g_prefetchedImages[i].rgbaData);
				g_prefetchedImages[i].rgbaData = 0;
			}
		}
		g_prefetchedImages.clear();
		return;
	}
	if(fnames == 0 || numImages == 0 || g_vfs == 0)
		return;

	// Reap any already-completed background batches without blocking in-flight ones.
	IMG_HarvestPrefetchBatches(false, 0);

	imgDecodeBatch_s *batch = new imgDecodeBatch_s();
	{
		QIO_PROFILE_SCOPE("Image.PrefetchRead", g_core->Milliseconds);
		for(u32 i = 0; i < numImages; i++) {
			const char *rawName = fnames[i];
			if(rawName == 0 || rawName[0] == 0 || rawName[0] == '(' || !_stricmp(rawName, "$whiteimage"))
				continue;
			str key = IMG_MakeLookupKey(rawName);
			if(IMG_HasPrefetchedKey(key.c_str()) || IMG_HasActiveBatchKey(key.c_str()))
				continue;
			bool duplicateInBatch = false;
			for(u32 j = 0; j < batch->jobsStorage.size(); j++) {
				if(!_stricmp(batch->jobsStorage[j].lookupKey.c_str(), key.c_str())) {
					duplicateInBatch = true;
					break;
				}
			}
			if(duplicateInBatch)
				continue;

			str resolved;
			if(!IMG_ResolveExistingVFSPath(rawName, resolved))
				continue;
			const char *ext = resolved.getExt();
			if(ext == 0 || !IMG_CanPrefetchDecode(ext))
				continue;

			byte *buf = 0;
			u32 len = g_vfs->FS_ReadFile(resolved.c_str(), (void**)&buf);
			if(buf == 0 || len == 0) {
				if(buf) g_vfs->FS_FreeFile(buf);
				continue;
			}

			imgDecodeJob_s &job = batch->jobsStorage.pushBack();
			job.lookupKey = key;
			job.resolvedPath = resolved;
			job.ext = ext;
			job.compressedBuf = buf;
			job.compressedLen = len;
			job.decodedRGBA = 0;
			job.width = 0;
			job.height = 0;
			job.ok = false;
		}
	}

	if(batch->jobsStorage.size() == 0) {
		delete batch;
		return;
	}

	// Longest-Processing-Time-First (LPT): sort largest compressed files first so 4 MB progressive JPEGs start immediately.
	for(u32 i = 1; i < batch->jobsStorage.size(); i++) {
		for(u32 j = i; j > 0 && batch->jobsStorage[j].compressedLen > batch->jobsStorage[j - 1].compressedLen; j--) {
			imgDecodeJob_s tmp = batch->jobsStorage[j - 1];
			batch->jobsStorage[j - 1] = batch->jobsStorage[j];
			batch->jobsStorage[j] = tmp;
		}
	}

	batch->jobs = batch->jobsStorage.getArray();
	batch->numJobs = (LONG)batch->jobsStorage.size();
	batch->nextJob = 0;

	SYSTEM_INFO sysInfo;
	GetSystemInfo(&sysInfo);
	u32 numProcs = (u32)sysInfo.dwNumberOfProcessors;
	// Leave one physical core (up to 2 SMT threads) free so main-thread Bullet BVH & mesh construction never stall.
	u32 numThreads = (numProcs > 3) ? (numProcs - 2) : ((numProcs > 1) ? (numProcs - 1) : 1);
	if(numThreads > 8) numThreads = 8;
	if(numThreads > batch->jobsStorage.size()) numThreads = batch->jobsStorage.size();

	for(u32 t = 0; t < numThreads; t++) {
		HANDLE h = CreateThread(0, 0, IMG_PrefetchWorkerProc, batch, 0, 0);
		if(h) {
			batch->workers[batch->numWorkers++] = h;
		}
	}
	if(batch->numWorkers == 0) {
		IMG_PrefetchWorkerProc(batch);
		IMG_FinalizeSingleBatch(batch, false);
	} else {
		g_activePrefetchBatches.push_back(batch);
	}
#endif // _WIN32
}

const char *IMG_LoadImageInternal( const char *fname, byte **imageData, u32 *width, u32 *height ) {
	*imageData = 0;
	*width = 0;
	*height = 0;

	if(fname == 0 || fname[0] == 0)
		return 0;
	str normalizedInput = fname;
	IMG_NormalizeSlashes(normalizedInput);

	// for MoHAA .urc
	if(!stricmp(normalizedInput.c_str(),"$whiteimage")) {
		u32 size = 16;
		*width = size;
		*height = size;
		IMG_CreateColorImage(1,1,1,imageData,size);
		return fname;
	}
	// support single-color images, like in the Radiant editor
	float r, g, b;
	if(normalizedInput[0] == '(' && sscanf(normalizedInput.c_str(),"(%f %f %f)",&r,&g,&b)==3) {
		u32 size = 16;
		*width = size;
		*height = size;
		IMG_CreateColorImage(r,g,b,imageData,size);
		return fname;
	}

#ifdef _WIN32
	if(g_activePrefetchBatches.size() > 0) {
		str lookupKey = IMG_MakeLookupKey(normalizedInput.c_str());
		IMG_HarvestPrefetchBatches(false, lookupKey.c_str());
	}
#endif

	str prefetchedPath;
	if(IMG_TakePrefetchedImage(normalizedInput.c_str(), prefetchedPath, imageData, width, height)) {
		strncpy(lastValidFName, prefetchedPath.c_str(), sizeof(lastValidFName) - 1);
		lastValidFName[sizeof(lastValidFName) - 1] = 0;
		return lastValidFName;
	}

	str profileLoadName, profileReadName;
	if(QioProfileEnabled()) {
		profileLoadName = "Image.Load ";
		profileLoadName.append(normalizedInput.c_str());
		profileReadName = "Image.FindRead ";
		profileReadName.append(normalizedInput.c_str());
	}
	QIO_PROFILE_SCOPE(profileLoadName.c_str(), g_core->Milliseconds);

	str s = normalizedInput;
	s.defaultExtension("tga");

	byte *buf = 0;
	u32 len = 0;
	{
		// Probe existence before reading so missing textures do not try 9 archive reads unless needed.
		QIO_PROFILE_SCOPE(profileReadName.c_str(), g_core->Milliseconds);
		if(g_vfs->FS_FileExists(s)) {
			len = g_vfs->FS_ReadFile(s,(void**)&buf);
		}
		if(buf == 0) {
			for(u32 i = 0; i < img_numSupportedImageTypes; i++) {
				imgType_s *t = &img_types[i];
				s.setExtension(t->ext);
				if(g_vfs->FS_FileExists(s)) {
					len = g_vfs->FS_ReadFile(s,(void**)&buf);
					if(buf)
						break;
				}
			}
		}
	}
	if(buf == 0) {
		if(IMG_TryLoadCoD2CubemapFaceIWI(fname, imageData, width, height, lastValidFName, sizeof(lastValidFName))) {
			return lastValidFName;
		}
		return 0; // cannot open image file
	}

	const char *ext = s.getExt();
	str profileDecodeName;
	if(QioProfileEnabled()) {
		profileDecodeName = "Image.Decode ";
		profileDecodeName.append(s.c_str());
	}
	// Includes format decoding, RGBA conversion/copy, and decoder cleanup.
	QIO_PROFILE_SCOPE(profileDecodeName.c_str(), g_core->Milliseconds);

	if(1 && !_stricmp(ext,"tga")) {
		// devil tga loader swaps colors....
		IMG_LoadTGA( s, imageData, buf, len, width, height ); 
		g_vfs->FS_FreeFile(buf);
		strncpy(lastValidFName,s.c_str(),sizeof(lastValidFName)-1);
		lastValidFName[sizeof(lastValidFName)-1] = 0;
		return lastValidFName;
	}
#ifdef IMAGE_USE_VTF_LIB
	if(1 && !_stricmp(ext,"vtf")) {
		// we have a better loader for vtf...
		// Devil VTF loader cant load SOME OF vtf types
		IMG_LoadVTF(s,buf,len,imageData,width,height);
		g_vfs->FS_FreeFile(buf);
		strncpy(lastValidFName,s.c_str(),sizeof(lastValidFName)-1);
		lastValidFName[sizeof(lastValidFName)-1] = 0;
		return lastValidFName;
	}
#endif // IMAGE_USE_VTF_LIB
	if(!stricmp(ext,"webp")) {
		IMG_LoadWEBP(s,buf,len,imageData,width,height);
		g_vfs->FS_FreeFile(buf);
		strncpy(lastValidFName,s.c_str(),sizeof(lastValidFName)-1);
		lastValidFName[sizeof(lastValidFName)-1] = 0;
		return lastValidFName;
	}
	if(!_stricmp(ext,"iwi")) {
		IMG_LoadIWI(s,buf,len,imageData,width,height);
		g_vfs->FS_FreeFile(buf);
		if(*imageData == 0) {
			return 0;
		}
		strncpy(lastValidFName,s.c_str(),sizeof(lastValidFName)-1);
		lastValidFName[sizeof(lastValidFName)-1] = 0;
		return lastValidFName;
	}
#ifdef _WIN32
	if(IMG_CanDecodeWithWIC(ext)) {
		IWICImagingFactory *wicFactory = IMG_GetMainThreadWICFactory();
		if(wicFactory && IMG_DecodeWithWICFactory(wicFactory, ext, buf, len, imageData, width, height)) {
			g_vfs->FS_FreeFile(buf);
			strncpy(lastValidFName,s.c_str(),sizeof(lastValidFName)-1);
			lastValidFName[sizeof(lastValidFName)-1] = 0;
			return lastValidFName;
		}
	}
#endif // _WIN32

    ILuint ilTexture;
    ilGenImages(1, &ilTexture);
    ilBindImage(ilTexture);


	int type = ILTypeForExt(ext); // get IL_***
	//g_core->Print("Calling ilLoadL for %s with len %i\n",s.c_str(),len);
	ILboolean done = 0;
	done = ilLoadL(type,buf,len);
	//g_core->Print("result %i\n",done);
	g_vfs->FS_FreeFile(buf);
	if(!done) {
		ilBindImage(0);
		ilDeleteImages(1, &ilTexture);
		g_core->RedWarning("IMG_LoadImageInternal: error while reading image file %s\n",s.c_str());
		return 0;
	}
	strcpy(lastValidFName,s.c_str());
	*width = ilGetInteger(IL_IMAGE_WIDTH);
	*height = ilGetInteger(IL_IMAGE_HEIGHT);
	int d = ilGetInteger(IL_IMAGE_BPP);
	if(d!=4) {
		d = 4;
		ilConvertImage(IL_RGBA, IL_UNSIGNED_BYTE);
	}
	u32 numImageBytes = (*width) * (*height) * (d);
	*imageData = (unsigned char*)malloc(numImageBytes);
	if(*imageData == 0) {
		g_core->RedWarning("IMG_LoadImageInternal: malloc failed for %i bytes (image %s)\n",numImageBytes,lastValidFName);
		*width = 0;
		*height = 0;
	} else {
		memcpy(*imageData, ilGetData(), numImageBytes);
	}
    ilBindImage(0);
    ilDeleteImages(1, &ilTexture);
	return lastValidFName;
}