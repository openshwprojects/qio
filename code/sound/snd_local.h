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
// snd_local.h - sound module internals
#ifndef __SND_LOCAL_H__
#define __SND_LOCAL_H__

#include <shared/typedefs.h>
#include <math/vec3.h>

// decodes .wav file (8/16 bit PCM, mono or stereo) into mono 16 bit samples
// resampled to outRate; returns true on error, *outData must be freed with delete []
bool SND_DecodeWAV(const byte *data, u32 len, u32 outRate, short **outData, u32 *outNumFrames, const char *debugName);

void SND_Init();
void SND_Shutdown();
void SND_Update();
int SND_RegisterSound(const char *name);
void SND_StartSound(const vec3_c *origin, int entityNum, int channel, int sfx, float volume, float attenuation);
void SND_StartLocalSound(int sfx, float volume);
void SND_ClearLoopingSounds();
void SND_AddLoopingSound(int entityNum, const vec3_c &origin, int sfx, float volume, float attenuation);
void SND_UpdateEntityPosition(int entityNum, const vec3_c &origin);
void SND_Respatialize(int listenerEntityNum, const vec3_c &origin, const vec3_c axis[3]);
void SND_StopAllSounds();

#endif // __SND_LOCAL_H__
