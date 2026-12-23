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
// Props_RTCW.cpp - Return To Castle Wolfenstein breakable and animated props
#include "ModelEntity.h"
#include "../g_local.h"
#include <api/coreAPI.h>
#include <api/vfsAPI.h>

// map entities use .md3 names, but most of the models are packed as .mdc
static str G_FixRTCWModelName(const char *name) {
	str ret = name;
	if(g_vfs->FS_FileExists(ret) == false) {
		ret.setExtension("mdc");
		if(g_vfs->FS_FileExists(ret) == false) {
			return str(name);
		}
	}
	return ret;
}

//
// PropRTCW - prop that breaks when it's damaged
//
class PropRTCW : public ModelEntity {
	str modelName;
protected:
	str debrisType;

	void setPropModel(const char *name) {
		modelName = G_FixRTCWModelName(name);
	}
public:
	PropRTCW() {
		health = 10;
		bTakeDamage = true;
		bRigidBodyPhysicsEnabled = false;
		debrisType = "wood";
	}
	DECLARE_CLASS( PropRTCW );
	virtual void setKeyValue(const char *key, const char *value) {
		if(!_stricmp(key,"model") || !_stricmp(key,"model2")) {
			setPropModel(value);
		} else if(!_stricmp(key,"type")) {
			debrisType = value;
		} else {
			ModelEntity::setKeyValue(key,value);
		}
	}
	virtual void postSpawn() {
		if(modelName.length()) {
			setRenderModel(modelName);
			setColModel(modelName.c_str());
		}
		ModelEntity::postSpawn();
	}
	virtual void onDeath() {
		G_StartSoundAtPoint(G_GetBreakSound(debrisType),getOrigin());
		bTakeDamage = false;
		activateTargets(this);
		removeAfterDelay(0);
	}
};
DEFINE_CLASS(PropRTCW, "ModelEntity");

#define QIO_RTCW_CHAIR_CLASS(className, classAlias, model)	\
class className : public PropRTCW {							\
public:														\
	DECLARE_CLASS( className );								\
	className() {											\
		setPropModel(model);								\
	}														\
};															\
DEFINE_CLASS(className, "PropRTCW");						\
DEFINE_CLASS_ALIAS(className, classAlias);

QIO_RTCW_CHAIR_CLASS(PropsChair, props_chair, "models/furniture/chair/chair_office3.md3")
QIO_RTCW_CHAIR_CLASS(PropsChairHiback, props_chair_hiback, "models/furniture/chair/hiback5.md3")
QIO_RTCW_CHAIR_CLASS(PropsChairSide, props_chair_side, "models/furniture/chair/sidechair3.md3")
QIO_RTCW_CHAIR_CLASS(PropsChairChat, props_chair_chat, "models/furniture/chair/chair_chat.md3")
QIO_RTCW_CHAIR_CLASS(PropsChairChatArm, props_chair_chatarm, "models/furniture/chair/chair_chatarm.md3")

//
// PropsDecoration - model2 with optional frame animation, started by a trigger or at spawn
//
enum propsDecorationFlags_e {
	PDF_STARTINVIS = 1,
	PDF_DEBRIS = 2, // can be broken
	PDF_ANIMATE = 4,
	PDF_KEEPBLOCK = 8,
	PDF_TOUCHACTIVATE = 16,
	PDF_LOOPING = 32,
	PDF_STARTON = 64,
};
// animation speed of RTCW props
#define PROPS_FRAME_TIME 50

class PropsDecoration : public PropRTCW {
	int numFrames;
	int loopFrame;
	int startFrame;
	bool bAnimating;
	u32 animStartTime;

	void startAnim() {
		bAnimating = true;
		animStartTime = g_time;
	}
public:
	PropsDecoration() {
		numFrames = 0;
		loopFrame = 0;
		startFrame = 0;
		bAnimating = false;
		animStartTime = 0;
	}
	DECLARE_CLASS( PropsDecoration );
	virtual void setKeyValue(const char *key, const char *value) {
		if(!_stricmp(key,"frames")) {
			numFrames = atoi(value);
		} else if(!_stricmp(key,"loop")) {
			loopFrame = atoi(value);
		} else if(!_stricmp(key,"startonframe")) {
			startFrame = atoi(value);
		} else {
			PropRTCW::setKeyValue(key,value);
		}
	}
	virtual void postSpawn() {
		bTakeDamage = (spawnFlags & PDF_DEBRIS) != 0;
		PropRTCW::postSpawn();
		if(spawnFlags & PDF_STARTINVIS) {
			hideEntity();
		}
		if((spawnFlags & PDF_ANIMATE) && (spawnFlags & PDF_STARTON)) {
			startAnim();
		}
		myEdict->s->animIndex = startFrame;
	}
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator) {
		if(spawnFlags & PDF_STARTINVIS) {
			spawnFlags &= ~PDF_STARTINVIS;
			showEntity();
		} else if(spawnFlags & PDF_ANIMATE) {
			startAnim();
		} else {
			onDeath();
		}
	}
	virtual void runFrame() {
		PropRTCW::runFrame();
		if(bAnimating == false || numFrames <= 1)
			return;
		int frame = startFrame + (g_time - animStartTime) / PROPS_FRAME_TIME;
		if(frame >= numFrames) {
			if(spawnFlags & (PDF_LOOPING | PDF_STARTON)) {
				int first = (loopFrame >= 0 && loopFrame < numFrames) ? loopFrame : 0;
				frame = first + (frame - numFrames) % (numFrames - first);
			} else {
				frame = numFrames - 1;
				bAnimating = false;
			}
		}
		myEdict->s->animIndex = frame;
	}
};
DEFINE_CLASS(PropsDecoration, "PropRTCW");
DEFINE_CLASS_ALIAS(PropsDecoration, props_decoration);

