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
// RotatingDoor.cpp
#include "RotatingDoor.h"
#include <api/serverAPI.h>
#include <api/physAPI.h>
#include <math/math.h>
#include "../g_local.h"
#include <api/coreAPI.h>
#include <shared/autoCvar.h>

static aCvar_c g_printDoors("g_printDoors","0");

DEFINE_CLASS(RotatingDoor, "ModelEntity");
// RTCW rotating door
DEFINE_CLASS_ALIAS(RotatingDoor, func_door_rotating);
// MoHAA/FAKK rotating door
DEFINE_CLASS_ALIAS(RotatingDoor, func_rotatingdoor);

RotatingDoor::RotatingDoor() {
	bRigidBodyPhysicsEnabled = true;
	hinge = 0;
	bUseRModelToCreateDynamicCVXShape = true;
	bRTCW = false;
	degrees = 90.f;
	degreesPerSecond = 180.f;
	waitMs = 2000;
	rtcwState = RTCWDOOR_CLOSED;
	curOffset = 0.f;
	openOffset = 0.f;
	openedTime = 0;
	doorKey = 0;
	nextLockedSoundTime = 0;
}
RotatingDoor::~RotatingDoor() {
	if(this->hinge) {
		g_physWorld->destroyPhysicsConstraint(hinge);
		hinge = 0;
	}
}
void RotatingDoor::setKeyValue(const char *key, const char *value) {
	if(!_stricmp(key,"angle")) {
		// that's door opening angle and not the ModelEntity orientation angle
	} else if(!_stricmp(key,"classname")) {
		if(!_stricmp(value,"func_door_rotating")) {
			// RTCW door: scripted (kinematic) rotation instead of a physics hinge
			bRTCW = true;
			bPhysicsBodyKinematic = true;
		}
		ModelEntity::setKeyValue(key,value);
	} else if(!_stricmp(key,"key")) {
		doorKey = atoi(value);
	} else if(!_stricmp(key,"degrees")) {
		degrees = atof(value);
	} else if(!_stricmp(key,"wait")) {
		float w = atof(value);
		waitMs = (w < 0.f) ? -1 : int(w * 1000.f);
	} else {
		ModelEntity::setKeyValue(key,value);
	}
}
void RotatingDoor::rtcwStartOpening(BaseEntity *activator) {
	lastActivator = activator;
	float d = (spawnFlags & 16) ? -degrees : degrees;
	if(activator) {
		// swing away from the user: pick the direction that moves the door center away from it
		vec3_c a = activator->getOrigin();
		float rad = DEG2RAD(d);
		float c = cos(rad), s = sin(rad);
		vec3_c cPlus(centerOffset.x * c - centerOffset.y * s,centerOffset.x * s + centerOffset.y * c,0);
		vec3_c cMinus(centerOffset.x * c + centerOffset.y * s,-centerOffset.x * s + centerOffset.y * c,0);
		if((getOrigin() + cMinus).dist(a) > (getOrigin() + cPlus).dist(a)) {
			d = -d;
		}
	}
	openOffset = d;
	rtcwState = RTCWDOOR_OPENING;
	openAreaPortalIfPossible();
}
bool RotatingDoor::doUse(class Player *activator) {
	if(bRTCW == false)
		return ModelEntity::doUse(activator);
	triggerBy(this,(BaseEntity*)activator);
	return true;
}
void RotatingDoor::triggerBy(class BaseEntity *from, class BaseEntity *activator) {
	if(g_printDoors.getInt()) {
		g_core->Print("RotatingDoor::triggerBy: %s (RTCW %i, state %i) by %s\n",getTargetName(),bRTCW,rtcwState,activator ? activator->getClassName() : "none");
	}
	if(bRTCW == false) {
		ModelEntity::triggerBy(from,activator);
		return;
	}
	if(doorKey != 0 && rtcwState == RTCWDOOR_CLOSED) {
		// TODO: keys carried by the player
		if(g_time >= nextLockedSoundTime) {
			nextLockedSoundTime = g_time + 500;
			G_StartSoundAtPoint(G_FirstExistingSound("sound/movers/doors/default_door_locked.wav"),getAbsBounds().getCenter());
		}
		return;
	}
	if(rtcwState == RTCWDOOR_CLOSED || rtcwState == RTCWDOOR_CLOSING) {
		rtcwStartOpening(activator);
	} else if(rtcwState == RTCWDOOR_OPEN && ((spawnFlags & 2) || waitMs < 0)) {
		// toggle doors and doors that never close by themselves are closed by using them again
		rtcwState = RTCWDOOR_CLOSING;
	}
}
bool RotatingDoor::isClosedDoor() const {
	return bRTCW && rtcwState == RTCWDOOR_CLOSED;
}
void RotatingDoor::setDoorKey(int newKey) {
	if(g_printDoors.getInt()) {
		g_core->Print("RotatingDoor::setDoorKey: %s key %i -> %i\n",getTargetName(),doorKey,newKey);
	}
	doorKey = newKey;
}
void RotatingDoor::rtcwRunFrame() {
	if(rtcwState == RTCWDOOR_OPENING || rtcwState == RTCWDOOR_CLOSING) {
		float target = (rtcwState == RTCWDOOR_OPENING) ? openOffset : 0.f;
		float step = degreesPerSecond * g_frameTime;
		float delta = target - curOffset;
		if(fabs(delta) <= step) {
			curOffset = target;
			if(rtcwState == RTCWDOOR_OPENING) {
				rtcwState = RTCWDOOR_OPEN;
				openedTime = g_time;
				// Quake3/RTCW doors fire their targets when they are open
				if(hasTarget()) {
					BaseEntity *a = lastActivator.getPtr();
					activateTargets(a ? a : this);
				}
			} else {
				rtcwState = RTCWDOOR_CLOSED;
				closeAreaPortalIfPossible();
			}
		} else {
			curOffset += (delta > 0.f) ? step : -step;
		}
		vec3_c a = getAngles();
		a[YAW] = closedYaw + curOffset;
		setAngles(a);
	} else if(rtcwState == RTCWDOOR_OPEN) {
		if(waitMs >= 0 && (spawnFlags & 2) == 0 && g_time - openedTime > waitMs) {
			rtcwState = RTCWDOOR_CLOSING;
		}
	}
}
void RotatingDoor::runFrame() {
	if(bRTCW) {
		rtcwRunFrame();
		ModelEntity::runFrame();
		return;
	}
	// Check how wide the doors are open.
	// This is needed because doors angle is controlled by physics simulation,
	// so our doors can interact with rigid bodies
	float minAngle = 5.f;
	bool bNowClosed = abs(AngleNormalize360(closedYaw)-AngleNormalize360(getAngles()[YAW])) < minAngle;
	if(bNowClosed != bClosed) {
		if(bNowClosed) {
			closeAreaPortalIfPossible();
		} else {
			openAreaPortalIfPossible();
		}
		bClosed = bNowClosed;
	}
	ModelEntity::runFrame();
}
void RotatingDoor::postSpawn() {
	ModelEntity::postSpawn();

	bClosed = true;
	closedYaw = getAngles()[YAW];

	if(bRTCW) {
		centerOffset = getAbsBounds().getCenter() - getOrigin();
		centerOffset.z = 0;
		return;
	}
	vec3_c axis(0,0,1);
	hinge = g_physWorld->createConstraintHinge(this->getOrigin(),axis,this->getRigidBody(),0);
}

