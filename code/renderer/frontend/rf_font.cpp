/*
============================================================================
Copyright (C) 2016 V.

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
// rf_font.cpp
#include <shared/hashTableTemplate.h>
#include <shared/str.h>
#include <shared/parser.h>
#include <shared/rect.h>
#include <shared/colorTable.h>
#include <api/vfsAPI.h>
#include <api/coreAPI.h>
#include <api/rAPI.h>
#include <api/rbAPI.h>
#include <api/fontAPI.h>
#include <api/mtrAPI.h>
#include <api/materialSystemAPI.h>
#include <shared/textureAllocator.h>

#include <ft2build.h>
#include FT_FREETYPE_H
#pragma comment(lib,"freetype.lib")

FT_Library rf_ft;

class fontBase_c : public fontAPI_i {
	const str name;
	fontBase_c *hashNext;
protected:
	bool bIsValid;
public:
	fontBase_c(const char *s) : name(s), hashNext(0), bIsValid(false) {
	}
	virtual ~fontBase_c() {
	}
	virtual const char *getName() const {
		return name;
	}
	void setupColourCode(int c) const {
		const float *f = g_color_table[ColorIndex(c)];
		rf->set2DColor(f);
	}
	const char *checkForColourCode(const char *p, bool &outChangedColor) const {
		while (p[0] == '^' && p[1] && p[1] != '^') {
			p++;
			char colourCode = *p;
			p++;
			setupColourCode(colourCode);
			outChangedColor = true;
		}
		return p;
	}
	static const char *skipColourCodes(const char *p) {
		while (p[0] == '^' && p[1] && p[1] != '^') {
			p += 2;
		}
		return p;
	}
	void setHashNext(fontBase_c *fb) {
		hashNext = fb;
	}
	fontBase_c *getHashNext() {
		return hashNext;
	}
	bool isValid() const {
		return bIsValid;
	}
};

class fontRitual_c : public fontBase_c {
	int indirections[256];
	rect_c rects[256];
	float height;
	float aspect;
	mtrAPI_i *mat;
public:
	fontRitual_c(const char *s) : fontBase_c(s), height(16.f), aspect(1.f), mat(0) {
		for (int i = 0; i < 256; i++) {
			indirections[i] = -1;
		}
		str path = "fonts/";
		path.append(getName());
		path.append(".RitualFont");
		parser_c p;
		if (p.openFile(path)) {
			g_core->RedWarning("fontRitual_c::fontRitual_c: failed to open %s\n", path.c_str());
			bIsValid = false;
			return;
		}
		p.atWord("RitFont");
		str matName = "gfx/fonts/";
		matName.append(getName());
		mat = g_ms->registerMaterial(matName);
		while (p.atEOF() == false) {
			if (p.atWord("height")) {
				height = p.getFloat();
			} else if (p.atWord("aspect")) {
				aspect = p.getFloat();
			} else if (p.atWord("indirections")) {
				if (!p.atChar('{')) {
					g_core->RedWarning("Expected '{' after indirections token for ritualfont %s, found %s\n",
						getName(), p.getToken());
					bIsValid = false;
					return;
				}
				for (u32 i = 0; i < 256; i++) {
					indirections[i] = p.getInteger();
				}
				if (!p.atChar('}')) {
					g_core->RedWarning("Expected '}' at the end of indirections block for ritualfont %s, found %s\n",
						getName(), p.getToken());
					bIsValid = false;
					return;
				}
			} else if (p.atWord("locations")) {
				p.atChar('{');
				for (int i = 0; i < 256; i++) {
					if (!p.atChar('{')) {
						g_core->RedWarning("Expected '{' to follow location %i of ritualfont %s, found %s\n",
							i, getName(), p.getToken());
						bIsValid = false;
						return;
					}
					rects[i].setMinX(p.getFloat());
					rects[i].setMinY(p.getFloat());
					rects[i].setW(p.getFloat());
					rects[i].setH(p.getFloat());
					if (!p.atChar('}')) {
						g_core->RedWarning("Expected '}' after location %i of ritualfont %s, found %s\n",
							i, getName(), p.getToken());
						bIsValid = false;
						return;
					}
				}
				p.atChar('}');
			} else {
				p.getToken();
			}
		}
		if (height <= 0.f) {
			height = 16.f;
		}
		if (aspect <= 0.001f) {
			aspect = 1.f;
		}
		bIsValid = (mat != 0);
	}
	virtual float getStringWidth(const char *s) const {
		if (!bIsValid || !s) {
			return 0.f;
		}
		float totalW = 0.f;
		const char *p = s;
		while (*p) {
			p = skipColourCodes(p);
			if (!p || !*p) {
				break;
			}
			unsigned char uc = (unsigned char)*p;
			if (uc == '\n' || uc == '\r') {
				break;
			}
			int ch = indirections[uc];
			if (ch >= 0 && ch < 256) {
				totalW += rects[ch].getW() + 1.f;
			} else if (uc == ' ') {
				totalW += height * 0.35f;
			}
			p++;
		}
		return totalW;
	}
	virtual float getStringHeight(const char *s) const {
		return height;
	}
	virtual float drawChar(float x, float y, char s, float sx = 1.f, float sy = 1.f) const {
		if (!bIsValid || !mat) {
			return 0.f;
		}
		unsigned char uc = (unsigned char)s;
		int ch = indirections[uc];
		if (ch < 0 || ch >= 256) {
			if (uc == ' ') {
				return height * 0.35f * sx;
			}
			return 0.f;
		}
		const float texW = 256.f;
		const float texH = 256.f / aspect;
		const rect_c &r = rects[ch];
		const float gw = r.getW() * sx;
		const float gh = r.getH() * sy;
		if (uc != ' ' && gw > 0.f && gh > 0.f) {
			float s0 = r.getX() / texW;
			float t0 = r.getY() / texH;
			float s1 = r.getMaxX() / texW;
			float t1 = r.getMaxY() / texH;
			rf->drawStretchPic(x, y, gw, gh, s0, t0, s1, t1, mat);
		}
		return (r.getW() + 1.f) * sx;
	}
	virtual void drawString(float x, float y, const char *s, float scaleX = 1.f, float scaleY = 1.f, bool bUseColourCodes = true) const {
		if (!bIsValid || !s) {
			return;
		}
		const char *p = s;
		float nowX = x;
		float nowY = y;
		bool changedColor = false;
		while (*p) {
			if (bUseColourCodes) {
				p = checkForColourCode(p, changedColor);
				if (p == 0 || *p == 0) {
					break;
				}
			}
			if (*p == '\n') {
				nowX = x;
				nowY += height * scaleY;
				p++;
				continue;
			}
			if (*p == '\r') {
				p++;
				continue;
			}
			nowX += drawChar(nowX, nowY, *p, scaleX, scaleY);
			p++;
		}
		if (changedColor) {
			rf->set2DColor(0);
		}
	}
};

// Quake 3 / Team Arena / RTCW binary fontInfo_t (.dat) format (20,548 bytes)
struct q3DatGlyphInfo_s {
	int height;
	int top;
	int bottom;
	int pitch;
	int xSkip;
	int imageWidth;
	int imageHeight;
	float s;
	float t;
	float s2;
	float t2;
	int glyphHandle;
	char shaderName[32];
};

struct q3DatFontInfo_s {
	q3DatGlyphInfo_s glyphs[256];
	float glyphScale;
	char name[64];
};

// Call of Duty 1 extended binary fontInfo_t (.dat) format (20,552 bytes)
struct cod1DatGlyphInfo_s {
	int height;
	int pitch;
	float top;
	float left;
	float xSkip;
	int imageWidth;
	int imageHeight;
	float s;
	float t;
	float s2;
	float t2;
	int glyphHandle;
	char shaderName[32];
};

struct cod1DatFontInfo_s {
	cod1DatGlyphInfo_s glyphs[256];
	float glyphScale;
	float maxHeight;
	char name[64];
};

class fontQuake3Dat_c : public fontBase_c {
	q3DatFontInfo_s info;
	float glyphTop[256];
	float glyphLeft[256];
	float glyphXSkip[256];
	mtrAPI_i *glyphMats[256];
	float maxTop;
	int maxHeight;
public:
	fontQuake3Dat_c(const char *s, const q3DatFontInfo_s &srcInfo, const float *customXSkip = 0, const float *customTop = 0, const float *customLeft = 0)
		: fontBase_c(s), info(srcInfo), maxTop(0.f), maxHeight(0) {
		if (info.glyphScale <= 0.001f || info.glyphScale > 64.f) {
			info.glyphScale = 1.f;
		}
		for (int i = 0; i < 256; i++) {
			glyphTop[i] = customTop ? customTop[i] : float(info.glyphs[i].top);
			glyphLeft[i] = customLeft ? customLeft[i] : 0.f;
			glyphXSkip[i] = customXSkip ? customXSkip[i] : float(info.glyphs[i].xSkip);
			info.glyphs[i].shaderName[sizeof(info.glyphs[i].shaderName) - 1] = 0;
			if (info.glyphs[i].shaderName[0]) {
				glyphMats[i] = g_ms->registerMaterial(info.glyphs[i].shaderName);
			} else {
				glyphMats[i] = 0;
			}
			if (i >= 32 && i < 127) {
				if (glyphTop[i] > maxTop) {
					maxTop = glyphTop[i];
				}
				if (info.glyphs[i].height > maxHeight) {
					maxHeight = info.glyphs[i].height;
				}
			}
		}
		if (maxTop <= 0.f) {
			maxTop = 16.f;
		}
		if (maxHeight <= 0) {
			maxHeight = (int)maxTop;
		}
		bIsValid = true;
	}
	virtual float getStringWidth(const char *s) const {
		if (!bIsValid || !s) {
			return 0.f;
		}
		float totalW = 0.f;
		const char *p = s;
		while (*p) {
			p = skipColourCodes(p);
			if (!p || !*p) {
				break;
			}
			unsigned char uc = (unsigned char)*p;
			if (uc == '\n' || uc == '\r') {
				break;
			}
			totalW += glyphXSkip[uc] * info.glyphScale;
			p++;
		}
		return totalW;
	}
	virtual float getStringHeight(const char *s) const {
		return float(maxHeight) * info.glyphScale;
	}
	virtual float drawChar(float x, float y, char ch, float sx = 1.f, float sy = 1.f) const {
		if (!bIsValid) {
			return 0.f;
		}
		unsigned char uc = (unsigned char)ch;
		const q3DatGlyphInfo_s &gl = info.glyphs[uc];
		const float adjX = info.glyphScale * sx;
		const float adjY = info.glyphScale * sy;
		if (uc != ' ' && glyphMats[uc] && gl.imageWidth > 0 && gl.imageHeight > 0) {
			float gx = x + glyphLeft[uc] * adjX;
			float gy = y + (maxTop - glyphTop[uc]) * adjY;
			float gw = float(gl.imageWidth) * adjX;
			float gh = float(gl.imageHeight) * adjY;
			rf->drawStretchPic(gx, gy, gw, gh, gl.s, gl.t, gl.s2, gl.t2, glyphMats[uc]);
		}
		return glyphXSkip[uc] * adjX;
	}
	virtual void drawString(float x, float y, const char *s, float sx = 1.f, float sy = 1.f, bool bUseColourCodes = true) const {
		if (!bIsValid || !s) {
			return;
		}
		const char *p = s;
		float nowX = x;
		float nowY = y;
		bool changedColor = false;
		const float lineStep = float(maxHeight + 4) * info.glyphScale * sy;
		while (*p) {
			if (bUseColourCodes) {
				p = checkForColourCode(p, changedColor);
				if (p == 0 || *p == 0) {
					break;
				}
			}
			if (*p == '\n') {
				nowX = x;
				nowY += lineStep;
				p++;
				continue;
			}
			if (*p == '\r') {
				p++;
				continue;
			}
			nowX += drawChar(nowX, nowY, *p, sx, sy);
			p++;
		}
		if (changedColor) {
			rf->set2DColor(0);
		}
	}
};

struct glyphInfo_s {
	float width;
	float rows;
	float left;
	float top;
	long advance_x;
	long advance_y;
	u32 sizes[2]; // = { width, rows }
	u32 pos[2];
	float s0, s1;
	float t0, t1;
};

class image8bit_c {
	byte *data;
	u32 w, h;
public:
	image8bit_c() : data(0), w(0), h(0) {
	}
	~image8bit_c() {
		if (data) {
			free(data);
		}
	}
	void setSize(u32 newSize) {
		w = h = newSize;
		data = (byte*)malloc(newSize * newSize);
		memset(data, 0, newSize * newSize);
	}
	void setSubImage(u32 x, u32 y, u32 inW, u32 inH, const byte *ptr) {
		for (u32 i = 0; i < inW; i++) {
			for (u32 j = 0; j < inH; j++) {
				u32 inIndex = inW * j + i;
				u32 outIndex = w * (y + j) + x + i;
				data[outIndex] = ptr[inIndex];
			}
		}
	}
	const byte *getData() const {
		return data;
	}
	u32 getW() const {
		return w;
	}
	u32 getH() const {
		return h;
	}
};

class fontFreeType_c : public fontBase_c {
	glyphInfo_s glyphs[256];
	mtrAPI_i *mat;
	float maxHeight;
public:
	fontFreeType_c(const char *s, FT_Face face) : fontBase_c(s), mat(0), maxHeight(0.f) {
		memset(glyphs, 0, sizeof(glyphs));
		FT_Set_Pixel_Sizes(face, 0, 14);

		FT_GlyphSlot g = face->glyph;
		maxHeight = 0;

		for (u32 i = 0; i < 128; i++) {
			char ch = (char)i;
			if (ch == '\r') {
				continue;
			}
			if (FT_Load_Char(face, ch, FT_LOAD_RENDER))
				continue;

			glyphInfo_s &gl = glyphs[i];
			gl.width = (float)g->bitmap.width;
			gl.rows = (float)g->bitmap.rows;
			gl.left = (float)g->bitmap_left;
			gl.top = (float)g->bitmap_top;
			gl.advance_x = g->advance.x;
			gl.advance_y = g->advance.y;
			gl.sizes[0] = (u32)gl.width;
			gl.sizes[1] = (u32)gl.rows;

			if (gl.rows > maxHeight) {
				maxHeight = gl.rows;
			}
		}

		textureAllocator_c allocator;
		bool bFailed;
		u32 textureSize;
		for (textureSize = 128; textureSize <= 1024; textureSize *= 2) {
			bFailed = false;
			allocator.setupTextureSize(textureSize);
			for (u32 i = 0; i < 128 && !bFailed; i++) {
				if ((char)i == '\r') {
					continue;
				}
				glyphInfo_s &gl = glyphs[i];
				if (allocator.allocTextureBlock(gl.sizes, gl.pos)) {
					bFailed = true;
					break;
				}
			}
			if (!bFailed) {
				break;
			}
		}

		image8bit_c imgData;
		imgData.setSize(textureSize);

		for (u32 i = 0; i < 128; i++) {
			char ch = (char)i;
			if (ch == '\r') {
				continue;
			}
			if (FT_Load_Char(face, ch, FT_LOAD_RENDER))
				continue;

			glyphInfo_s &gl = glyphs[i];
			imgData.setSubImage(gl.pos[0], gl.pos[1], gl.sizes[0], gl.sizes[1], g->bitmap.buffer);

			gl.s1 = float(gl.pos[0] + gl.sizes[0]) / float(textureSize);
			gl.s0 = float(gl.pos[0]) / float(textureSize);
			gl.t0 = float(gl.pos[1]) / float(textureSize);
			gl.t1 = float(gl.pos[1] + gl.sizes[1]) / float(textureSize);
		}
		g_ms->createTexture(getName(), imgData.getW(), imgData.getH(), imgData.getData(), 1);
		mat = g_ms->registerMaterial(getName());
		if (maxHeight <= 0.f) {
			maxHeight = 14.f;
		}
		bIsValid = true;
	}
	virtual float drawChar(float x, float y, char ch, float sx = 1.f, float sy = 1.f) const {
		unsigned char uc = (unsigned char)ch;
		const glyphInfo_s &gl = glyphs[uc];

		float w = gl.width * sx;
		float h = gl.rows * sy;
		float x2 = x + gl.left * sx;
		float y2 = y + (maxHeight - gl.top) * sy;

		if (w > 0.f && h > 0.f) {
			rf->drawStretchPic(x2, y2, w, h, gl.s0, gl.t0, gl.s1, gl.t1, mat);
		}
		return float(gl.advance_x >> 6) * sx;
	}
	virtual float getStringWidth(const char *s) const {
		if (!s) {
			return 0.f;
		}
		const char *p = s;
		float nowX = 0.f;
		while (*p) {
			p = skipColourCodes(p);
			if (!p || !*p) {
				break;
			}
			unsigned char uc = (unsigned char)*p;
			if (uc == '\n' || uc == '\r') {
				break;
			}
			const glyphInfo_s &gl = glyphs[uc];
			nowX += float(gl.advance_x >> 6);
			p++;
		}
		return nowX;
	}
	virtual float getStringHeight(const char *s) const {
		return maxHeight;
	}
	virtual void drawString(float x, float y, const char *s, float sx = 1.f, float sy = 1.f, bool bUseColourCodes = true) const {
		if (!s) {
			return;
		}
		const char *p = s;
		float nowX = x;
		float nowY = y;
		bool changedColor = false;
		while (*p) {
			if (bUseColourCodes) {
				p = checkForColourCode(p, changedColor);
				if (p == 0 || *p == 0) {
					break;
				}
			}
			if (*p == '\n') {
				nowX = x;
				nowY += (maxHeight + 2.f) * sy;
				p++;
				continue;
			}
			if (*p == '\r') {
				p++;
				continue;
			}
			nowX += drawChar(nowX, nowY, *p, sx, sy);
			p++;
		}
		if (changedColor) {
			rf->set2DColor(0);
		}
	}
};

class fontBad_c : public fontBase_c {
public:
	fontBad_c(const char *s) : fontBase_c(s) {
		bIsValid = false;
	}
	virtual float drawChar(float x, float y, char ch, float sx = 1.f, float sy = 1.f) const {
		return 0.f;
	}
	virtual float getStringWidth(const char *s) const {
		return 0.f;
	}
	virtual float getStringHeight(const char *s) const {
		return 0.f;
	}
	virtual void drawString(float x, float y, const char *s, float sx = 1.f, float sy = 1.f, bool bUseColourCodes = true) const {
	}
};

static hashTableTemplateExt_c<fontBase_c> rf_fonts;

struct cod2BinaryGlyph_s {
	bool present;
	signed char x0;
	signed char y0;
	byte dx;
	byte pixelWidth;
	byte pixelHeight;
	float s0, t0, s1, t1;
};

class fontCoD2_c : public fontBase_c {
	cod2BinaryGlyph_s glyphs[256];
	mtrAPI_i *atlasMat;
	int pixelHeight;
	int maxAscent;
	float glyphScale;

	static u16 readU16LE(const byte *p) {
		return (u16)(p[0] | (p[1] << 8));
	}
	static u32 readU32LE(const byte *p) {
		return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
	}
	static float readF32LE(const byte *p) {
		u32 bits = readU32LE(p);
		float f = 0.f;
		memcpy(&f, &bits, sizeof(float));
		return f;
	}
public:
	fontCoD2_c(const char *logicalName, const byte *buf, u32 len)
		: fontBase_c(logicalName), atlasMat(0), pixelHeight(16), maxAscent(13), glyphScale(3.f) {
		memset(glyphs, 0, sizeof(glyphs));
		bIsValid = false;
		if (!buf || len < 32 || len > 65536) {
			return;
		}
		u32 fontNameOfs = readU32LE(buf + 0);
		u32 pixH = readU32LE(buf + 4);
		u32 glyphCount = readU32LE(buf + 8);
		u32 matNameOfs = readU32LE(buf + 12);
		if (pixH == 0 || pixH > 128 || glyphCount == 0 || glyphCount > 1024) {
			return;
		}
		u32 tableEnd = 16u + glyphCount * 24u;
		if (tableEnd > len || fontNameOfs < tableEnd || fontNameOfs >= len || matNameOfs < tableEnd || matNameOfs >= len) {
			return;
		}
		u32 matEnd = matNameOfs;
		while (matEnd < len && buf[matEnd] != 0) {
			matEnd++;
		}
		if (matEnd >= len || matEnd == matNameOfs) {
			return;
		}
		str matPath;
		matPath.setFromTo((const char *)(buf + matNameOfs), (const char *)(buf + matEnd));
		atlasMat = g_ms ? g_ms->registerMaterial(matPath.c_str()) : 0;
		if (!atlasMat) {
			return;
		}

		pixelHeight = (int)pixH;
		glyphScale = 48.0f / float(pixelHeight);
		maxAscent = 0;

		for (u32 i = 0; i < glyphCount; i++) {
			const byte *rec = buf + 16u + i * 24u;
			u16 letter = readU16LE(rec + 0);
			if (letter >= 256) {
				continue;
			}
			cod2BinaryGlyph_s &g = glyphs[letter];
			g.present = true;
			g.x0 = (signed char)rec[2];
			g.y0 = (signed char)rec[3];
			g.dx = rec[4];
			g.pixelWidth = rec[5];
			g.pixelHeight = rec[6];
			g.s0 = readF32LE(rec + 8);
			g.t0 = readF32LE(rec + 12);
			g.s1 = readF32LE(rec + 16);
			g.t1 = readF32LE(rec + 20);
			if (letter >= 32 && letter < 127 && -int(g.y0) > maxAscent) {
				maxAscent = -int(g.y0);
			}
		}
		if (maxAscent <= 0) {
			maxAscent = pixelHeight;
		}
		bIsValid = true;
	}

	virtual float getStringWidth(const char *s) const {
		if (!bIsValid || !s) {
			return 0.f;
		}
		float totalW = 0.f;
		const char *p = s;
		while (*p) {
			p = skipColourCodes(p);
			if (!p || !*p) {
				break;
			}
			unsigned char uc = (unsigned char)*p;
			if (uc == '\n' || uc == '\r') {
				break;
			}
			const cod2BinaryGlyph_s &g = glyphs[uc];
			totalW += float(g.present ? g.dx : (pixelHeight >> 1)) * glyphScale;
			p++;
		}
		return totalW;
	}

	virtual float getStringHeight(const char *s) const {
		return float(pixelHeight) * glyphScale;
	}

	virtual float drawChar(float x, float y, char ch, float sx = 1.f, float sy = 1.f) const {
		if (!bIsValid || !atlasMat) {
			return 0.f;
		}
		unsigned char uc = (unsigned char)ch;
		const cod2BinaryGlyph_s &g = glyphs[uc];
		const float adjX = glyphScale * sx;
		const float adjY = glyphScale * sy;
		if (!g.present) {
			return float(pixelHeight >> 1) * adjX;
		}
		if (uc != ' ' && g.pixelWidth > 0 && g.pixelHeight > 0) {
			float gx = x + float(g.x0) * adjX;
			float gy = y + float(maxAscent + int(g.y0)) * adjY;
			float gw = float(g.pixelWidth) * adjX;
			float gh = float(g.pixelHeight) * adjY;
			rf->drawStretchPic(gx, gy, gw, gh, g.s0, g.t0, g.s1, g.t1, atlasMat);
		}
		return float(g.dx) * adjX;
	}

	virtual void drawString(float x, float y, const char *s, float sx = 1.f, float sy = 1.f, bool bUseColourCodes = true) const {
		if (!bIsValid || !s) {
			return;
		}
		const char *p = s;
		float nowX = x;
		float nowY = y;
		bool changedColor = false;
		const float lineStep = float(pixelHeight + 3) * glyphScale * sy;
		while (*p) {
			if (bUseColourCodes) {
				p = checkForColourCode(p, changedColor);
				if (p == 0 || *p == 0) {
					break;
				}
			}
			if (*p == '\n') {
				nowX = x;
				nowY += lineStep;
				p++;
				continue;
			}
			if (*p == '\r') {
				p++;
				continue;
			}
			nowX += drawChar(nowX, nowY, *p, sx, sy);
			p++;
		}
		if (changedColor) {
			rf->set2DColor(0);
		}
	}
};

static fontBase_c *RF_TryLoadCoD2FontFile(const char *logicalName, const char *fontPath) {
	if (!g_vfs || !fontPath || !fontPath[0] || !g_vfs->FS_FileExists(fontPath)) {
		return 0;
	}
	byte *buf = 0;
	int len = g_vfs->FS_ReadFile(fontPath, (void **)&buf);
	if (!buf || len < 32 || len > 65536) {
		if (buf) g_vfs->FS_FreeFile(buf);
		return 0;
	}
	fontCoD2_c *f = new fontCoD2_c(logicalName, buf, (u32)len);
	g_vfs->FS_FreeFile(buf);
	if (!f->isValid()) {
		delete f;
		return 0;
	}
	g_core->Print("RF_RegisterFont: loaded CoD2 font %s from %s\n", logicalName, fontPath);
	return f;
}

static fontBase_c *RF_TryResolveCoD2FontCandidates(const char *name) {
	if (!name || !name[0]) {
		return 0;
	}
	const char *mappedPath = 0;
	if (!_stricmp(name, "ui_small") || !_stricmp(name, "fonts/smallFont") || !_stricmp(name, "smallFont")) {
		mappedPath = "fonts/smallFont";
	} else if (!_stricmp(name, "ui_big") || !_stricmp(name, "fonts/bigFont") || !_stricmp(name, "bigFont")) {
		mappedPath = "fonts/bigFont";
	} else if (!_stricmp(name, "ui_bold") || !_stricmp(name, "ui_handwriting") || !_stricmp(name, "fonts/boldFont") || !_stricmp(name, "boldFont")) {
		mappedPath = "fonts/boldFont";
	} else if (!_stricmp(name, "ui_extrabig") || !_stricmp(name, "fonts/extraBigFont") || !_stricmp(name, "extraBigFont")) {
		mappedPath = "fonts/extraBigFont";
	} else if (!_stricmp(name, "ui_console") || !_stricmp(name, "fonts/consoleFont") || !_stricmp(name, "consoleFont")) {
		mappedPath = "fonts/consoleFont";
	} else if (!_stricmp(name, "ui_normal") || !_stricmp(name, "ui_default") || !_stricmp(name, "fonts/normalFont") || !_stricmp(name, "normalFont") || !_stricmp(name, "fonts/normal") || !_stricmp(name, "normal")) {
		mappedPath = "fonts/normalFont";
	}
	if (mappedPath) {
		fontBase_c *loaded = RF_TryLoadCoD2FontFile(name, mappedPath);
		if (loaded) {
			return loaded;
		}
	}
	if (!_strnicmp(name, "fonts/", 6)) {
		fontBase_c *loaded = RF_TryLoadCoD2FontFile(name, name);
		if (loaded) {
			return loaded;
		}
	}
	return 0;
}

static fontBase_c *RF_TryLoadQuake3DatFont(const char *logicalName, const char *datPath) {
	byte *buf = 0;
	int len = g_vfs->FS_ReadFile(datPath, (void**)&buf);
	if (len == (int)sizeof(q3DatFontInfo_s) && buf != 0) {
		q3DatFontInfo_s info;
		memcpy(&info, buf, sizeof(info));
		g_vfs->FS_FreeFile(buf);
		g_core->Print("RF_RegisterFont: loaded Q3/RTCW font %s from %s\n", logicalName, datPath);
		return new fontQuake3Dat_c(logicalName, info);
	}
	if (len == (int)sizeof(cod1DatFontInfo_s) && buf != 0) {
		cod1DatFontInfo_s cod1;
		memcpy(&cod1, buf, sizeof(cod1));
		g_vfs->FS_FreeFile(buf);

		q3DatFontInfo_s adapted;
		memset(&adapted, 0, sizeof(adapted));
		float xSkips[256];
		float tops[256];
		float lefts[256];
		for (int i = 0; i < 256; i++) {
			adapted.glyphs[i].height = cod1.glyphs[i].height;
			adapted.glyphs[i].top = (int)cod1.glyphs[i].top;
			adapted.glyphs[i].bottom = 0;
			adapted.glyphs[i].pitch = cod1.glyphs[i].pitch;
			adapted.glyphs[i].xSkip = (int)cod1.glyphs[i].xSkip;
			tops[i] = cod1.glyphs[i].top;
			lefts[i] = cod1.glyphs[i].left;
			xSkips[i] = cod1.glyphs[i].xSkip;
			adapted.glyphs[i].imageWidth = cod1.glyphs[i].imageWidth;
			adapted.glyphs[i].imageHeight = cod1.glyphs[i].imageHeight;
			adapted.glyphs[i].s = cod1.glyphs[i].s;
			adapted.glyphs[i].t = cod1.glyphs[i].t;
			adapted.glyphs[i].s2 = cod1.glyphs[i].s2;
			adapted.glyphs[i].t2 = cod1.glyphs[i].t2;
			adapted.glyphs[i].glyphHandle = cod1.glyphs[i].glyphHandle;
			memcpy(adapted.glyphs[i].shaderName, cod1.glyphs[i].shaderName, sizeof(adapted.glyphs[i].shaderName));
		}
		adapted.glyphScale = cod1.glyphScale;
		memcpy(adapted.name, cod1.name, sizeof(adapted.name));
		g_core->Print("RF_RegisterFont: loaded CoD1 font %s from %s\n", logicalName, datPath);
		return new fontQuake3Dat_c(logicalName, adapted, xSkips, tops, lefts);
	}
	if (buf) {
		g_vfs->FS_FreeFile(buf);
	}
	return 0;
}

static fontBase_c *RF_TryResolveQuake3FontCandidates(const char *name) {
	if (!name || !name[0]) {
		return 0;
	}
	// Direct path or stem (e.g. "fontImage_16" or "fonts/fontImage_16")
	str direct = name;
	if (_strnicmp(direct.c_str(), "fonts/", 6) != 0 && _strnicmp(direct.c_str(), "fonts\\", 6) != 0) {
		str tmp = "fonts/";
		tmp.append(direct);
		direct = tmp;
	}
	direct.setExtension("dat");
	if (g_vfs->FS_FileExists(direct)) {
		fontBase_c *loaded = RF_TryLoadQuake3DatFont(name, direct);
		if (loaded) {
			return loaded;
		}
	}

	const char *smallCandidates[] = { "fonts/fontImage_12.dat", "fonts/fontImage_16.dat", "fonts/fontImage_20.dat", "fonts/fontImage_24.dat", 0 };
	const char *normalCandidates[] = { "fonts/fontImage_16.dat", "fonts/fontImage_20.dat", "fonts/fontImage_18.dat", "fonts/fontImage_12.dat", "fonts/fontImage_24.dat", 0 };
	const char *bigCandidates[] = { "fonts/fontImage_24.dat", "fonts/fontImage_30.dat", "fonts/fontImage_20.dat", "fonts/fontImage_16.dat", 0 };
	const char *boldCandidates[] = { "fonts/fontImage_30.dat", "fonts/fontImage_32.dat", "fonts/fontImage_24.dat", "fonts/fontImage_16.dat", 0 };
	const char *consoleCandidates[] = { "fonts/fontImage_18.dat", "fonts/fontImage_16.dat", "fonts/fontImage_12.dat", 0 };
	const char *handCandidates[] = { "fonts/fontImage_17.dat", "fonts/fontImage_30.dat", "fonts/fontImage_16.dat", "fonts/fontImage_12.dat", 0 };

	const char **candidates = 0;
	if (!_stricmp(name, "ui_small") || !_stricmp(name, "fonts/smallFont") || !_stricmp(name, "smallFont")) {
		candidates = smallCandidates;
	} else if (!_stricmp(name, "ui_big") || !_stricmp(name, "fonts/bigFont") || !_stricmp(name, "bigFont")) {
		candidates = bigCandidates;
	} else if (!_stricmp(name, "ui_bold") || !_stricmp(name, "ui_extrabig") || !_stricmp(name, "fonts/boldFont") || !_stricmp(name, "boldFont") || !_stricmp(name, "fonts/extraBigFont")) {
		candidates = boldCandidates;
	} else if (!_stricmp(name, "ui_console") || !_stricmp(name, "fonts/consoleFont") || !_stricmp(name, "consoleFont")) {
		candidates = consoleCandidates;
	} else if (!_stricmp(name, "ui_handwriting") || !_stricmp(name, "fonts/handwriting") || !_stricmp(name, "handwriting")) {
		candidates = handCandidates;
	} else if (!_stricmp(name, "ui_normal") || !_stricmp(name, "ui_default") || !_stricmp(name, "fonts/normalFont") || !_stricmp(name, "fonts/normal") || !_stricmp(name, "normal")) {
		candidates = normalCandidates;
	}

	if (candidates) {
		for (int i = 0; candidates[i]; i++) {
			if (g_vfs->FS_FileExists(candidates[i])) {
				fontBase_c *loaded = RF_TryLoadQuake3DatFont(name, candidates[i]);
				if (loaded) {
					return loaded;
				}
			}
		}
	}
	return 0;
}

fontAPI_i *RF_RegisterFont(const char *name) {
	if (!name || !name[0]) {
		name = "Arial";
	}
	fontBase_c *f = rf_fonts.getEntry(name);
	if (f) {
		if (f->isValid() == false)
			return 0;
		return f;
	}

	str path = "fonts/";
	path.append(name);
	path.append(".RitualFont");
	str ritualFontMaterialPath = "gfx/fonts/";
	ritualFontMaterialPath.append(name);
	if (g_vfs->FS_FileExists(path) && g_ms->isMaterialOrImagePresent(ritualFontMaterialPath)) {
		f = new fontRitual_c(name);
	}
	if (f == 0) {
		f = RF_TryResolveCoD2FontCandidates(name);
	}
	if (f == 0) {
		f = RF_TryResolveQuake3FontCandidates(name);
	}
	if (f == 0 && rf_ft) {
		const char *fontDirs[] = {
			"Fonts/",
			"C:/Windows/Fonts/",
		};
		u32 numFontDirs = sizeof(fontDirs) / sizeof(fontDirs[0]);
		const char *ttfCandidates[3];
		u32 numTtf = 0;
		ttfCandidates[numTtf++] = name;
		ttfCandidates[numTtf++] = "camingocode/CamingoCode-Bold";
		ttfCandidates[numTtf++] = "Arial";

		for (u32 c = 0; c < numTtf && f == 0; c++) {
			for (u32 i = 0; i < numFontDirs; i++) {
				path = fontDirs[i];
				path.append(ttfCandidates[c]);
				path.setExtension("ttf");
				FT_Face face;
				if (!FT_New_Face(rf_ft, path.c_str(), 0, &face)) {
					g_core->Print("RF_RegisterFont: loaded font %s from %s\n", name, path.c_str());
					f = new fontFreeType_c(name, face);
					FT_Done_Face(face);
					break;
				}
			}
		}
	}
	if (f == 0) {
		f = new fontBad_c(name);
	}
	rf_fonts.addObject(f);
	if (f->isValid() == false)
		return 0;
	return f;
}

void RF_InitFonts() {
	if (FT_Init_FreeType(&rf_ft)) {
		g_core->RedWarning("RF_InitFonts: FT_Init_FreeType failed. Cannot init fonts\n");
		return;
	}
	g_core->Print("RF_InitFonts: FreeType font library successfully loaded!\n");
}

void RF_ShutdownFonts() {
	for (u32 i = 0; i < rf_fonts.size(); i++) {
		delete rf_fonts[i];
	}
	rf_fonts.clear();
	if (rf_ft) {
		FT_Done_FreeType(rf_ft);
		rf_ft = 0;
	}
}
