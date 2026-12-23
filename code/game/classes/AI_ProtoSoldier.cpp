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
// AI_ProtoSoldier.cpp - RTCW ai_protosoldier
#include "AI_ProtoSoldier.h"

// map classname ai_protosoldier (class lookup is case insensitive)
DEFINE_CLASS(AI_ProtoSoldier, "AI_RTCW_Base");

AI_ProtoSoldier::AI_ProtoSoldier() {
	setDefaultSkin("protosoldier/default");
	ch.runSpeed = 170.f;
	ch.walkSpeed = 100.f;
	ch.yawSpeed = 230.f;
	ch.aimAccuracy = 1.f;
	ch.reactionTime = 0.2f;
	ch.health = 300;
	ch.team = AIRTCW_TEAM_MONSTER;
	ch.bBigAAS = true;
	ch.capsuleHeight = 40.f;
	ch.capsuleRadius = 20.f;
	ch.fireSound = "sound/weapons/venom/venomf1.wav";
	ch.setRanged(1024.f,5,50,15,30,800,1500);
}
