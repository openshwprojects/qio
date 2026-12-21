/*
============================================================================
Copyright (C) 2012 V.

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
// quake3AnimationConfig.cpp - Quake3 & Raven (Elite Force) character animation.cfg parser
// NOTE: this is used by Quake3 .md3 / Elite Force .mdr+.md3 three-part player models.
// NOTE: there is a similar system in RTCW, wolfAnim.cfg, which
// is used by .mds skeletal player body + .mdc head system.
#include "quake3AnimationConfig.h"
#include <shared/parser.h>
#include <shared/quake3Anims.h>
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static bool Q3Anim_IsIntegerToken(const char *s) {
	if(s == 0 || s[0] == 0) {
		return false;
	}
	if(s[0] == '-' || s[0] == '+') {
		s++;
	}
	return isdigit((unsigned char)s[0]) != 0;
}

bool q3AnimCfg_c::parse(const char *fileName) {
	parser_c p;
	int skip = 0;
	if(p.openFile(fileName)) {
		return true;
	}
	while(p.atEOF() == false) {
		str tok = p.getToken();
		if(tok.length() == 0) {
			break;
		}
		if(!_stricmp(tok, "headoffset") ||
			!_stricmp(tok, "sex") ||
			!_stricmp(tok, "footsteps") ||
			!_stricmp(tok, "sound") ||
			!_stricmp(tok, "headmodel")) {
			p.skipLine();
			continue;
		}

		bool isRavenNamedEntry = false;
		int firstFrameVal = 0;
		if(Q3Anim_IsIntegerToken(tok.c_str())) {
			firstFrameVal = atoi(tok.c_str());
		} else {
			// Raven / Star Trek: Elite Force format: <ENUM_NAME> <targetFrame> <frameCount> <loopFrame> <frameSpeed>
			isRavenNamedEntry = true;
			str ffTok = p.getToken();
			if(!Q3Anim_IsIntegerToken(ffTok.c_str())) {
				p.skipLine();
				continue;
			}
			firstFrameVal = atoi(ffTok.c_str());
		}

		int numFramesVal = p.getInteger();
		int loopingVal = p.getInteger();
		float fpsVal = p.getFloat();
		p.skipLine();

		if(firstFrameVal < 0) {
			firstFrameVal = 0;
		}
		if(numFramesVal < 1) {
			numFramesVal = 1;
		}
		if(loopingVal < 0) {
			loopingVal = 0;
		}
		fpsVal = fabsf(fpsVal);
		if(fpsVal < 1.f) {
			fpsVal = 15.f;
		}

		u32 animNum = anims.size();
		q3AnimDef_s &nextAnim = anims.pushBack();
		nextAnim.firstFrame = (u32)firstFrameVal;
		nextAnim.numFrames = (u32)numFramesVal;
		nextAnim.loopingFrames = (u32)loopingVal;
		nextAnim.FPS = fpsVal;
		nextAnim.calcFrameTimeFromFPS();
		nextAnim.calcTotalTimeFromFrameTime();

		if(!isRavenNamedEntry) {
			// Quake3 leg-only frames are adjusted to not count upper-body-only frames
			if(animNum == LEGS_WALKCR && anims.size() > TORSO_GESTURE) {
				skip = (int)anims[LEGS_WALKCR].firstFrame - (int)anims[TORSO_GESTURE].firstFrame;
			}
			if(animNum >= LEGS_WALKCR && animNum < TORSO_GETFLAG && (int)nextAnim.firstFrame >= skip) {
				nextAnim.firstFrame = (u32)((int)nextAnim.firstFrame - skip);
			}
		}
	}
	return anims.size() == 0;
}
