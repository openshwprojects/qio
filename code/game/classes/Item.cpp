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
#include <api/sndAPI.h>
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
	// Quake3/RTCW: targeted items aren't present at start, using them spawns them
	if(getTargetName()[0]) {
		bAvailable = false;
		hideEntity();
	}
}
void Item::triggerBy(class BaseEntity *from, class BaseEntity *activator) {
	bAvailable = true;
	showEntity();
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
// Quake3 sounds first, then RTCW sounds
const char *Item::getPickupSound() const {
	switch(itemKind) {
		case IK_HEALTH:
			if(amount <= 5)
				return G_FirstExistingSound("sound/items/s_health.wav","sound/pickup/health/health_pickup.wav");
			if(amount >= 50)
				return G_FirstExistingSound("sound/items/l_health.wav","sound/pickup/health/health_pickup.wav");
			return G_FirstExistingSound("sound/items/n_health.wav","sound/pickup/health/health_pickup.wav");
		case IK_MEGAHEALTH:
			return G_FirstExistingSound("sound/items/m_health.wav","sound/pickup/health/health_pickup.wav");
		case IK_ARMOR:
			return G_FirstExistingSound(amount <= 5 ? "sound/misc/ar1_pkup.wav" : "sound/misc/ar2_pkup.wav","sound/pickup/armor/body_pickup.wav");
		case IK_AMMO:
			return G_FirstExistingSound("sound/misc/am_pkup.wav","sound/misc/am_pkup.wav");
		case IK_POWERUP:
			return G_FirstExistingSound("sound/items/quaddamage.wav");
		case IK_HOLDABLE:
			return G_FirstExistingSound("sound/items/holdable.wav","sound/pickup/holdable/get_stamina.wav");
		default:
			return G_FirstExistingSound("sound/misc/w_pkup.wav","sound/pickup/treasure/gold.wav");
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
	G_StartSound(getPickupSound(),pl,0,SND_CHAN_ITEM);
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
		vec3_c pos = getOrigin();
		G_StartSound(G_FirstExistingSound("sound/items/respawn1.wav"),0,&pos,SND_CHAN_AUTO);
		return;
	}
	ModelEntity::processEvent(ev);
}
