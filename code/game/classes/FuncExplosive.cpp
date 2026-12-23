/*
============================================================================
Copyright (C) 2016 V.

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
// FuncExplosive.cpp
#include "FuncExplosive.h"
#include "../g_local.h"
#include "../explosionInfo.h"
#include <api/coreAPI.h>
#include <math/aabb.h>

#define RTCW_STARTINVIS 1

DEFINE_CLASS(FuncExplosive, "ModelEntity");
DEFINE_CLASS_ALIAS(FuncExplosive, func_explosive);
 
FuncExplosive::FuncExplosive() {
	health = 100;
	bTakeDamage = true;
	blastRadius = 0.f;
}
void FuncExplosive::setKeyValue(const char *key, const char *value) {
	if(!_stricmp(key,"type")) {
		this->type = value;
	} else if(!_stricmp(key,"dmg")) {
		// explosion damages everything around
		this->blastRadius = atof(value);
	} else {
		ModelEntity::setKeyValue(key,value);
	}
}
void FuncExplosive::postSpawn() {
	// rigid body physics hack, enable physics only for suitable entities
	if(!stricmp(type,"glass") || !stricmp(type,"fabric") || getAbsBounds().hasExtentSmallerThan(8.f)) {
		bRigidBodyPhysicsEnabled = false;
	}
	if(spawnFlags & RTCW_STARTINVIS) {
		// RTCW start_invis
		this->hideEntity();
	} else {
		ModelEntity::postSpawn();
	}
}
void FuncExplosive::triggerBy(class BaseEntity *from, class BaseEntity *activator) {
	if(spawnFlags & RTCW_STARTINVIS) {
		// first activation shows it
		spawnFlags &= ~RTCW_STARTINVIS;
		this->showEntity();
		ModelEntity::postSpawn();
		return;
	}
	if(health > 0) {
		health = 0;
		onDeath();
	}
}
void FuncExplosive::onDeath() {
	if(bTakeDamage == false)
		return; // already broken
	bTakeDamage = false;
	health = -1;
	vec3_c center = getAbsBounds().getCenter();
	if(type.length()) {
		G_StartSoundAtPoint(G_GetBreakSound(type),center);
	}
	if(blastRadius > 1.f) {
		explosionInfo_s ex;
		ex.radius = blastRadius;
		ex.force = 100.f;
		ex.spriteRadius = blastRadius * 0.5f;
		ex.materialName = "rocketExplosion";
		G_Explosion(center,ex);
	}
	activateTargets(this);
	hideEntity();
	destroyPhysicsObject();
	removeAfterDelay(0);
}
void FuncExplosive::printInfo() const {
	g_core->Print("FuncExplosive::type: %s\n",type.c_str());
	ModelEntity::printInfo();
}