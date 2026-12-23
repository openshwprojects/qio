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
// AI_Loper.cpp - RTCW ai_loper
#include "AI_Loper.h"

// map classname ai_loper (class lookup is case insensitive)
DEFINE_CLASS(AI_Loper, "AI_RTCW_Base");

AI_Loper::AI_Loper() {
	setDefaultSkin("loper/default");
	ch.runSpeed = 220.f;
	ch.walkSpeed = 70.f;
	ch.yawSpeed = 200.f;
	ch.aimAccuracy = 0.7f;
	ch.reactionTime = 0.8f;
	ch.health = 500;
	ch.team = AIRTCW_TEAM_MONSTER;
	ch.bBigAAS = true;
	ch.capsuleHeight = 16.f;
	ch.capsuleRadius = 24.f;
	ch.meleeSound = "sound/player/loper/attack/attack1.wav";
	ch.setMelee(96.f,20,0);
}
void AI_Loper::onModelSet() {
	setRenderModelAttachment(1,"tag_spinner","models/players/loper/spinner.mdc");
}
