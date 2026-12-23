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
// Targets.cpp - Quake3 target_* point entities and info_null
#include "Targets.h"
#include "AI_RTCW_Base.h"
#include "Player.h"
#include "../g_local.h"
#include <api/coreAPI.h>
#include <api/serverAPI.h>
#include <stdio.h>

//
// TargetGive
//
DEFINE_CLASS(TargetGive, "BaseEntity");
DEFINE_CLASS_ALIAS(TargetGive, target_give);

void TargetGive::triggerBy(class BaseEntity *from, class BaseEntity *activator) {
	Player *pl = dynamic_cast<Player*>(activator);
	if(pl == 0 || hasTarget() == false)
		return;
	// let the player pick up every targeted item
	arraySTD_c<BaseEntity *> ents;
	G_GetEntitiesWithTargetName(getTarget(),ents);
	for(u32 i = 0; i < ents.size(); i++) {
		ents[i]->doUse(pl);
	}
}

//
// TargetRemovePowerups
//
DEFINE_CLASS(TargetRemovePowerups, "BaseEntity");
DEFINE_CLASS_ALIAS(TargetRemovePowerups, target_remove_powerups);

void TargetRemovePowerups::triggerBy(class BaseEntity *from, class BaseEntity *activator) {
	// TODO: remove powerups once Qio has them
}

//
// TargetPrint
//
DEFINE_CLASS(TargetKill, "BaseEntity");
DEFINE_CLASS_ALIAS(TargetKill, target_kill);

void TargetKill::triggerBy(class BaseEntity *from, class BaseEntity *activator) {
	if((spawnFlags & 1) && activator) {
		activator->damage(100000);
	}
	if(hasTarget() == false)
		return;
	arraySTD_c<BaseEntity*> ents;
	G_GetEntitiesWithTargetName(getTarget(),ents);
	for(u32 i = 0; i < ents.size(); i++) {
		BaseEntity *e = ents[i];
		if(e == activator || e == this)
			continue;
		AI_RTCW_Base *ai = dynamic_cast<AI_RTCW_Base*>(e);
		if(ai) {
			ai->deactivate();
			continue;
		}
		e->removeAfterDelay(0);
	}
}

DEFINE_CLASS(TargetPrint, "BaseEntity");
DEFINE_CLASS_ALIAS(TargetPrint, target_print);

// Quake3 target_print spawnflags
#define PRINT_PRIVATE 4

void TargetPrint::setKeyValue(const char *key, const char *value) {
	if(!_stricmp(key,"message")) {
		message = value;
	} else {
		BaseEntity::setKeyValue(key,value);
	}
}
void TargetPrint::triggerBy(class BaseEntity *from, class BaseEntity *activator) {
	if(message.length() == 0)
		return;
	str safe = message;
	safe.removeCharacter('"');
	char buf[1024];
	_snprintf(buf,sizeof(buf),"cp \"%s\"",safe.c_str());
	buf[sizeof(buf)-1] = 0;
	int clientNum = -1;
	if((spawnFlags & PRINT_PRIVATE) && activator && dynamic_cast<Player*>(activator)) {
		clientNum = activator->getEntNum();
	}
	g_server->SendServerCommand(clientNum,buf);
}

//
// TargetLocation
//
DEFINE_CLASS(TargetLocation, "BaseEntity");
DEFINE_CLASS_ALIAS(TargetLocation, target_location);

void TargetLocation::setKeyValue(const char *key, const char *value) {
	if(!_stricmp(key,"message")) {
		message = value;
	} else {
		BaseEntity::setKeyValue(key,value);
	}
}

//
// InfoNull
//
DEFINE_CLASS(InfoNull, "BaseEntity");
DEFINE_CLASS_ALIAS(InfoNull, info_null);

void InfoNull::postSpawn() {
	// Quake3 removes info_null right after spawning
	removeAfterDelay(0);
}
