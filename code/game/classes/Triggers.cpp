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
// Triggers.cpp - FAKK/MoHAA style trigger classes used by Quake3, RTCW and MoHAA maps
#include "Triggers.h"
#include "Mover.h"
#include "ModelEntity.h"
#include "../g_local.h"
#include <api/sndAPI.h>
#include <api/coreAPI.h>
#include <shared/autoCvar.h>

static aCvar_c g_printTriggerActivations("g_printTriggerActivations","0");

//
// TriggerRelay
//
DEFINE_CLASS(TriggerRelay, "Trigger");
DEFINE_CLASS_ALIAS(TriggerRelay, target_relay);
DEFINE_CLASS_ALIAS(TriggerRelay, trigger_relay);

// Quake3 target_relay spawnflags
#define RELAY_RANDOM 4

TriggerRelay::TriggerRelay() {
	// relays can fire every time they are triggered
	delayBetweenTriggers = 0;
}
void TriggerRelay::onTriggerContact(class ModelEntity *ent) {
	// relays are not touchable
}
void TriggerRelay::triggerBy(class BaseEntity *from, class BaseEntity *activator) {
	if(g_printTriggerActivations.getInt()) {
		g_core->Print("TriggerRelay::triggerBy: %s (targetname %s, target %s)\n",getClassName(),getTargetName(),getTarget());
	}
	tryToFire(activator);
}
void TriggerRelay::onTriggerFired(class BaseEntity *activator) {
	if((spawnFlags & RELAY_RANDOM) && hasTarget()) {
		// activate a single random target
		arraySTD_c<BaseEntity *> ents;
		G_GetEntitiesWithTargetName(getTarget(),ents);
		if(ents.size()) {
			u32 pick = u32(G_randomFloat(0.f,float(ents.size()) - 0.001f));
			if(pick >= ents.size())
				pick = ents.size() - 1;
			ents[pick]->triggerBy(this,activator);
		}
		return;
	}
	Trigger::onTriggerFired(activator);
}

//
// TargetDelay
//
DEFINE_CLASS(TargetDelay, "TriggerRelay");
DEFINE_CLASS_ALIAS(TargetDelay, target_delay);

TargetDelay::TargetDelay() {
	// Quake3 target_delay default delay is 1 second
	targetsDelay = 1000;
}
void TargetDelay::setKeyValue(const char *key, const char *value) {
	if(!_stricmp(key,"wait") || !_stricmp(key,"delay")) {
		// for target_delay "wait" is the delay before activating targets
		targetsDelay = int(atof(value) * 1000.f);
	} else if(!_stricmp(key,"random")) {
		// random part of the delay is applied by delaying the whole activation
		TriggerRelay::setKeyValue(key,value);
	} else {
		TriggerRelay::setKeyValue(key,value);
	}
}

//
// TriggerAlways
//
DEFINE_CLASS(TriggerAlways, "Trigger");
DEFINE_CLASS_ALIAS(TriggerAlways, trigger_always);

TriggerAlways::TriggerAlways() {
	delayBetweenTriggers = -1;
}
void TriggerAlways::postSpawn() {
	// Quake3 fires trigger_always 300 msec after spawning, when all entities exist
	activateTargetsDelayed(0,300);
}
void TriggerAlways::onTriggerContact(class ModelEntity *ent) {

}

//
// TriggerHurt
//
DEFINE_CLASS(TriggerHurt, "Trigger");
DEFINE_CLASS_ALIAS(TriggerHurt, trigger_hurt);

// Quake3 trigger_hurt spawnflags
#define HURT_START_OFF		1
#define HURT_TOGGLE			2
#define HURT_SILENT			4
#define HURT_NO_PROTECTION	8
#define HURT_SLOW			16

TriggerHurt::TriggerHurt() {
	damageAmount = 5;
	// Quake3 hurts every server frame (50 msec), or once per second with SLOW flag
	damageInterval = 50;
	delayBetweenTriggers = 0;
}
void TriggerHurt::setKeyValue(const char *key, const char *value) {
	if(!_stricmp(key,"dmg") || !_stricmp(key,"damage")) {
		damageAmount = atoi(value);
	} else {
		Trigger::setKeyValue(key,value);
	}
}
void TriggerHurt::postSpawn() {
	if(spawnFlags & HURT_SLOW) {
		damageInterval = 1000;
	}
	if(spawnFlags & HURT_START_OFF) {
		setTriggerEnabled(false);
	}
}
void TriggerHurt::onTriggerContact(class ModelEntity *ent) {
	if(isTriggerEnabled() == false || ent == 0)
		return;
	u32 entNum = ent->getEntNum();
	if(entNum >= nextDamageTimes.size()) {
		u32 oldSize = nextDamageTimes.size();
		nextDamageTimes.resize(entNum + 1);
		for(u32 i = oldSize; i < nextDamageTimes.size(); i++) {
			nextDamageTimes[i] = 0;
		}
	}
	if(g_time < nextDamageTimes[entNum])
		return;
	nextDamageTimes[entNum] = g_time + damageInterval;
	if(g_printTriggerActivations.getInt()) {
		g_core->Print("TriggerHurt: damaging entity %i by %i\n",entNum,damageAmount);
	}
	ent->damage(damageAmount);
}
void TriggerHurt::triggerBy(class BaseEntity *from, class BaseEntity *activator) {
	// Quake3 hurt_use toggles the trigger
	setTriggerEnabled(!isTriggerEnabled());
}