//
// PropsStatue - plays its (falling) animation when it's damaged or triggered
//
class PropsStatue : public PropRTCW {
	int numFrames;
	str noise;
	u32 fallStartTime;
public:
	PropsStatue() {
		numFrames = 0;
		fallStartTime = 0;
	}
	DECLARE_CLASS( PropsStatue );
	virtual void setKeyValue(const char *key, const char *value) {
		if(!_stricmp(key,"frames")) {
			numFrames = atoi(value);
		} else if(!_stricmp(key,"noise")) {
			noise = value;
		} else {
			PropRTCW::setKeyValue(key,value);
		}
	}
	virtual void onDeath() {
		if(fallStartTime)
			return;
		bTakeDamage = false;
		fallStartTime = g_time;
		if(noise.length()) {
			G_StartSoundAtPoint(noise,getOrigin());
		}
		// the fallen statue doesn't block the way
		destroyPhysicsObject();
	}
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator) {
		onDeath();
	}
	virtual void runFrame() {
		PropRTCW::runFrame();
		if(fallStartTime == 0 || numFrames <= 1)
			return;
		int frame = (g_time - fallStartTime) / PROPS_FRAME_TIME;
		if(frame >= numFrames)
			frame = numFrames - 1;
		myEdict->s->animIndex = frame;
	}
};
DEFINE_CLASS(PropsStatue, "PropRTCW");
DEFINE_CLASS_ALIAS(PropsStatue, props_statue);

//
// AlarmBox - alarm switch, can be used by the player and by scripts, destroyed when shot
//
#define ALARMBOX_START_ON 1

enum alarmBoxFrame_e {
	ABF_OFF,
	ABF_ON,
	ABF_DESTROYED,
};
class AlarmBox : public ModelEntity {
	str noise;
	str targetDeath;

	int getState() const {
		return myEdict->s->animIndex;
	}
	void setState(alarmBoxFrame_e newState) {
		myEdict->s->animIndex = newState;
		setLoopSound((newState == ABF_ON && noise.length()) ? noise.c_str() : 0);
	}
public:
	AlarmBox() {
		health = 10;
		bTakeDamage = true;
		bRigidBodyPhysicsEnabled = false;
		noise = "sound/world/klaxon.wav";
	}
	DECLARE_CLASS( AlarmBox );
	virtual void setKeyValue(const char *key, const char *value) {
		if(!_stricmp(key,"model")) {
			// brush around the switch
			setColModel(value);
		} else if(!_stricmp(key,"noise")) {
			noise = value;
		} else if(!_stricmp(key,"targetdeath")) {
			targetDeath = value;
		} else {
			ModelEntity::setKeyValue(key,value);
		}
	}
	virtual void postSpawn() {
		setRenderModel(G_FixRTCWModelName("models/mapobjects/electronics/alarmbox.md3"));
		ModelEntity::postSpawn();
		setState((spawnFlags & ALARMBOX_START_ON) ? ABF_ON : ABF_OFF);
	}
	virtual bool doUse(class Player *activator) {
		triggerBy(this,(BaseEntity*)activator);
		return true;
	}
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator) {
		if(getState() == ABF_DESTROYED)
			return;
		setState(getState() == ABF_ON ? ABF_OFF : ABF_ON);
		G_StartSoundAtPoint(G_FirstExistingSound("sound/world/alarmswitch.wav"),getOrigin());
		activateTargets(activator);
	}
	virtual void onDeath() {
		if(getState() == ABF_DESTROYED)
			return;
		bTakeDamage = false;
		setState(ABF_DESTROYED);
		G_StartSoundAtPoint(G_FirstExistingSound("sound/world/alarmdeath.wav"),getOrigin());
		if(targetDeath.length()) {
			arraySTD_c<BaseEntity*> ents;
			G_GetEntitiesWithTargetName(targetDeath,ents);
			for(u32 i = 0; i < ents.size(); i++) {
				ents[i]->triggerBy(this,this);
			}
		}
	}
};
DEFINE_CLASS(AlarmBox, "ModelEntity");
DEFINE_CLASS_ALIAS(AlarmBox, alarm_box);
