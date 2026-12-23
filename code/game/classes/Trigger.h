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
// Trigger.h - base class for all triggers (Quake3/MoHAA trigger_multiple)
#ifndef __TRIGGER_H__
#define __TRIGGER_H__

#include "BaseEntity.h"

class Trigger : public BaseEntity {
	// trigger collision models
	class cMod_i *triggerModel;
	bool bTriggerable;
protected:
	// minimum time between activations in msec, -1 means "trigger once"
	// ("wait" key in seconds, Quake3 default is 0.5)
	int delayBetweenTriggers;
	// +/- random variation of delayBetweenTriggers in msec ("random" key)
	int randomDelayBetweenTriggers;
	// targets are activated this long after the trigger fires ("delay" key, MoHAA)
	int targetsDelay;
	// time when the trigger may fire again
	u32 nextTriggerTime;
	// disabled triggers ignore touches and activations
	bool bTriggerEnabled;

	// called when the trigger fires; by default activates our targets
	virtual void onTriggerFired(class BaseEntity *activator);
	// fires the trigger if it's allowed (enabled, "wait" time passed, not a used "once" trigger)
	bool tryToFire(class BaseEntity *activator);
public:
	Trigger();
	~Trigger();

	DECLARE_CLASS( Trigger );

	void setTriggerModel(const char *modName);
	void setTriggerEnabled(bool b) {
		bTriggerEnabled = b;
	}
	bool isTriggerEnabled() const {
		return bTriggerEnabled;
	}
	// true for triggers activated by pressing "use" inside them instead of by touch
	virtual bool isAIDoorTrigger() const {
		return false;
	}
	virtual bool isUseTrigger() const {
		return false;
	}

	// called when a player (or other entity) touches the trigger
	virtual void onTriggerContact(class ModelEntity *ent);
	// called when trigger is targeted by other entity (Quake3 Use_Multi)
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator);
	virtual void setKeyValue(const char *key, const char *value);
	virtual void getLocalBounds(aabb &out) const;
};

u32 G_BoxTriggers(const aabb &bb, arraySTD_c<class Trigger*> &out);

#endif // __TRIGGER_H__

