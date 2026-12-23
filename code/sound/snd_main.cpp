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
// snd_main.cpp - software mixer on SDL audio.
// Sounds are decoded to mono 16 bit at output rate when registered. The SDL audio thread mixes
// active channels with left/right gains; the main thread computes gains (distance attenuation and
// stereo panning) in SND_Update and changes channels only while holding SDL_LockAudio.
#include "snd_local.h"
#include <api/coreAPI.h>
#include <api/vfsAPI.h>
#include <api/sndAPI.h>
#include <shared/array.h>
#include <shared/str.h>
#include <shared/autoCvar.h>
#include <shared/autoCmd.h>
#include <SDL.h>
#include <string.h>

static aCvar_c s_volume("s_volume","0.8");
static aCvar_c s_mute("s_mute","0");
static aCvar_c s_khz("s_khz","44");
static aCvar_c s_noSound("s_noSound","0");
static aCvar_c s_show("s_show","0");
static aCvar_c s_mixAhead("s_mixAhead","1024");

#define SND_MAX_CHANNELS		64
#define SND_MAX_ENTITIES		4096
// distance at which sounds start to get quieter, and attenuation per unit (Quake3-like values)
#define SND_FULL_VOLUME_DIST	80.f
#define SND_ATTENUATION			0.0008f

struct sndSfx_s {
	str name;
	short *data;
	u32 numFrames;
	bool bFailed;
};
struct sndChannel_s {
	bool bActive;
	int sfx;
	int entityNum;
	int channelType;
	bool bFollowEntity;
	bool bLocal;
	bool bLooping;
	bool bLoopTouched;
	vec3_c origin;
	float volume;
	float attenuation;
	u32 pos;
	u32 startTime;
	// 0..256, read by the audio thread
	int leftGain;
	int rightGain;
};

static arraySTD_c<sndSfx_s*> snd_sfx;
static sndChannel_s snd_channels[SND_MAX_CHANNELS];
static vec3_c snd_entityOrigins[SND_MAX_ENTITIES];
static bool snd_bStarted = false;
static u32 snd_outRate = 44100;
static int snd_listenerEntity = -1;
static vec3_c snd_listenerOrigin(0,0,0);
static vec3_c snd_listenerAxis[3];
static arraySTD_c<int> snd_mixBuffer;
static u32 snd_mixedFrames = 0;

static void SND_AudioCallback(void *userData, Uint8 *stream, int len) {
	u32 numFrames = u32(len) / 4;
	if(snd_mixBuffer.size() < numFrames * 2)
		snd_mixBuffer.resize(numFrames * 2);
	int *mix = snd_mixBuffer.getArray();
	memset(mix,0,numFrames * 2 * sizeof(int));
	for(u32 c = 0; c < SND_MAX_CHANNELS; c++) {
		sndChannel_s &ch = snd_channels[c];
		if(ch.bActive == false)
			continue;
		const sndSfx_s *s = snd_sfx[ch.sfx - 1];
		if(s->data == 0 || s->numFrames == 0) {
			ch.bActive = false;
			continue;
		}
		int l = ch.leftGain;
		int r = ch.rightGain;
		for(u32 i = 0; i < numFrames; i++) {
			if(ch.pos >= s->numFrames) {
				if(ch.bLooping) {
					ch.pos = 0;
				} else {
					ch.bActive = false;
					break;
				}
			}
			int v = s->data[ch.pos++];
			// >> 9 instead of >> 8: 6 dB headroom, Quake3 sounds are normalized to full scale
			mix[i*2+0] += (v * l) >> 9;
			mix[i*2+1] += (v * r) >> 9;
		}
	}
	short *out = (short*)stream;
	for(u32 i = 0; i < numFrames * 2; i++) {
		int v = mix[i];
		if(v > 32767)
			v = 32767;
		else if(v < -32768)
			v = -32768;
		out[i] = short(v);
	}
	snd_mixedFrames += numFrames;
}

