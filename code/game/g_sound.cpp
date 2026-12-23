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
// g_sound.cpp - server side sound helpers (sounds are played by cgame, see CGM_SOUND)
#include "g_local.h"
#include "classes/BaseEntity.h"
#include <api/vfsAPI.h>
#include <api/coreAPI.h>
#include <shared/cgMessage.h>
#include <shared/autoCvar.h>

static aCvar_c g_printSounds("g_printSounds","0");

void G_StartSoundIndex(u32 soundIndex, BaseEntity *ent, const vec3_c *origin, int channel, float volume, float attenuation) {
	if(soundIndex == 0)
		return;
	cgMessageWriter_c m(CGM_SOUND);
	m.writeShort(soundIndex);
	m.writeShort(ent ? ent->getEntNum() : ENTITYNUM_NONE);
	if(origin || ent == 0) {
		m.writeByte(1);
		if(origin) {
			m.writeVec3(*origin);
		} else {
			vec3_c zero(0,0,0);
			m.writeVec3(zero);
		}
	} else {
		m.writeByte(0);
	}
	m.writeByte(channel);
	int v = int(volume * 255.f);
	if(v < 0)
		v = 0;
	else if(v > 255)
		v = 255;
	m.writeByte(v);
	m.writeFloat(attenuation);
	G_SendCGMessage(m);
}
void G_StartSound(const char *soundName, BaseEntity *ent, const vec3_c *origin, int channel, float volume, float attenuation) {
	if(soundName == 0 || soundName[0] == 0)
		return;
	u32 index = G_SoundIndex(soundName);
	if(g_printSounds.getInt()) {
		g_core->Print("G_StartSound: %s (index %i) entity %i\n",soundName,index,ent ? ent->getEntNum() : -1);
	}
	G_StartSoundIndex(index,ent,origin,channel,volume,attenuation);
}
const char *G_FirstExistingSound(const char *s0, const char *s1, const char *s2) {
	const char *list[3] = { s0, s1, s2 };
	for(u32 i = 0; i < 3; i++) {
		if(list[i] && g_vfs->FS_FileExists(list[i]))
			return list[i];
	}
	return 0;
}
