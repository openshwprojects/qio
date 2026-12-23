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
// FuncTimer.h - Quake3 func_timer, func_bobbing and func_pendulum
#ifndef __FUNCTIMER_H__
#define __FUNCTIMER_H__

#include "ModelEntity.h"

// func_timer: activates its targets every "wait" +/- "random" seconds while on
class FuncTimer : public BaseEntity {
	int wait;
	int random;
	bool bOn;
	// incremented every time the timer is switched, so stale events are ignored
	int generation;

	void scheduleNextShot();
protected:
	virtual void processEvent(class eventBaseAPI_i *ev);
public:
	FuncTimer();
	DECLARE_CLASS( FuncTimer );

	virtual void setKeyValue(const char *key, const char *value);
	virtual void postSpawn();
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator);
};

// func_bobbing: brush model moving up and down (or along X/Y)
class FuncBobbing : public ModelEntity {
	float height;
	// seconds per full cycle
	float period;
	float phase;
	vec3_c basePos;
	bool bBasePosSet;
public:
	FuncBobbing();
	DECLARE_CLASS( FuncBobbing );

	virtual void setKeyValue(const char *key, const char *value);
	virtual void postSpawn();
	virtual void runFrame();
};

// func_pendulum: brush model swinging around its origin (roll axis)
class FuncPendulum : public ModelEntity {
	// amplitude in degrees
	float amplitude;
	float phase;
	float frequency;
	vec3_c baseAngles;
public:
	FuncPendulum();
	DECLARE_CLASS( FuncPendulum );

	virtual void setKeyValue(const char *key, const char *value);
	virtual void postSpawn();
	virtual void runFrame();
};

#endif // __FUNCTIMER_H__
