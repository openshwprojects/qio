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

// RTCW sound scripts (sound/scripts/*.sounds): alias name -> sound files (one is picked at random)
struct soundScriptAlias_s {
	str name;
	arraySTD_c<str> sounds;
};
static arraySTD_c<soundScriptAlias_s*> g_soundAliases;
static bool g_soundAliasesLoaded = false;

static void G_ParseSoundScript(const char *fileName) {
	char *data;
	int len = g_vfs->FS_ReadFile(fileName,(void**)&data);
	if(len <= 0 || data == 0)
		return;
	str text;
	text.setFromTo(data,data+len);
	g_vfs->FS_FreeFile(data);
	// strip // comments
	const char *p = text.c_str();
	str tok;
	soundScriptAlias_s *cur = 0;
	int depth = 0;
	while(*p) {
		// skip whitespace
		while(*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
			p++;
		if(*p == 0)
			break;
		if(p[0] == '/' && p[1] == '/') {
			while(*p && *p != '\n')
				p++;
			continue;
		}
		const char *start = p;
		while(*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n')
			p++;
		tok.setFromTo(start,p);
		if(!_stricmp(tok,"{")) {
			depth++;
		} else if(!_stricmp(tok,"}")) {
			depth--;
			if(depth <= 0) {
				depth = 0;
				cur = 0;
			}
		} else if(depth == 0) {
			cur = new soundScriptAlias_s;
			cur->name = tok;
			g_soundAliases.push_back(cur);
		} else if(cur && !_stricmp(tok,"sound")) {
			while(*p == ' ' || *p == '\t')
				p++;
			start = p;
			while(*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n')
				p++;
			str snd;
			snd.setFromTo(start,p);
			cur->sounds.push_back(snd);
		}
	}
}
static void G_LoadSoundScripts() {
	g_soundAliasesLoaded = true;
	int num = 0;
	char **list = g_vfs->FS_ListFiles("sound/scripts/",".sounds",&num);
	for(int i = 0; i < num; i++) {
		str path = "sound/scripts/";
		path.append(list[i]);
		G_ParseSoundScript(path);
	}
	if(list) {
		g_vfs->FS_FreeFileList(list);
	}
	if(g_soundAliases.size()) {
		g_core->Print("G_LoadSoundScripts: %i sound aliases from %i files\n",g_soundAliases.size(),num);
	}
}
// returns sound file for RTCW sound script alias, or the name itself
static const char *G_ResolveSoundAlias(const char *name) {
	if(strchr(name,'/') || strchr(name,'.'))
		return name;
	if(g_soundAliasesLoaded == false)
		G_LoadSoundScripts();
	for(u32 i = 0; i < g_soundAliases.size(); i++) {
		soundScriptAlias_s *a = g_soundAliases[i];
		if(_stricmp(a->name,name))
			continue;
		if(a->sounds.size() == 0)
			return 0;
		return a->sounds[rand() % a->sounds.size()];
	}
	return name;
}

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
	soundName = G_ResolveSoundAlias(soundName);
	if(soundName == 0)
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
void G_StartSoundAtPoint(const char *soundName, const vec3_c &origin, float volume, float attenuation) {
	if(soundName == 0 || soundName[0] == 0)
		return;
	G_StartSound(soundName,0,&origin,0,volume,attenuation);
}
const char *G_GetBreakSound(const char *materialType) {
	if(!_stricmp(materialType,"glass"))
		return G_FirstExistingSound("sound/world/glassbreak.wav");
	if(!_stricmp(materialType,"metal"))
		return G_FirstExistingSound("sound/world/metalbreak.wav");
	if(!_stricmp(materialType,"ceramic") || !_stricmp(materialType,"brick") || !_stricmp(materialType,"rock") || !_stricmp(materialType,"rubble"))
		return G_FirstExistingSound("sound/world/ceramicbreak.wav");
	return G_FirstExistingSound("sound/world/boardbreak.wav");
}
void G_SetMusic(const char *musicName) {
	if(musicName == 0)
		musicName = "";
	g_server->SetConfigstring(CS_MUSIC,musicName);
}
