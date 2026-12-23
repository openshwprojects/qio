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
// snd_wav.cpp - RIFF WAVE decoder (PCM 8/16 bit, mono/stereo)
#include "snd_local.h"
#include <api/coreAPI.h>
#include <string.h>

static u32 SND_ReadU32(const byte *p) {
	return u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24);
}
static u32 SND_ReadU16(const byte *p) {
	return u32(p[0]) | (u32(p[1]) << 8);
}

bool SND_DecodeWAV(const byte *data, u32 len, u32 outRate, short **outData, u32 *outNumFrames, const char *debugName) {
	*outData = 0;
	*outNumFrames = 0;
	if(len < 12 || memcmp(data,"RIFF",4) || memcmp(data+8,"WAVE",4)) {
		g_core->RedWarning("SND_DecodeWAV: %s is not a RIFF WAVE file\n",debugName);
		return true;
	}
	u32 format = 0, numChannels = 0, rate = 0, bits = 0;
	const byte *pcm = 0;
	u32 pcmLen = 0;
	u32 ofs = 12;
	while(ofs + 8 <= len) {
		const byte *chunk = data + ofs;
		u32 chunkLen = SND_ReadU32(chunk + 4);
		const byte *chunkData = chunk + 8;
		u32 avail = len - (ofs + 8);
		if(chunkLen > avail)
			chunkLen = avail; // truncated files exist
		if(!memcmp(chunk,"fmt ",4) && chunkLen >= 16) {
			format = SND_ReadU16(chunkData);
			numChannels = SND_ReadU16(chunkData + 2);
			rate = SND_ReadU32(chunkData + 4);
			bits = SND_ReadU16(chunkData + 14);
		} else if(!memcmp(chunk,"data",4)) {
			pcm = chunkData;
			pcmLen = chunkLen;
		}
		// chunks are word aligned
		ofs += 8 + chunkLen + (chunkLen & 1);
	}
	if(format != 1) {
		g_core->RedWarning("SND_DecodeWAV: %s has unsupported format %i (only PCM is supported)\n",debugName,format);
		return true;
	}
	if(pcm == 0 || rate == 0 || (numChannels != 1 && numChannels != 2) || (bits != 8 && bits != 16)) {
		g_core->RedWarning("SND_DecodeWAV: %s has bad format (%i channels, %i bits, %i Hz)\n",debugName,numChannels,bits,rate);
		return true;
	}
	u32 bytesPerFrame = numChannels * (bits / 8);
	u32 srcFrames = pcmLen / bytesPerFrame;
	if(srcFrames == 0) {
		return true;
	}
	// read source as mono floats in -32768..32767 range
	float *src = new float[srcFrames];
	for(u32 i = 0; i < srcFrames; i++) {
		const byte *f = pcm + i * bytesPerFrame;
		float sum = 0.f;
		for(u32 c = 0; c < numChannels; c++) {
			if(bits == 8) {
				sum += float(int(f[c]) - 128) * 256.f;
			} else {
				sum += float(short(SND_ReadU16(f + c * 2)));
			}
		}
		src[i] = sum / float(numChannels);
	}
	// resample to output rate (linear interpolation)
	u32 dstFrames = u32((double(srcFrames) * double(outRate)) / double(rate));
	if(dstFrames == 0)
		dstFrames = 1;
	short *dst = new short[dstFrames];
	double step = double(rate) / double(outRate);
	for(u32 i = 0; i < dstFrames; i++) {
		double p = double(i) * step;
		u32 i0 = u32(p);
		if(i0 >= srcFrames)
			i0 = srcFrames - 1;
		u32 i1 = (i0 + 1 < srcFrames) ? i0 + 1 : i0;
		float frac = float(p - double(i0));
		float v = src[i0] + (src[i1] - src[i0]) * frac;
		if(v > 32767.f)
			v = 32767.f;
		else if(v < -32768.f)
			v = -32768.f;
		dst[i] = short(v);
	}
	delete [] src;
	*outData = dst;
	*outNumFrames = dstFrames;
	return false;
}
