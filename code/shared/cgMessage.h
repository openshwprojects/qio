/*
============================================================================
Copyright (C) 2026 V.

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
// cgMessage.h - binary server -> cgame effect messages (like OpenMoHAA CGM_* messages).
// A message is a type byte (cgMessageType_e) followed by type specific fields.
// Game code builds it with cgMessageWriter_c, cgame reads it with cgMessageReader_c.
// The bytes are currently carried by a single reliable server command "cgm <hex>",
// so the transport can be replaced without touching the message code.
#ifndef __CGMESSAGE_H__
#define __CGMESSAGE_H__

#include <string.h>
#include <math/vec3.h>

enum cgMessageType_e {
	CGM_NONE,
	// muzzle(vec3) dir(vec3) skipEntity(short) numBullets(byte) spread(float) spreadDist(float)
	// range(float) seed(long) markMaterial(string) tracerMaterial(string)
	// One message per shot; cgame recomputes every bullet direction from the seed (CGM_BulletSpreadDir).
	// Empty tracerMaterial means no tracer.
	CGM_BULLET,
	// muzzle(vec3) dir(vec3) skipEntity(short) coreMaterial discMaterial explosionMaterial markMaterial (strings)
	CGM_RAILGUN,
	// pos(vec3) radius(float) material(string)
	CGM_EXPLOSION,
	// pos(vec3) dir(vec3) radius(float) material(string)
	// The decal is projected along dir onto the surface at pos.
	CGM_DECAL,
	// radius(float) - light at the view model "flash" bone of the local player
	CGM_MUZZLEFLASH,
	// soundIndex(short) entityNum(short) bHasOrigin(byte) [origin(vec3)] channel(byte) volume(byte) attenuation(float)
	// Without origin the sound follows the entity.
	CGM_SOUND,

	CGM_NUM_MESSAGE_TYPES
};

// the reliable server command string is limited to 1022 characters, 2 hex digits per byte
#define CGM_MAX_MESSAGE_BYTES 500

class cgMessageWriter_c {
	unsigned char data[CGM_MAX_MESSAGE_BYTES];
	unsigned int size;
	bool bOverflowed;
public:
	cgMessageWriter_c(cgMessageType_e type) {
		size = 0;
		bOverflowed = false;
		writeByte(type);
	}
	void writeBytes(const void *p, unsigned int count) {
		if(size + count > CGM_MAX_MESSAGE_BYTES) {
			bOverflowed = true;
			return;
		}
		memcpy(data + size, p, count);
		size += count;
	}
	void writeByte(int v) {
		unsigned char b = (unsigned char)v;
		writeBytes(&b,1);
	}
	void writeShort(int v) {
		short s = (short)v;
		writeBytes(&s,2);
	}
	void writeLong(int v) {
		writeBytes(&v,4);
	}
	void writeFloat(float f) {
		writeBytes(&f,4);
	}
	void writeVec3(const float *v) {
		writeFloat(v[0]);
		writeFloat(v[1]);
		writeFloat(v[2]);
	}
	void writeString(const char *s) {
		if(s == 0)
			s = "";
		unsigned int len = strlen(s);
		if(len > 255)
			len = 255;
		writeByte(len);
		writeBytes(s,len);
	}
	bool hasOverflowed() const {
		return bOverflowed;
	}
	// writes lowercase hex text (2 characters per byte) and terminating zero;
	// out must have room for getSize()*2+1 characters
	void toHex(char *out) const {
		static const char *digits = "0123456789abcdef";
		for(unsigned int i = 0; i < size; i++) {
			out[i*2+0] = digits[data[i] >> 4];
			out[i*2+1] = digits[data[i] & 15];
		}
		out[size*2] = 0;
	}
	unsigned int getSize() const {
		return size;
	}
};

class cgMessageReader_c {
	unsigned char data[CGM_MAX_MESSAGE_BYTES];
	unsigned int size;
	unsigned int ofs;
	bool bError;
	static int hexDigit(char c) {
		if(c >= '0' && c <= '9')
			return c - '0';
		if(c >= 'a' && c <= 'f')
			return c - 'a' + 10;
		if(c >= 'A' && c <= 'F')
			return c - 'A' + 10;
		return -1;
	}
public:
	cgMessageReader_c() {
		size = 0;
		ofs = 0;
		bError = false;
	}
	// returns false on bad input
	bool fromHex(const char *hex) {
		size = 0;
		ofs = 0;
		bError = false;
		while(hex[0] && hex[1]) {
			int hi = hexDigit(hex[0]);
			int lo = hexDigit(hex[1]);
			if(hi < 0 || lo < 0 || size >= CGM_MAX_MESSAGE_BYTES) {
				bError = true;
				return false;
			}
			data[size++] = (unsigned char)((hi << 4) | lo);
			hex += 2;
		}
		return size > 0;
	}
	bool readBytes(void *out, unsigned int count) {
		if(ofs + count > size) {
			bError = true;
			memset(out,0,count);
			ofs = size;
			return false;
		}
		memcpy(out,data+ofs,count);
		ofs += count;
		return true;
	}
	int readByte() {
		unsigned char b = 0;
		readBytes(&b,1);
		return b;
	}
	int readShort() {
		short s = 0;
		readBytes(&s,2);
		return s;
	}
	int readLong() {
		int v = 0;
		readBytes(&v,4);
		return v;
	}
	float readFloat() {
		float f = 0.f;
		readBytes(&f,4);
		return f;
	}
	void readVec3(float *out) {
		out[0] = readFloat();
		out[1] = readFloat();
		out[2] = readFloat();
	}
	// reads string into out (max outSize-1 characters)
	void readString(char *out, unsigned int outSize) {
		unsigned int len = readByte();
		char tmp[256];
		readBytes(tmp,len);
		if(len >= outSize)
			len = outSize - 1;
		memcpy(out,tmp,len);
		out[len] = 0;
	}
	bool hasError() const {
		return bError;
	}
};

// deterministic random numbers shared by server and cgame (bullet spread from seed)
inline float CGM_RandomFloat(unsigned int &seed) {
	seed = seed * 1103515245u + 12345u;
	return float((seed >> 8) & 0xFFFF) / 65535.f;
}
inline float CGM_CRandomFloat(unsigned int &seed) {
	return 2.f * CGM_RandomFloat(seed) - 1.f;
}
// Direction of the next bullet of a multi bullet attack (shotgun pellets etc).
// Bullets hit a random point of a (2*spread)x(2*spread) square spreadDist units in front of the muzzle.
// Called with the same seed on server (damage) and cgame (marks, tracers), so both get the same directions.
inline vec3_c CGM_BulletSpreadDir(const vec3_c &dir, float spread, float spreadDist, unsigned int &seed) {
	if(spread <= 0.f || spreadDist <= 0.f)
		return dir;
	vec3_c u = dir.getPerpendicular();
	vec3_c r;
	r.crossProduct(u,dir);
	u.normalize();
	r.normalize();
	float a = CGM_CRandomFloat(seed) * spread;
	float b = CGM_CRandomFloat(seed) * spread;
	vec3_c newDir = dir * spreadDist + u * a + r * b;
	newDir.normalize();
	return newDir;
}

#endif // __CGMESSAGE_H__