//
// TriggerUse
//
DEFINE_CLASS(TriggerUse, "Trigger");
DEFINE_CLASS_ALIAS(TriggerUse, trigger_use);

TriggerUse::TriggerUse() {
	// MoHAA trigger_use default wait is 1 second
	delayBetweenTriggers = 1000;
}
void TriggerUse::onTriggerContact(class ModelEntity *ent) {
	// fired only by "use" key (see Player::onUseKeyDown)
}
void TriggerUse::onUsedBy(class BaseEntity *user) {
	if(g_printTriggerActivations.getInt()) {
		g_core->Print("TriggerUse::onUsedBy: %s (targetname %s, target %s)\n",getClassName(),getTargetName(),getTarget());
	}
	tryToFire(user);
}
DEFINE_CLASS(TriggerUseOnce, "TriggerUse");
DEFINE_CLASS_ALIAS(TriggerUseOnce, trigger_useonce);

TriggerUseOnce::TriggerUseOnce() {
	delayBetweenTriggers = -1;
}

//
// AITrigger
//
DEFINE_CLASS(AITrigger, "Trigger");
DEFINE_CLASS_ALIAS(AITrigger, ai_trigger);

#define AITRIGGER_STARTOFF 1

AITrigger::AITrigger() {
	delayBetweenTriggers = -1;
}
void AITrigger::setKeyValue(const char *key, const char *value) {
	if(!_stricmp(key,"ainame")) {
		aiName = value;
	} else {
		Trigger::setKeyValue(key,value);
	}
}
void AITrigger::postSpawn() {
	Trigger::postSpawn();
	if(spawnFlags & AITRIGGER_STARTOFF) {
		setTriggerEnabled(false);
	}
}
void AITrigger::onTriggerContact(class ModelEntity *ent) {
	if(ent->getEntNum() < MAX_CLIENTS) {
		tryToFire(ent);
	}
}
void AITrigger::triggerBy(class BaseEntity *from, class BaseEntity *activator) {
	// "alertentity" and targets only turn it on, it must be touched
	setTriggerEnabled(true);
}
void AITrigger::onTriggerFired(class BaseEntity *activator) {
	if(g_printTriggerActivations.getInt()) {
		g_core->Print("AITrigger::onTriggerFired: ainame %s, target %s\n",aiName.c_str(),getTarget());
	}
	G_WolfScript_StartScript(aiName,getTarget());
}

//
// TriggerSpeaker
//
DEFINE_CLASS(TriggerSpeaker, "BaseEntity");
DEFINE_CLASS_ALIAS(TriggerSpeaker, target_speaker);

// Quake3 target_speaker spawnflags
#define SPEAKER_LOOPED_ON	1
#define SPEAKER_LOOPED_OFF	2
#define SPEAKER_GLOBAL		4
#define SPEAKER_ACTIVATOR	8

TriggerSpeaker::TriggerSpeaker() {
	soundIndex = 0;
	bLooping = false;
	wait = 0;
	random = 0;
}
void TriggerSpeaker::setKeyValue(const char *key, const char *value) {
	if(!_stricmp(key,"noise")) {
		noise = value;
	} else if(!_stricmp(key,"wait")) {
		wait = int(atof(value) * 1000.f);
	} else if(!_stricmp(key,"random")) {
		random = int(atof(value) * 1000.f);
	} else {
		BaseEntity::setKeyValue(key,value);
	}
}
void TriggerSpeaker::postSpawn() {
	if(noise.length()) {
		// "*" prefixed names are player gender sounds; resolved by the client
		soundIndex = G_SoundIndex(noise);
	}
	bLooping = (spawnFlags & SPEAKER_LOOPED_ON) != 0;
	if(bLooping) {
		setLoopSound(noise);
	}
}
void TriggerSpeaker::triggerBy(class BaseEntity *from, class BaseEntity *activator) {
	if(spawnFlags & (SPEAKER_LOOPED_ON | SPEAKER_LOOPED_OFF)) {
		bLooping = !bLooping;
		setLoopSound(bLooping ? noise.c_str() : 0);
	} else if(soundIndex) {
		if(spawnFlags & SPEAKER_ACTIVATOR) {
			G_StartSoundIndex(soundIndex,activator,0,SND_CHAN_VOICE);
		} else {
			vec3_c pos = getOrigin();
			// SPEAKER_GLOBAL is heard everywhere
			G_StartSoundIndex(soundIndex,this,&pos,SND_CHAN_VOICE,1.f,(spawnFlags & SPEAKER_GLOBAL) ? 0.f : 1.f);
		}
	}
	if(g_printTriggerActivations.getInt()) {
		g_core->Print("TriggerSpeaker::triggerBy: %s (looping %i)\n",noise.c_str(),bLooping);
	}
}

DEFINE_CLASS(TriggerAIDoor, "Trigger");
DEFINE_CLASS_ALIAS(TriggerAIDoor, trigger_aidoor);

void TriggerAIDoor::onAIContact(class BaseEntity *ai) {
	if(hasTarget() == false)
		return;
	arraySTD_c<BaseEntity*> ents;
	G_GetEntitiesWithTargetName(getTarget(),ents);
	for(u32 i = 0; i < ents.size(); i++) {
		// open closed doors only, RTCW doors close by themselves
		if(ents[i]->isClosedDoor()) {
			ents[i]->triggerBy(this,ai);
		}
	}
}
