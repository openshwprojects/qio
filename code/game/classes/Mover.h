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
// Mover.h
#ifndef __MOVER_H__
#define __MOVER_H__

#include "ModelEntity.h"

enum moverState_e {
	MOVER_POS1,
	MOVER_POS2,
	MOVER_1TO2,
	MOVER_2TO1,
};

class Mover : public ModelEntity {
protected:
	// door offset = door_size - lip
	float lip;
	// open direction
	vec3_c direction;
	// current doors state
	moverState_e moverState;
	// door speed, by default 400.f
	float speed;
	// total open/close movement distance
	float distance;
	// current distance traveled (if door is moving)
	float traveled;
	// closed doors are at this position
	vec3_c pos1;
	// open doors are at this position
	vec3_c pos2;
	// teams are used to group doors together
	str team;
	// true if movement is scripted, otherwise default mover logic is applied
	bool bScriptedMove;

	// RTCW .script "faceangles"
	bool bScriptRotation;
	u32 rotationStartTime;
	u32 rotationDuration;
	vec3_c rotationStart;
	vec3_c rotationEnd;
	void runScriptRotation();

	// who used the mover last (its targets are fired with this activator when it opens)
	safePtr_c<BaseEntity> lastActivator;

	// fires targets when the mover reaches pos2 (Quake3/RTCW Reached_BinaryMover)
	void onMoverOpened();
	// callbacks
	virtual void onMoverReachPos1() { }
	virtual void onMoverReachPos2()  { }
public:
	Mover();

	DECLARE_CLASS( Mover );

	virtual void postSpawn();

	virtual void runFrame();

	virtual void setKeyValue(const char *key, const char *value);

	virtual bool doUse(class Player *activator);
	// doors and other movers can be opened by triggers (Quake3 Use_BinaryMover)
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator);

	void startMovementToEntity(const char *entName, float speed);

	virtual bool executeWolfScriptCommand(const char *cmd, const char *args);
	virtual bool isWolfScriptMoveInProgress() const {
		return isMoverMoving() || bScriptRotation;
	}

	virtual bool isMover() const {
		return true;
	}
	virtual bool isMoverMoving() const {
		if(moverState == MOVER_POS1)
			return false;
		if(moverState == MOVER_POS2)
			return false;
		return true;
	}
	virtual const char *getMoverTeam() const {
		return team;
	}
	bool isMoverClosed() const {
		return moverState == MOVER_POS1;
	}
	virtual bool isClosedDoor() const {
		return moverState == MOVER_POS1;
	}
};

#endif // __MOVER_H__

