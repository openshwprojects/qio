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
// AI_WarZombie.cpp - RTCW ai_warzombie
#include "AI_WarZombie.h"

// map classname ai_warzombie (class lookup is case insensitive)
DEFINE_CLASS(AI_WarZombie, "AI_RTCW_Base");

AI_WarZombie::AI_WarZombie() {
	setDefaultSkin("warrior/default");
	ch.runSpeed = 250.f;
	ch.walkSpeed = 60.f;
	ch.yawSpeed = 350.f;
	ch.aimAccuracy = 0.7f;
	ch.reactionTime = 0.1f;
	ch.health = 180;
	ch.team = AIRTCW_TEAM_MONSTER;
	ch.meleeSound = "sound/zombie/attack/attack2.wav";
	ch.setMelee(72.f,15,0);
}
