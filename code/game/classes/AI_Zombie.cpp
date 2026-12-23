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
// AI_Zombie.cpp - RTCW ai_zombie
#include "AI_Zombie.h"

// map classname ai_zombie (class lookup is case insensitive)
DEFINE_CLASS(AI_Zombie, "AI_RTCW_Base");

AI_Zombie::AI_Zombie() {
	setDefaultSkin("zombie/default");
	ch.runSpeed = 200.f;
	ch.walkSpeed = 60.f;
	ch.yawSpeed = 350.f;
	ch.aimAccuracy = 0.7f;
	ch.reactionTime = 0.1f;
	ch.health = 180;
	ch.team = AIRTCW_TEAM_MONSTER;
	ch.meleeSound = "sound/zombie/attack/attack1.wav";
	ch.setMelee(64.f,10,0);
}
