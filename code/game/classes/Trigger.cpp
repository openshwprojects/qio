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
// Trigger.cpp - base class for all triggers
#include "Trigger.h"
#include "ModelEntity.h"
#include "../g_local.h"
#include <api/cmAPI.h>
#include <api/coreAPI.h>
#include <shared/entityType.h>
#include "../mohScript.h"

static arraySTD_c<Trigger*> g_triggers;

DEFINE_CLASS(Trigger, "BaseEntity");
DEFINE_CLASS_ALIAS(Trigger, idTrigger_Multi);
// Quake3 / MoHAA / RTCW
DEFINE_CLASS_ALIAS(Trigger, trigger_multiple);

Trigger::Trigger() {
	this->setEntityType(ET_TRIGGER);
	g_triggers.push_back(this);
	this->triggerModel = 0;
	this->bTriggerable = true;
	// Quake3 trigger_multiple default "wait" is 0.5 seconds
	this->delayBetweenTriggers = 500;
	this->randomDelayBetweenTriggers = 0;
	this->targetsDelay = 0;
	this->nextTriggerTime = 0;
	this->bTriggerEnabled = true;
}
Trigger::~Trigger() {
	g_triggers.remove(this);
}
void Trigger::setTriggerModel(const char *modName) {
	if(cm == 0) {
		g_core->RedWarning("Trigger::setTriggerModel: CM module not present\n");
		return;
	}
	this->triggerModel = cm->registerModel(modName);
	this->recalcABSBounds();
}
void Trigger::onTriggerFired(class BaseEntity *activator) {
	activateTargetsDelayed(activator,targetsDelay);
}
bool Trigger::tryToFire(class BaseEntity *activator) {
	if(bTriggerEnabled == false)
		return false;
	if(bTriggerable == false)
		return false;
	if(g_time < nextTriggerTime)
		return false;
	if(delayBetweenTriggers < 0) {
		// "trigger once"
		bTriggerable = false;
	} else {
		int wait = delayBetweenTriggers;
		if(randomDelayBetweenTriggers) {
			wait += int(G_randomFloat(-1.f,1.f) * float(randomDelayBetweenTriggers));
		}
		if(wait < 0)
			wait = 0;
		nextTriggerTime = g_time + wait;
	}
	// MoHAA scripts: "$trigger waittill trigger"
	G_MohScript_EntityEvent(this, "trigger");
	onTriggerFired(activator);
	return true;
}
void Trigger::onTriggerContact(class ModelEntity *ent) {
	tryToFire(ent);
}
void Trigger::triggerBy(class BaseEntity *from, class BaseEntity *activator) {
	tryToFire(activator);
}
void Trigger::setKeyValue(const char *key, const char *value) {
	if(!_stricmp(key,"model")) {
		this->setTriggerModel(value);
	} else if(!_stricmp(key,"wait")) {
		float wait = atof(value);
		if(wait < 0.f) {
			delayBetweenTriggers = -1;
		} else {
			delayBetweenTriggers = int(wait * 1000.f);
		}
	} else if(!_stricmp(key,"random")) {
		randomDelayBetweenTriggers = int(atof(value) * 1000.f);
	} else if(!_stricmp(key,"delay")) {
		targetsDelay = int(atof(value) * 1000.f);
	} else {
		BaseEntity::setKeyValue(key,value);
	}
}
void Trigger::getLocalBounds(aabb &out) const {
	if(triggerModel) {
		triggerModel->getBounds(out);
	} else {
		out.fromHalfSize(4.f);
	}
}

u32 G_BoxTriggers(const aabb &bb, arraySTD_c<Trigger*> &out) {
	out.clear();
	// TODO: speed this up with kd tree
	for(u32 i = 0; i < g_triggers.size(); i++) {
		Trigger *t = g_triggers[i];
		const aabb &tBB = t->getAbsBounds();
		if(tBB.intersect(bb)) {
			out.push_back(t);
		}
	}
	return out.size();
}

