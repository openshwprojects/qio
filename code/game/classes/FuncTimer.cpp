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
// FuncTimer.cpp - Quake3 func_timer, func_bobbing and func_pendulum
#include "FuncTimer.h"
#include "../g_local.h"
#include <api/coreAPI.h>
#include <api/cmAPI.h>
#include <shared/eventBaseAPI.h>
#include <math/aabb.h>
#include <math/math.h>
#include <stdio.h>

//
// FuncTimer
//
DEFINE_CLASS(FuncTimer, "BaseEntity");
DEFINE_CLASS_ALIAS(FuncTimer, func_timer);

#define TIMER_START_ON 1

FuncTimer::FuncTimer() {
	wait = 1000;
	random = 0;
	bOn = false;
	generation = 0;
}
void FuncTimer::setKeyValue(const char *key, const char *value) {
	if(!_stricmp(key,"wait")) {
		wait = int(atof(value) * 1000.f);
	} else if(!_stricmp(key,"random")) {
		random = int(atof(value) * 1000.f);
	} else {
		BaseEntity::setKeyValue(key,value);
	}
}
void FuncTimer::postSpawn() {
	BaseEntity::postSpawn();
	// Quake3 clamps random so the delay never becomes negative
	if(random >= wait && wait > 0) {
		random = wait - 50;
	}
	if(spawnFlags & TIMER_START_ON) {
		bOn = true;
		scheduleNextShot();
	}
}
void FuncTimer::scheduleNextShot() {
	int delay = wait;
	if(random) {
		delay += int(G_randomFloat(-1.f,1.f) * float(random));
	}
	if(delay < 1)
		delay = 1;
	char buf[16];
	sprintf(buf,"%i",generation);
	postEvent(g_time + delay,"timerThink",buf);
}
void FuncTimer::processEvent(class eventBaseAPI_i *ev) {
	if(!_stricmp(ev->getEventName(),"timerThink")) {
		if(bOn == false)
			return;
		// ignore shots scheduled before the timer was switched off and on again
		if(ev->getArg(0) && atoi(ev->getArg(0)) != generation)
			return;
		activateTargets(this);
		scheduleNextShot();
		return;
	}
	BaseEntity::processEvent(ev);
}
void FuncTimer::triggerBy(class BaseEntity *from, class BaseEntity *activator) {
	// toggle the timer; when switched on, it fires immediately
	generation++;
	bOn = !bOn;
	if(bOn) {
		activateTargets(activator);
		scheduleNextShot();
	}
}

//
// FuncBobbing
//
DEFINE_CLASS(FuncBobbing, "ModelEntity");
DEFINE_CLASS_ALIAS(FuncBobbing, func_bobbing);

#define BOBBING_X_AXIS 1
#define BOBBING_Y_AXIS 2

FuncBobbing::FuncBobbing() {
	bRigidBodyPhysicsEnabled = false;
	height = 32.f;
	period = 4.f;
	phase = 0.f;
	bBasePosSet = false;
	// moving inline models leave their PVS bounds
	pvsBoundsSkinWidth = 64.f;
}
void FuncBobbing::setKeyValue(const char *key, const char *value) {
	if(!_stricmp(key,"height")) {
		height = atof(value);
	} else if(!_stricmp(key,"speed")) {
		period = atof(value);
		if(period <= 0.f)
			period = 4.f;
	} else if(!_stricmp(key,"phase")) {
		phase = atof(value);
	} else {
		ModelEntity::setKeyValue(key,value);
	}
}
void FuncBobbing::postSpawn() {
	ModelEntity::postSpawn();
	basePos = getOrigin();
	bBasePosSet = true;
	pvsBoundsSkinWidth = fabs(height) + 16.f;
}
void FuncBobbing::runFrame() {
	if(bBasePosSet == false) {
		basePos = getOrigin();
		bBasePosSet = true;
	}
	float t = float(g_time) * 0.001f;
	float delta = sin((t / period + phase) * 2.f * M_PI) * height;
	vec3_c p = basePos;
	if(spawnFlags & BOBBING_X_AXIS) {
		p.x += delta;
	} else if(spawnFlags & BOBBING_Y_AXIS) {
		p.y += delta;
	} else {
		p.z += delta;
	}
	setOrigin(p);
}

//
// FuncPendulum
//
DEFINE_CLASS(FuncPendulum, "ModelEntity");
DEFINE_CLASS_ALIAS(FuncPendulum, func_pendulum);

FuncPendulum::FuncPendulum() {
	bRigidBodyPhysicsEnabled = false;
	amplitude = 30.f;
	phase = 0.f;
	frequency = 0.f;
	pvsBoundsSkinWidth = 96.f;
}
void FuncPendulum::setKeyValue(const char *key, const char *value) {
	if(!_stricmp(key,"speed")) {
		amplitude = atof(value);
	} else if(!_stricmp(key,"phase")) {
		phase = atof(value);
	} else {
		ModelEntity::setKeyValue(key,value);
	}
}
void FuncPendulum::postSpawn() {
	ModelEntity::postSpawn();
	baseAngles = getAngles();
	// pendulum length is the distance from the origin to the bottom of the model;
	// frequency of a physical pendulum (like Quake3 SP_func_pendulum)
	aabb bb;
	getLocalBounds(bb);
	float length = fabs(bb.mins.z);
	if(length < 8.f)
		length = 8.f;
	frequency = 1.f / (2.f * M_PI) * sqrt(800.f / (3.f * length));
}
void FuncPendulum::runFrame() {
	float t = float(g_time) * 0.001f;
	vec3_c a = baseAngles;
	a[ROLL] += amplitude * sin(2.f * M_PI * (frequency * t + phase));
	setAngles(a);
}
