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
// AI_EliteGuard.cpp - RTCW ai_eliteguard
#include "AI_EliteGuard.h"

// map classname ai_eliteguard (class lookup is case insensitive)
DEFINE_CLASS(AI_EliteGuard, "AI_RTCW_Base");

AI_EliteGuard::AI_EliteGuard() {
	setDefaultSkin("eliteguard/default");
	ch.runSpeed = 230.f;
	ch.aimAccuracy = 1.f;
	ch.reactionTime = 0.3f;
	ch.health = 120;
	ch.fireSound = "sound/weapons/sten/stenf1.wav";
	ch.setRanged(1024.f,6,110,3,6,500,1200);
}