// computes left/right gains of channel (must be called with audio locked)
static void SND_SpatializeChannel(sndChannel_s &ch) {
	float master = s_mute.getInt() ? 0.f : s_volume.getFloat();
	float vol = ch.volume * master;
	if(ch.bLocal || (ch.entityNum >= 0 && ch.entityNum == snd_listenerEntity)) {
		ch.leftGain = ch.rightGain = int(vol * 256.f);
		return;
	}
	vec3_c pos = ch.origin;
	if(ch.bFollowEntity && ch.entityNum >= 0 && ch.entityNum < SND_MAX_ENTITIES) {
		pos = snd_entityOrigins[ch.entityNum];
	}
	vec3_c d = pos - snd_listenerOrigin;
	float dist = d.len();
	float distScale = 1.f;
	if(ch.attenuation > 0.f) {
		float over = dist - SND_FULL_VOLUME_DIST;
		if(over > 0.f)
			distScale = 1.f - over * SND_ATTENUATION * ch.attenuation;
	}
	if(distScale <= 0.f) {
		ch.leftGain = ch.rightGain = 0;
		return;
	}
	// axis[1] points left
	float side = 0.f;
	if(dist > 1.f) {
		d *= (1.f / dist);
		side = -d.dotProduct(snd_listenerAxis[1]);
	}
	// full volume in front, the far ear gets 30% when the sound is exactly on the side
	float l = 1.f, r = 1.f;
	if(side > 0.f)
		l -= side * 0.7f;
	else
		r += side * 0.7f;
	ch.leftGain = int(vol * distScale * l * 256.f);
	ch.rightGain = int(vol * distScale * r * 256.f);
}
static sndChannel_s *SND_AllocChannel(int entityNum, int channelType) {
	// a new sound on the same entity and channel replaces the old one
	if(channelType != SND_CHAN_AUTO && entityNum >= 0) {
		for(u32 i = 0; i < SND_MAX_CHANNELS; i++) {
			sndChannel_s &ch = snd_channels[i];
			if(ch.bActive && ch.bLooping == false && ch.entityNum == entityNum && ch.channelType == channelType)
				return &ch;
		}
	}
	for(u32 i = 0; i < SND_MAX_CHANNELS; i++) {
		if(snd_channels[i].bActive == false)
			return &snd_channels[i];
	}
	// steal the oldest one-shot sound
	sndChannel_s *best = 0;
	for(u32 i = 0; i < SND_MAX_CHANNELS; i++) {
		sndChannel_s &ch = snd_channels[i];
		if(ch.bLooping)
			continue;
		if(best == 0 || ch.startTime < best->startTime)
			best = &ch;
	}
	return best;
}
void SND_Init() {
	if(snd_bStarted)
		return;
	if(s_noSound.getInt()) {
		g_core->Print("SND_Init: sound disabled by s_noSound\n");
		return;
	}
	if(SDL_WasInit(SDL_INIT_AUDIO) == 0) {
		if(SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) {
			g_core->RedWarning("SND_Init: SDL_InitSubSystem(SDL_INIT_AUDIO) failed: %s\n",SDL_GetError());
			return;
		}
	}
	SDL_AudioSpec desired, obtained;
	memset(&desired,0,sizeof(desired));
	desired.freq = (s_khz.getInt() == 22) ? 22050 : ((s_khz.getInt() == 11) ? 11025 : 44100);
	desired.format = AUDIO_S16SYS;
	desired.channels = 2;
	desired.samples = s_mixAhead.getInt() > 0 ? s_mixAhead.getInt() : 1024;
	desired.callback = SND_AudioCallback;
	if(SDL_OpenAudio(&desired,&obtained) < 0) {
		g_core->RedWarning("SND_Init: SDL_OpenAudio failed: %s\n",SDL_GetError());
		SDL_QuitSubSystem(SDL_INIT_AUDIO);
		return;
	}
	if(obtained.format != AUDIO_S16SYS || obtained.channels != 2) {
		g_core->RedWarning("SND_Init: got unsupported audio format (format %i, %i channels)\n",obtained.format,obtained.channels);
		SDL_CloseAudio();
		SDL_QuitSubSystem(SDL_INIT_AUDIO);
		return;
	}
	snd_outRate = obtained.freq;
	memset(snd_channels,0,sizeof(snd_channels));
	snd_listenerAxis[0].set(1,0,0);
	snd_listenerAxis[1].set(0,1,0);
	snd_listenerAxis[2].set(0,0,1);
	char driverName[64];
	driverName[0] = 0;
	SDL_AudioDriverName(driverName,sizeof(driverName));
	g_core->Print("SND_Init: %i Hz stereo, %i samples buffer, driver '%s'\n",obtained.freq,obtained.samples,driverName);
	snd_bStarted = true;
	// sounds registered before (with a different rate) must be decoded again
	for(u32 i = 0; i < snd_sfx.size(); i++) {
		sndSfx_s *s = snd_sfx[i];
		delete [] s->data;
		s->data = 0;
		s->numFrames = 0;
		s->bFailed = false;
	}
	SDL_PauseAudio(0);
}
void SND_Shutdown() {
	if(snd_bStarted == false)
		return;
	SDL_CloseAudio();
	SDL_QuitSubSystem(SDL_INIT_AUDIO);
	snd_bStarted = false;
	memset(snd_channels,0,sizeof(snd_channels));
	g_core->Print("SND_Shutdown: sound stopped, mixed %i frames\n",snd_mixedFrames);
}
static bool SND_LoadSfx(sndSfx_s *s) {
	if(s->data)
		return false;
	if(s->bFailed)
		return true;
	str fileName = s->name;
	if(g_vfs->FS_FileExists(fileName) == false) {
		// MoHAA scripts often reference .mp3 files that are .wav in some packs
		str alt = fileName;
		alt.setExtension("wav");
		if(g_vfs->FS_FileExists(alt)) {
			fileName = alt;
		} else {
			if(s_show.getInt()) {
				g_core->RedWarning("SND_LoadSfx: %s not found\n",s->name.c_str());
			}
			s->bFailed = true;
			return true;
		}
	}
	byte *data;
	int len = g_vfs->FS_ReadFile(fileName,(void**)&data);
	if(len <= 0 || data == 0) {
		s->bFailed = true;
		return true;
	}
	bool bError = SND_DecodeWAV(data,len,snd_outRate,&s->data,&s->numFrames,fileName);
	g_vfs->FS_FreeFile(data);
	if(bError) {
		s->bFailed = true;
		return true;
	}
	return false;
}
int SND_RegisterSound(const char *name) {
	if(name == 0 || name[0] == 0)
		return 0;
	// Quake3 sounds sometimes start with '*' (player sounds) - not supported yet
	if(name[0] == '*')
		return 0;
	str fixed = name;
	fixed.backSlashesToSlashes();
	for(u32 i = 0; i < snd_sfx.size(); i++) {
		if(!stricmp(snd_sfx[i]->name,fixed)) {
			if(snd_bStarted)
				SND_LoadSfx(snd_sfx[i]);
			return snd_sfx[i]->bFailed ? 0 : int(i + 1);
		}
	}
	sndSfx_s *s = new sndSfx_s;
	s->name = fixed;
	s->data = 0;
	s->numFrames = 0;
	s->bFailed = false;
	// the audio thread reads snd_sfx, push_back may reallocate it
	if(snd_bStarted)
		SDL_LockAudio();
	snd_sfx.push_back(s);
	if(snd_bStarted)
		SDL_UnlockAudio();
	if(snd_bStarted)
		SND_LoadSfx(s);
	return s->bFailed ? 0 : int(snd_sfx.size());
}
static sndSfx_s *SND_GetSfx(int sfx) {
	if(sfx <= 0 || u32(sfx) > snd_sfx.size())
		return 0;
	sndSfx_s *s = snd_sfx[sfx-1];
	if(SND_LoadSfx(s))
		return 0;
	return s;
}
static void SND_StartChannel(const vec3_c *origin, int entityNum, int channelType, int sfx, float volume, float attenuation, bool bLocal) {
	if(snd_bStarted == false)
		return;
	sndSfx_s *s = SND_GetSfx(sfx);
	if(s == 0)
		return;
	if(s_show.getInt()) {
		g_core->Print("SND_StartSound: %s (entity %i, channel %i)\n",s->name.c_str(),entityNum,channelType);
	}
	SDL_LockAudio();
	sndChannel_s *ch = SND_AllocChannel(entityNum,channelType);
	if(ch) {
		memset(ch,0,sizeof(*ch));
		ch->sfx = sfx;
		ch->entityNum = entityNum;
		ch->channelType = channelType;
		ch->bLocal = bLocal;
		ch->bFollowEntity = (origin == 0);
		if(origin) {
			ch->origin = *origin;
		} else if(entityNum >= 0 && entityNum < SND_MAX_ENTITIES) {
			ch->origin = snd_entityOrigins[entityNum];
		}
		ch->volume = volume;
		ch->attenuation = attenuation;
		ch->pos = 0;
		ch->startTime = g_core->Milliseconds();
		SND_SpatializeChannel(*ch);
		ch->bActive = true;
	}
	SDL_UnlockAudio();
}
void SND_StartSound(const vec3_c *origin, int entityNum, int channel, int sfx, float volume, float attenuation) {
	SND_StartChannel(origin,entityNum,channel,sfx,volume,attenuation,false);
}
void SND_StartLocalSound(int sfx, float volume) {
	SND_StartChannel(0,-1,SND_CHAN_LOCAL,sfx,volume,0.f,true);
}
void SND_ClearLoopingSounds() {
	for(u32 i = 0; i < SND_MAX_CHANNELS; i++) {
		snd_channels[i].bLoopTouched = false;
	}
}
void SND_AddLoopingSound(int entityNum, const vec3_c &origin, int sfx, float volume, float attenuation) {
	if(snd_bStarted == false)
		return;
	sndSfx_s *s = SND_GetSfx(sfx);
	if(s == 0)
		return;
	SDL_LockAudio();
	for(u32 i = 0; i < SND_MAX_CHANNELS; i++) {
		sndChannel_s &ch = snd_channels[i];
		if(ch.bActive && ch.bLooping && ch.entityNum == entityNum && ch.sfx == sfx) {
			ch.bLoopTouched = true;
			ch.origin = origin;
			ch.volume = volume;
			ch.attenuation = attenuation;
			SDL_UnlockAudio();
			return;
		}
	}
	sndChannel_s *ch = 0;
	for(u32 i = 0; i < SND_MAX_CHANNELS; i++) {
		if(snd_channels[i].bActive == false) {
			ch = &snd_channels[i];
			break;
		}
	}
	if(ch) {
		memset(ch,0,sizeof(*ch));
		ch->sfx = sfx;
		ch->entityNum = entityNum;
		ch->channelType = SND_CHAN_AUTO;
		ch->bLooping = true;
		ch->bLoopTouched = true;
		ch->origin = origin;
		ch->volume = volume;
		ch->attenuation = attenuation;
		// start loops of different entities at different offsets, so they don't phase
		ch->pos = (u32(entityNum) * 7919u) % s->numFrames;
		ch->startTime = g_core->Milliseconds();
		SND_SpatializeChannel(*ch);
		ch->bActive = true;
	}
	SDL_UnlockAudio();
}
void SND_UpdateEntityPosition(int entityNum, const vec3_c &origin) {
	if(entityNum < 0 || entityNum >= SND_MAX_ENTITIES)
		return;
	snd_entityOrigins[entityNum] = origin;
}
void SND_Respatialize(int listenerEntityNum, const vec3_c &origin, const vec3_c axis[3]) {
	snd_listenerEntity = listenerEntityNum;
	snd_listenerOrigin = origin;
	snd_listenerAxis[0] = axis[0];
	snd_listenerAxis[1] = axis[1];
	snd_listenerAxis[2] = axis[2];
}
void SND_Update() {
	if(snd_bStarted == false)
		return;
	SDL_LockAudio();
	for(u32 i = 0; i < SND_MAX_CHANNELS; i++) {
		sndChannel_s &ch = snd_channels[i];
		if(ch.bActive == false)
			continue;
		if(ch.bLooping && ch.bLoopTouched == false) {
			// looping sound was not added this frame
			ch.bActive = false;
			continue;
		}
		SND_SpatializeChannel(ch);
	}
	SDL_UnlockAudio();
}
void SND_StopAllSounds() {
	if(snd_bStarted == false)
		return;
	SDL_LockAudio();
	for(u32 i = 0; i < SND_MAX_CHANNELS; i++) {
		snd_channels[i].bActive = false;
	}
	SDL_UnlockAudio();
}

