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
// cg_viewWeaponRTCW.cpp - first person weapons of Return To Castle Wolfenstein.
// "v_luger_hand.mdc" has no surfaces, only animated tags. The gun ("v_luger.mdc")
// is attached to its tag_weapon and the other parts ("v_luger_barrel.mdc",
// "v_luger_barrel2.mdc"...) to tag_barrel, tag_barrel2...
// Animation ranges are in weapon.cfg of the weapon directory.
#include "cg_local.h"
#include <shared/autoCvar.h>
#include <shared/animationFlags.h>
#include <api/coreAPI.h>
#include <api/vfsAPI.h>
#include <api/rEntityAPI.h>
#include <renderer/rModelAPI.h>

static aCvar_c cg_printRTCWViewWeapon("cg_printRTCWViewWeapon","0");
static aCvar_c cg_forceRTCWViewWeaponFrame("cg_forceRTCWViewWeaponFrame","-1");

// lines of weapon.cfg
enum rtcwWeapAnim_e {
	RWA_IDLE1,
	RWA_IDLE2,
	RWA_ATTACK1,
	RWA_ATTACK2,
	RWA_ATTACK_LASTSHOT,
	RWA_DROP,
	RWA_RAISE,
	RWA_RELOAD1,
	RWA_RELOAD2,
	RWA_RELOAD3,
	RWA_NUM_ANIMS,
};

#define RTCW_MAX_VIEWWEAPON_PARTS 7

class rtcwViewWeapon_c {
	struct anim_s {
		int firstFrame;
		int numFrames;
		int frameTime; // in msec
		u32 hiddenParts; // bitmask

		anim_s() {
			firstFrame = 0;
			numFrames = 1;
			frameTime = 50;
			hiddenParts = 0;
		}
	};
	str handName;
	str gunName;
	// names are empty for missing parts
	str partNames[RTCW_MAX_VIEWWEAPON_PARTS];
	str partTags[RTCW_MAX_VIEWWEAPON_PARTS];
	anim_s anims[RWA_NUM_ANIMS];

	rtcwWeapAnim_e curAnim;
	int curAnimStartTime;
	bool bHoldLastFrame;
	// last values from the server
	int serverAnim;
	int serverAnimFlags;

