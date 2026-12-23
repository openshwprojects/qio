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
// AI_Boss_Heinrich.cpp - RTCW ai_boss_heinrich
#include "AI_Boss_Heinrich.h"

// map classname ai_boss_heinrich (class lookup is case insensitive)
DEFINE_CLASS(AI_Boss_Heinrich, "AI_RTCW_Base");

AI_Boss_Heinrich::AI_Boss_Heinrich() {
	setDefaultSkin("heinrich/default");
	ch.runSpeed = 170.f;
	ch.walkSpeed = 100.f;
	ch.yawSpeed = 130.f;
	ch.aimAccuracy = 1.f;
	ch.reactionTime = 0.2f;
	ch.health = 2000;
	ch.team = AIRTCW_TEAM_MONSTER;
	ch.bBigAAS = true;
	ch.capsuleHeight = 48.f;
	ch.capsuleRadius = 28.f;
	ch.setMelee(128.f,30,0);
}
