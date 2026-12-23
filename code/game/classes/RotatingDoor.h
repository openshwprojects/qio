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
// RotatingDoor.h
#ifndef __ROTATINGDOOR_H__
#define __ROTATINGDOOR_H__

#include "ModelEntity.h"

enum rtcwDoorState_e {
	RTCWDOOR_CLOSED,
	RTCWDOOR_OPENING,
	RTCWDOOR_OPEN,
	RTCWDOOR_CLOSING,
};
class RotatingDoor : public ModelEntity {
	class physConstraintAPI_i *hinge;
	float closedYaw;
	bool bClosed;
	// RTCW func_door_rotating: kinematic door opened by use/triggers, swings away from the user,
	// fires targets when open and closes after "wait" seconds
	bool bRTCW;
	float degrees;
	float degreesPerSecond;
	int waitMs;
	rtcwDoorState_e rtcwState;
	float curOffset;
	float openOffset;
	int openedTime;
	vec3_c centerOffset; // from origin (hinge) to model center when closed
	safePtr_c<BaseEntity> lastActivator;
	int doorKey;
	u32 nextLockedSoundTime;

	void rtcwStartOpening(BaseEntity *activator);
	void rtcwRunFrame();
public:
	RotatingDoor();
	~RotatingDoor();

	DECLARE_CLASS( RotatingDoor );

	virtual void postSpawn();

	virtual void runFrame();

	virtual void setKeyValue(const char *key, const char *value);
	virtual bool doUse(class Player *activator);
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator);
	virtual bool isClosedDoor() const;
	virtual void setDoorKey(int newKey);
};

#endif // __ROTATINGDOOR_H__