	void parseWeaponConfig(const char *fname) {
		for(u32 i = 0; i < RWA_NUM_ANIMS; i++) {
			anims[i] = anim_s();
		}
		char *data = 0;
		int len = g_vfs->FS_ReadFile(fname,(void**)&data);
		if(data == 0 || len <= 0) {
			g_core->RedWarning("rtcwViewWeapon_c: cannot open %s\n",fname);
			return;
		}
		u32 animNum = 0;
		const char *p = data;
		while(*p && animNum < RWA_NUM_ANIMS) {
			// one animation per line, lines not starting with a number are comments or "newfmt"
			int first, num, looping, animBits, partAnims, partHides;
			float fps;
			char line[256];
			u32 lineLen = 0;
			while(*p && *p != '\n') {
				if(lineLen + 1 < sizeof(line)) {
					line[lineLen++] = *p;
				}
				p++;
			}
			if(*p == '\n') {
				p++;
			}
			line[lineLen] = 0;
			partHides = 0;
			// the last three columns are only in the "newfmt" files
			int numParsed = sscanf(line,"%i %i %f %i %i %i %i",&first,&num,&fps,&looping,&animBits,&partAnims,&partHides);
			if(numParsed < 3)
				continue;
			anim_s &a = anims[animNum];
			a.firstFrame = first;
			a.numFrames = num > 0 ? num : 1;
			a.frameTime = fps > 0.f ? int(1000.f / fps) : 1000;
			if(a.frameTime < 1) {
				a.frameTime = 1;
			}
			a.hiddenParts = partHides;
			animNum++;
		}
		g_vfs->FS_FreeFile(data);
		if(cg_printRTCWViewWeapon.getInt()) {
			g_core->Print("rtcwViewWeapon_c: %i animations in %s\n",animNum,fname);
		}
	}
	void setWeapon(const char *newHandName, u32 suffixLen) {
		handName = newHandName;
		str base = newHandName;
		base.capLen(base.length() - suffixLen);
		gunName = base;
		gunName.append(".mdc");
		for(u32 i = 0; i < RTCW_MAX_VIEWWEAPON_PARTS; i++) {
			const char *num = i ? va("%i",i + 1) : "";
			partTags[i] = "tag_barrel";
			partTags[i].append(num);
			partNames[i] = base;
			partNames[i].append("_barrel");
			partNames[i].append(num);
			partNames[i].append(".mdc");
			if(g_vfs->FS_FileExists(partNames[i]) == false) {
				partNames[i] = "";
			}
		}
		str cfgName = newHandName;
		const char *slash = strrchr(newHandName,'/');
		cfgName.capLen(slash ? (slash - newHandName + 1) : 0);
		cfgName.append("weapon.cfg");
		parseWeaponConfig(cfgName);
		serverAnim = -1;
		startAnim(RWA_RAISE,false);
	}
	void startAnim(rtcwWeapAnim_e newAnim, bool bHold) {
		curAnim = newAnim;
		curAnimStartTime = cg.time;
		bHoldLastFrame = bHold;
	}
	// server uses the same animation names for all kinds of weapons
	void startServerAnim(const char *animName) {
		if(!_stricmp(animName,"fire")) {
			startAnim(RWA_ATTACK1,false);
		} else if(!_stricmp(animName,"reload")) {
			startAnim(RWA_RELOAD1,false);
		} else if(!_stricmp(animName,"raise")) {
			startAnim(RWA_RAISE,false);
		} else if(!_stricmp(animName,"putaway")) {
			startAnim(RWA_DROP,true);
		}
		// anything else: let the current animation finish, idle is next
	}
	int calcFrame() {
		int elapsed = cg.time - curAnimStartTime;
		if(elapsed < 0) {
			// time was reset (map restart)
			elapsed = 0;
			curAnimStartTime = cg.time;
		}
		int frame = elapsed / anims[curAnim].frameTime;
		if(frame >= anims[curAnim].numFrames) {
			if(curAnim == RWA_IDLE1 || bHoldLastFrame) {
				frame = anims[curAnim].numFrames - 1;
			} else {
				startAnim(RWA_IDLE1,false);
				frame = 0;
			}
		}
		return anims[curAnim].firstFrame + frame;
	}
public:
	rtcwViewWeapon_c() {
		curAnim = RWA_IDLE1;
		curAnimStartTime = 0;
		bHoldLastFrame = false;
		serverAnim = -1;
		serverAnimFlags = 0;
	}
	void clear() {
		handName = "";
	}
	void run(class rEntityAPI_i *ent, const char *newHandName, u32 suffixLen) {
		bool bNewWeapon = false;
		if(_stricmp(handName,newHandName)) {
			setWeapon(newHandName,suffixLen);
			bNewWeapon = true;
		}
		const playerState_s &ps = cg.snap->ps;
		if(ps.viewModelAnim != serverAnim || ps.viewModelAnimFlags != serverAnimFlags) {
			serverAnim = ps.viewModelAnim;
			serverAnimFlags = ps.viewModelAnimFlags;
			// new weapon is always raised first, the animation might be left from the previous one
			if(bNewWeapon == false) {
				const char *animName = CG_ConfigString(CS_ANIMATIONS + serverAnim);
				if(cg_printRTCWViewWeapon.getInt()) {
					g_core->Print("rtcwViewWeapon_c: server animation %s, flags %i\n",animName,serverAnimFlags);
				}
				startServerAnim(animName);
			}
		}
		int frame = calcFrame();
		if(cg_forceRTCWViewWeaponFrame.getInt() >= 0) {
			frame = cg_forceRTCWViewWeaponFrame.getInt();
		}
		ent->setAnimationFrame(frame);
		ent->setAttachment(0,gunName,"tag_weapon");
		u32 hiddenParts = anims[curAnim].hiddenParts;
		for(u32 i = 0; i < RTCW_MAX_VIEWWEAPON_PARTS; i++) {
			if(partNames[i].length() && (hiddenParts & (1 << i)) == 0) {
				ent->setAttachment(i + 1,partNames[i],partTags[i]);
			} else {
				ent->setAttachment(i + 1,0,0);
			}
		}
	}
};
static rtcwViewWeapon_c cg_rtcwViewWeapon;

// returns true if the view model is a RTCW first person hand
bool CG_RunRTCWViewWeapon(class rEntityAPI_i *ent, const class rModelAPI_i *viewModel) {
	const char *name = viewModel->getName();
	const char *handSuffix = "_hand.mdc";
	u32 suffixLen = strlen(handSuffix);
	u32 nameLen = strlen(name);
	if(nameLen <= suffixLen || _stricmp(name + nameLen - suffixLen,handSuffix)) {
		cg_rtcwViewWeapon.clear();
		// remove parts of the previous weapon
		for(u32 i = 0; i <= RTCW_MAX_VIEWWEAPON_PARTS; i++) {
			ent->setAttachment(i,0,0);
		}
		return false;
	}
	cg_rtcwViewWeapon.run(ent,name,suffixLen);
	return true;
}
