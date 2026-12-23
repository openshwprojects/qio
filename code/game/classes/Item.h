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
// Item.h - base class for pickup items (health, armor, ammo, powerups)
#ifndef __ITEM_H__
#define __ITEM_H__

#include "ModelEntity.h"

enum itemKind_e {
	IK_GENERIC,
	IK_HEALTH,
	// Quake3 megahealth, can go above 100
	IK_MEGAHEALTH,
	IK_ARMOR,
	IK_AMMO,
	IK_POWERUP,
	IK_HOLDABLE,
	IK_TEAM,
};

class Item : public ModelEntity {
	// model candidates, the first one that exists is used
	// (one class is shared by Quake3 and RTCW, they use different models)
	str modelNames[2];
	bool bAvailable;
protected:
	itemKind_e itemKind;
	// health/armor/ammo amount
	int amount;
	// msec, 0 means "never respawn"
	int respawnDelay;

	void setItemInfo(itemKind_e kind, int newAmount, int respawnSeconds, const char *model0, const char *model1 = 0);
	virtual void processEvent(class eventBaseAPI_i *ev);
	// returns false if the player can't use this item now (for example full health)
	virtual bool applyToPlayer(class Player *pl);
public:
	Item();

	DECLARE_CLASS( Item );

	virtual void postSpawn();
	// targeted items appear when triggered
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator);
	// called when player touches the item; returns true if the item was picked up
	bool pickupBy(class Player *pl);
	// sound played when the item is picked up (0 if none)
	const char *getPickupSound() const;
	virtual bool doUse(class Player *activator);

	bool isAvailable() const {
		return bAvailable;
	}
	itemKind_e getItemKind() const {
		return itemKind;
	}
	int getAmount() const {
		return amount;
	}
};

#endif // __ITEM_H__

