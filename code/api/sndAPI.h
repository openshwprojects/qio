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
// sndAPI.h - sound module interface (sound DLL, used by client and cgame)
#ifndef __SNDAPI_H__
#define __SNDAPI_H__

#include "iFaceBase.h"

#define SND_API_IDENTSTR "SoundAPI0001"

// channel types; a new sound on the same entity and channel (except SND_CHAN_AUTO)
// replaces the old one, like in Quake3
enum sndChannel_e {
	SND_CHAN_AUTO,
	SND_CHAN_LOCAL,
	SND_CHAN_WEAPON,
	SND_CHAN_VOICE,
	SND_CHAN_ITEM,
	SND_CHAN_BODY,
};

class sndAPI_i : public iFaceBase_i {
public:
	// opens audio device (called by client)
	virtual void init() = 0;
	virtual void shutdown() = 0;
	// mixes queued changes, spatializes channels (called by client every frame)
	virtual void update() = 0;

	// returns sound handle, 0 if the file can't be loaded
	virtual int registerSound(const char *name) = 0;
	// plays a sound at origin (if origin is 0, the sound follows the entity)
	// attenuation 0 means "heard everywhere", 1 is normal
	virtual void startSound(const class vec3_c *origin, int entityNum, int channel, int sfx, float volume, float attenuation) = 0;
	// plays a non spatialized sound (menu, local player)
	virtual void startLocalSound(int sfx, float volume) = 0;
	// looping sounds must be added every frame, between clearLoopingSounds calls
	virtual void clearLoopingSounds() = 0;
	virtual void addLoopingSound(int entityNum, const class vec3_c &origin, int sfx, float volume, float attenuation) = 0;
	// updates position of sounds attached to the entity
	virtual void updateEntityPosition(int entityNum, const class vec3_c &origin) = 0;
	// sets listener; axis is forward, left, up
	virtual void respatialize(int listenerEntityNum, const class vec3_c &origin, const class vec3_c axis[3]) = 0;
	virtual void stopAllSounds() = 0;
};

extern sndAPI_i *g_sound;

#endif // __SNDAPI_H__
