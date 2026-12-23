/*
============================================================================
Copyright (C) 2012 V.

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
// Item.cpp - base class for pickup items (health, armor, ammo, powerups)
#include "Item.h"
#include "Player.h"
#include "../g_local.h"
#include <api/vfsAPI.h>
#include <api/coreAPI.h>
#include <shared/eventBaseAPI.h>
#include <shared/autoCvar.h>

static aCvar_c g_printItemPickups("g_printItemPickups","0");

DEFINE_CLASS(Item, "ModelEntity");

Item::Item() {
	bUseDynamicConvexForTrimeshCMod = true;
	bUseRModelToCreateDynamicCVXShape = true;
	bAvailable = true;
	itemKind = IK_GENERIC;
	amount = 0;
	respawnDelay = 0;
}
void Item::setItemInfo(itemKind_e kind, int newAmount, int respawnSeconds, const char *model0, const char *model1) {
	itemKind = kind;
	amount = newAmount;
	respawnDelay = respawnSeconds * 1000;
	modelNames[0] = model0 ? model0 : "";
	modelNames[1] = model1 ? model1 : "";
}
void Item::postSpawn() {
	if(getRenderModelName()[0] == 0) {
		// pick the first model that exists in the mounted game data
		for(u32 i = 0; i < 2; i++) {
			if(modelNames[i].length() && g_vfs->FS_FileExists(modelNames[i])) {
				setRenderModel(modelNames[i]);
				// RTCW items are placed on the floor
				if(modelNames[i].hasExt("mdc")) {
					dropToFloor(0.f);
				}
				break;
			}
		}
	}
	ModelEntity::postSpawn();
}
bool Item::applyToPlayer(class Player *pl) {
	switch(itemKind) {
		case IK_HEALTH:
			// normal health items don't go above 100
			return pl->addHealth(amount,100);
		case IK_MEGAHEALTH:
			return pl->addHealth(amount,200);
		case IK_ARMOR:
			return pl->addArmor(amount,200);
		case IK_TEAM:
			// team items need a team game mode
			return false;
		default:
			// ammo, powerups and holdables have no effect yet, but they are collected
			return true;
	}
}
bool Item::pickupBy(class Player *pl) {
	if(bAvailable == false || pl == 0)
		return false;
	if(applyToPlayer(pl) == false)
		return false;
	if(g_printItemPickups.getInt()) {
		g_core->Print("Item::pickupBy: %s picked up %s (amount %i)\n",pl->getNetName(),getClassName(),amount);
	}
	// targets of the item are fired when it's picked up (Quake3 Touch_Item)
	activateTargets(pl);
	bAvailable = false;
	hideEntity();
	if(respawnDelay > 0) {
		postEvent(g_time + respawnDelay,"itemRespawn");
	}
	return true;
}
bool Item::doUse(class Player *activator) {
	pickupBy(activator);
	return true; // items are not carried
}
void Item::processEvent(class eventBaseAPI_i *ev) {
	if(!_stricmp(ev->getEventName(),"itemRespawn")) {
		bAvailable = true;
		showEntity();
		return;
	}
	ModelEntity::processEvent(ev);
}
