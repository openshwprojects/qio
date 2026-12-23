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
// AI_Frogman.cpp - RTCW ai_frogman
#include "AI_Frogman.h"

// map classname ai_frogman (class lookup is case insensitive)
DEFINE_CLASS(AI_Frogman, "AI_RTCW_Base");

AI_Frogman::AI_Frogman() {
	setDefaultSkin("infantryss/default");
	ch.runSpeed = 170.f;
	ch.walkSpeed = 100.f;
	ch.yawSpeed = 150.f;
	ch.aimAccuracy = 1.f;
	ch.reactionTime = 0.6f;
	ch.health = 200;
	ch.setRanged(1024.f,30,1500,1,1,1500,2500);
}