// console commands
static void SND_Play_f() {
	if(g_core->Argc() < 2) {
		g_core->Print("usage: play <soundfile>\n");
		return;
	}
	int sfx = SND_RegisterSound(g_core->Argv(1));
	if(sfx == 0) {
		g_core->Print("play: can't load %s\n",g_core->Argv(1));
		return;
	}
	SND_StartLocalSound(sfx,1.f);
}
static void SND_SoundList_f() {
	u32 bytes = 0;
	for(u32 i = 0; i < snd_sfx.size(); i++) {
		const sndSfx_s *s = snd_sfx[i];
		g_core->Print("%i: %s %s (%i frames)\n",i+1,s->name.c_str(),s->bFailed ? "FAILED" : (s->data ? "" : "not loaded"),s->numFrames);
		bytes += s->numFrames * 2;
	}
	g_core->Print("%i sounds, %i KB\n",snd_sfx.size(),bytes / 1024);
}
static void SND_SoundInfo_f() {
	u32 active = 0;
	for(u32 i = 0; i < SND_MAX_CHANNELS; i++) {
		if(snd_channels[i].bActive)
			active++;
	}
	g_core->Print("sound %s, %i Hz, %i active channels, %i frames mixed\n",snd_bStarted ? "started" : "not started",snd_outRate,active,snd_mixedFrames);
}
static aCmd_c snd_play("play",SND_Play_f);
static aCmd_c snd_soundList("soundlist",SND_SoundList_f);
static aCmd_c snd_soundInfo("soundinfo",SND_SoundInfo_f);
