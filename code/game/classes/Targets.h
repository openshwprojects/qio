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
// Targets.h - Quake3 target_* point entities and info_null
#ifndef __TARGETS_H__
#define __TARGETS_H__

#include "BaseEntity.h"

// target_give: gives the targeted items to the activator
class TargetGive : public BaseEntity {
public:
	DECLARE_CLASS( TargetGive );
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator);
};
// target_remove_powerups: removes powerups from the activator
// (Qio has no powerups system yet, so this only exists to be targeted)
class TargetRemovePowerups : public BaseEntity {
public:
	DECLARE_CLASS( TargetRemovePowerups );
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator);
};
// target_kill (RTCW/Quake3): removes the targeted entities (RTCW characters become inactive);
// spawnflag 1 (kill_user_too) also kills the activator
class TargetKill : public BaseEntity {
public:
	DECLARE_CLASS( TargetKill );
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator);
};
// target_print: prints "message" in the middle of the screen
class TargetPrint : public BaseEntity {
	str message;
public:
	DECLARE_CLASS( TargetPrint );
	virtual void setKeyValue(const char *key, const char *value);
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator);
};
// target_location: named location used by team chat and the scoreboard
class TargetLocation : public BaseEntity {
	str message;
public:
	DECLARE_CLASS( TargetLocation );
	virtual void setKeyValue(const char *key, const char *value);
	const char *getLocationName() const {
		return message;
	}
};
// info_null: point used only by the map compiler (spotlight targets), removed after spawning
class InfoNull : public BaseEntity {
public:
	DECLARE_CLASS( InfoNull );
	virtual void postSpawn();
};

#endif // __TARGETS_H__
