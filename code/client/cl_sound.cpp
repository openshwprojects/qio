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
// cl_sound.cpp - loads the sound module (system/soundx86.dll)
#include "client.h"
#include <api/iFaceMgrAPI.h>
#include <api/moduleManagerAPI.h>
#include <api/sndAPI.h>

static moduleAPI_i *cl_soundDLL = 0;
sndAPI_i *g_sound = 0;

void CL_InitSound() {
	if(cl_soundDLL == 0) {
		cl_soundDLL = g_moduleMgr->load("sound");
		if(cl_soundDLL == 0) {
			Com_Printf("WARNING: cannot load sound module, there will be no sound\n");
			return;
		}
		g_iFaceMan->registerIFaceUser(&g_sound,SND_API_IDENTSTR);
	}
	if(g_sound) {
		g_sound->init();
	}
}
void CL_ShutdownSound() {
	if(g_sound) {
		g_sound->shutdown();
	}
}
void CL_UpdateSound() {
	if(g_sound) {
		g_sound->update();
	}
}
void CL_StopAllSounds() {
	if(g_sound) {
		g_sound->stopAllSounds();
	}
}
