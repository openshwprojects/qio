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
// snd_api.cpp - sound module interface
#include "snd_local.h"
#include <api/iFaceMgrAPI.h>
#include <api/vfsAPI.h>
#include <api/cvarAPI.h>
#include <api/coreAPI.h>
#include <api/sndAPI.h>
#include <shared/autoCvar.h>
#include <shared/autoCmd.h>

class sndAPIImpl_c : public sndAPI_i {
	bool bCvarsRegistered;
public:
	sndAPIImpl_c() {
		bCvarsRegistered = false;
	}
	virtual void init() {
		if(bCvarsRegistered == false) {
			AUTOCVAR_RegisterAutoCvars();
			AUTOCMD_RegisterAutoConsoleCommands();
			bCvarsRegistered = true;
		}
		SND_Init();
	}
	virtual void shutdown() {
		SND_Shutdown();
	}
	virtual void update() {
		SND_Update();
	}
	virtual int registerSound(const char *name) {
		return SND_RegisterSound(name);
	}
	virtual void startSound(const class vec3_c *origin, int entityNum, int channel, int sfx, float volume, float attenuation) {
		SND_StartSound(origin,entityNum,channel,sfx,volume,attenuation);
	}
	virtual void startLocalSound(int sfx, float volume) {
		SND_StartLocalSound(sfx,volume);
	}
	virtual void clearLoopingSounds() {
		SND_ClearLoopingSounds();
	}
	virtual void addLoopingSound(int entityNum, const class vec3_c &origin, int sfx, float volume, float attenuation) {
		SND_AddLoopingSound(entityNum,origin,sfx,volume,attenuation);
	}
	virtual void updateEntityPosition(int entityNum, const class vec3_c &origin) {
		SND_UpdateEntityPosition(entityNum,origin);
	}
	virtual void respatialize(int listenerEntityNum, const class vec3_c &origin, const class vec3_c axis[3]) {
		SND_Respatialize(listenerEntityNum,origin,axis);
	}
	virtual void stopAllSounds() {
		SND_StopAllSounds();
	}
};

// interface manager (import)
class iFaceMgrAPI_i *g_iFaceMan = 0;
// imports
vfsAPI_s *g_vfs = 0;
cvarsAPI_s *g_cvars = 0;
coreAPI_s *g_core = 0;

// exports
static sndAPIImpl_c g_staticSoundAPI;
sndAPI_i *g_sound = &g_staticSoundAPI;

void ShareAPIs(iFaceMgrAPI_i *iFMA) {
	g_iFaceMan = iFMA;

	// exports
	g_iFaceMan->registerInterface((iFaceBase_i *)(void*)g_sound,SND_API_IDENTSTR);

	// imports
	g_iFaceMan->registerIFaceUser(&g_vfs,VFS_API_IDENTSTR);
	g_iFaceMan->registerIFaceUser(&g_cvars,CVARS_API_IDENTSTR);
	g_iFaceMan->registerIFaceUser(&g_core,CORE_API_IDENTSTR);
}

qioModule_e IFM_GetCurModule() {
	return QMD_SOUND;
}
