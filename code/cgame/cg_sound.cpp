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
// cg_sound.cpp - cgame side of sound: registration, CGM_SOUND messages, listener
#include "cg_local.h"
#include <api/sndAPI.h>
#include <api/coreAPI.h>
#include <shared/cgMessage.h>
#include <shared/autoCvar.h>
#include <protocol/configStrings.h>

// imported from sound module (0 if it's not loaded)
sndAPI_i *g_sound = 0;

static aCvar_c cg_printSounds("cg_printSounds","0");
static aCvar_c s_musicVolume("s_musicVolume","0.4");

void CG_RegisterSound(u32 index, const char *name) {
	if(index >= MAX_SOUNDS)
		return;
	if(g_sound == 0 || name == 0 || name[0] == 0) {
		cgs.gameSounds[index] = 0;
		return;
	}
	cgs.gameSounds[index] = g_sound->registerSound(name);
}
// CGM_SOUND: soundIndex(short) entityNum(short) bHasOrigin(byte) [origin(vec3)] channel(byte) volume(byte) attenuation(float)
void CG_ParseCGM_Sound(cgMessageReader_c &m) {
	int soundIndex = m.readShort();
	int entityNum = m.readShort();
	bool bHasOrigin = m.readByte() != 0;
	vec3_c origin(0,0,0);
	if(bHasOrigin) {
		m.readVec3(origin);
	}
	int channel = m.readByte();
	float volume = float(m.readByte()) / 255.f;
	float attenuation = m.readFloat();
	if(m.hasError())
		return;
	if(cg_printSounds.getInt()) {
		CG_Printf("CGM_SOUND: %s (index %i), entity %i, channel %i, volume %f\n",CG_ConfigString(CS_SOUNDS+soundIndex),soundIndex,entityNum,channel,volume);
	}
	if(g_sound == 0 || soundIndex <= 0 || soundIndex >= MAX_SOUNDS)
		return;
	int sfx = cgs.gameSounds[soundIndex];
	if(sfx == 0)
		return;
	g_sound->startSound(bHasOrigin ? &origin : 0,entityNum,channel,sfx,volume,attenuation);
}
// background music (CS_MUSIC), played as a looping sound at the listener position
static int cg_musicSfx = 0;
#define MUSIC_ENTITYNUM -2

void CG_SetMusic(const char *name) {
	if(g_sound == 0 || name == 0 || name[0] == 0) {
		cg_musicSfx = 0;
		return;
	}
	cg_musicSfx = g_sound->registerSound(name);
	if(cg_printSounds.getInt()) {
		CG_Printf("CG_SetMusic: %s (sfx %i)\n",name,cg_musicSfx);
	}
}
// called every frame before entities are updated (they add their looping sounds again)
void CG_BeginSoundFrame() {
	if(g_sound == 0)
		return;
	g_sound->clearLoopingSounds();
}
// called every frame after entities are updated
void CG_UpdateSounds() {
	if(g_sound == 0)
		return;
	vec3_c axis[3];
	axis[0] = cg.refdefViewAxis.getForward();
	axis[1] = cg.refdefViewAxis.getLeft();
	axis[2] = cg.refdefViewAxis.getUp();
	if(cg_musicSfx && s_musicVolume.getFloat() > 0.f) {
		g_sound->addLoopingSound(MUSIC_ENTITYNUM,cg.refdefViewOrigin,cg_musicSfx,s_musicVolume.getFloat(),0.f);
	}
	g_sound->respatialize(cg.clientNum,cg.refdefViewOrigin,axis);
}
