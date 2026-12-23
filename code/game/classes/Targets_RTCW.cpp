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
// Targets_RTCW.cpp - Return To Castle Wolfenstein target_* and effect entities
#include "ModelEntity.h"
#include "../g_local.h"
#include "../explosionInfo.h"
#include <api/coreAPI.h>

//
// TargetLock - sets the key needed to open the targeted doors
// (0 unlocks them, -1 locks them until another target_lock)
//
class TargetLock : public BaseEntity {
	int key;
public:
	TargetLock() {
		key = 0;
	}
	DECLARE_CLASS( TargetLock );
	virtual void setKeyValue(const char *k, const char *value) {
		if(!_stricmp(k,"key")) {
			key = atoi(value);
		} else {
			BaseEntity::setKeyValue(k,value);
		}
	}
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator) {
		if(hasTarget() == false)
			return;
		arraySTD_c<BaseEntity*> ents;
		G_GetEntitiesWithTargetName(getTarget(),ents);
		for(u32 i = 0; i < ents.size(); i++) {
			ents[i]->setDoorKey(key);
		}
	}
};
DEFINE_CLASS(TargetLock, "BaseEntity");
DEFINE_CLASS_ALIAS(TargetLock, target_lock);

//
// TargetEffect - explosions, smoke and debris
//
enum targetEffectFlags_e {
	TEF_TNT = 1,
	TEF_EXPLODE = 2,
	TEF_SMOKE = 4,
	TEF_RUBBLE = 8,
};
class TargetEffect : public BaseEntity {
	float dmg; // blast radius
	str type; // material of debris
public:
	TargetEffect() {
		dmg = 0.f;
		type = "wood";
	}
	DECLARE_CLASS( TargetEffect );
	virtual void setKeyValue(const char *key, const char *value) {
		if(!_stricmp(key,"dmg")) {
			dmg = atof(value);
		} else if(!_stricmp(key,"type")) {
			type = value;
		} else {
			BaseEntity::setKeyValue(key,value);
		}
	}
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator) {
		if(spawnFlags & (TEF_TNT | TEF_EXPLODE)) {
			explosionInfo_s ex;
			ex.radius = (dmg > 1.f) ? dmg : 1.f;
			ex.force = 100.f;
			ex.spriteRadius = (dmg > 64.f) ? (dmg * 0.5f) : 32.f;
			ex.materialName = "rocketExplosion";
			G_Explosion(getOrigin(),ex);
			G_StartSoundAtPoint(G_FirstExistingSound("sound/weapons/rocket/rocklx1a.wav"),getOrigin());
		}
		if(spawnFlags & TEF_RUBBLE) {
			// TODO: debris models
			G_StartSoundAtPoint(G_GetBreakSound(type),getOrigin());
		}
		// TODO: smoke
		activateTargets(activator);
	}
};
DEFINE_CLASS(TargetEffect, "BaseEntity");
DEFINE_CLASS_ALIAS(TargetEffect, target_effect);

// Not implemented yet, these only pass activation to their targets, so scripts work
DEFINE_CLASS_ALIAS(BaseEntity, target_smoke);
DEFINE_CLASS_ALIAS(BaseEntity, shooter_tesla);
// RTCW dynamic light (style, toggled by scripts), the static lighting is in lightmaps
DEFINE_CLASS_ALIAS(BaseEntity, dlight);
// portal sky camera
DEFINE_CLASS_ALIAS(BaseEntity, props_skyportal);
