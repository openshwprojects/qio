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
// Triggers.h - FAKK/MoHAA style trigger classes used by Quake3, RTCW and MoHAA maps
#ifndef __TRIGGERS_H__
#define __TRIGGERS_H__

#include "Trigger.h"

// target_relay / trigger_relay: fires its targets when triggered (never by touch)
class TriggerRelay : public Trigger {
public:
	TriggerRelay();
	DECLARE_CLASS( TriggerRelay );

	virtual void onTriggerContact(class ModelEntity *ent);
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator);
protected:
	virtual void onTriggerFired(class BaseEntity *activator);
};

// target_delay: like a relay, but "wait" is the delay before targets are activated
class TargetDelay : public TriggerRelay {
public:
	TargetDelay();
	DECLARE_CLASS( TargetDelay );

	virtual void setKeyValue(const char *key, const char *value);
};

// trigger_always: fires its targets once, shortly after the level starts
class TriggerAlways : public Trigger {
public:
	TriggerAlways();
	DECLARE_CLASS( TriggerAlways );

	virtual void postSpawn();
	virtual void onTriggerContact(class ModelEntity *ent);
};

// trigger_hurt: damages entities touching it
class TriggerHurt : public Trigger {
	int damageAmount;
	// msec between damages of the same entity
	int damageInterval;
	arraySTD_c<u32> nextDamageTimes;
public:
	TriggerHurt();
	DECLARE_CLASS( TriggerHurt );

	virtual void setKeyValue(const char *key, const char *value);
	virtual void postSpawn();
	virtual void onTriggerContact(class ModelEntity *ent);
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator);
};

// trigger_use / trigger_useonce (MoHAA): fires when player presses "use" inside it
class TriggerUse : public Trigger {
public:
	TriggerUse();
	DECLARE_CLASS( TriggerUse );

	virtual bool isUseTrigger() const {
		return true;
	}
	virtual void onTriggerContact(class ModelEntity *ent);
	void onUsedBy(class BaseEntity *user);
};
class TriggerUseOnce : public TriggerUse {
public:
	TriggerUseOnce();
	DECLARE_CLASS( TriggerUseOnce );
};
// ai_trigger (RTCW): when the player touches it, runs "trigger <target>" block of the character
// (or player) named by "ainame". Works once by default.
class AITrigger : public Trigger {
	str aiName;
protected:
	virtual void onTriggerFired(class BaseEntity *activator);
public:
	AITrigger();
	DECLARE_CLASS( AITrigger );

	virtual void setKeyValue(const char *key, const char *value);
	virtual void postSpawn();
	virtual void onTriggerContact(class ModelEntity *ent);
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator);
};
// trigger_aidoor (RTCW): RTCW characters touching it open the targeted doors; players don't trigger it
class TriggerAIDoor : public Trigger {
public:
	DECLARE_CLASS( TriggerAIDoor );
	virtual void onTriggerContact(class ModelEntity *ent) { }
	virtual bool isAIDoorTrigger() const {
		return true;
	}
	void onAIContact(class BaseEntity *ai);
};

// target_speaker: sound emitter. Qio has no audio module yet,
// so the sound is only registered and its state is tracked.
class TriggerSpeaker : public BaseEntity {
	str noise;
	int soundIndex;
	bool bLooping;
	// msec, for non-looped speakers that play automatically
	int wait;
	int random;
public:
	TriggerSpeaker();
	DECLARE_CLASS( TriggerSpeaker );

	virtual void setKeyValue(const char *key, const char *value);
	virtual void postSpawn();
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator);
	const char *getNoise() const {
		return noise;
	}
	bool isLooping() const {
		return bLooping;
	}
};

#endif // __TRIGGERS_H__
