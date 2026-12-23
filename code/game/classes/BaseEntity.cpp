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
// BaseEntity.h - base class for all entities

#include "../g_local.h"
#include "BaseEntity.h"
#include <math/vec3.h>
#include <math/axis.h>
#include "Player.h"
#include <api/serverAPI.h>
#include <api/coreAPI.h>
#include <api/physAPI.h>
#include <shared/keyValuesListener.h>
#include <shared/trace.h>
// our internal event system
#include <shared/eventSystem.h>
#include <shared/eventBaseAPI.h>
#include <shared/autoCvar.h>
#include <shared/bspBoxDesc.h>
#include <api/entDefAPI.h>
#include <shared/entityType.h>
#include <shared/wolfScript.h>
#include <assert.h>
#include "../mohScript.h"

DEFINE_CLASS(BaseEntity, "None");
// Quake3 "misc_teleporter_dest" for q3dm0 teleporter 
DEFINE_CLASS_ALIAS(BaseEntity, misc_teleporter_dest);
// Q3 "target_position" for q3dm11 teleporter (yes, "misc_teleporter_dest" is not used on that map!)
DEFINE_CLASS_ALIAS(BaseEntity, target_position);
// for light targets
DEFINE_CLASS_ALIAS(BaseEntity, info_notnull);
// for ET
DEFINE_CLASS_ALIAS(BaseEntity, path_corner_2);
DEFINE_CLASS_ALIAS(BaseEntity, path_corner);
DEFINE_CLASS_ALIAS(BaseEntity, script_multiplayer);
// Quake3 points used by bots, spectators, the podium and CTF (not used by Qio yet)
DEFINE_CLASS_ALIAS(BaseEntity, info_camp);
DEFINE_CLASS_ALIAS(BaseEntity, info_spectator_start);
DEFINE_CLASS_ALIAS(BaseEntity, info_firstplace);
DEFINE_CLASS_ALIAS(BaseEntity, info_secondplace);
DEFINE_CLASS_ALIAS(BaseEntity, info_thirdplace);
DEFINE_CLASS_ALIAS(BaseEntity, team_ctf_redspawn);
DEFINE_CLASS_ALIAS(BaseEntity, team_ctf_bluespawn);
DEFINE_CLASS_ALIAS(BaseEntity, team_ctf_redplayer);
DEFINE_CLASS_ALIAS(BaseEntity, team_ctf_blueplayer);
// MoHAA script points (moved, aimed at or used as paths by level scripts)
DEFINE_CLASS_ALIAS(BaseEntity, script_origin);
DEFINE_CLASS_ALIAS(BaseEntity, info_splinepath);

// used to debug setting BaseEntity keyValues
static aCvar_c g_baseEntity_debugSetKeyValue("g_baseEntity_debugSetKeyValue","0");
static aCvar_c g_wolfScript_verbose("g_wolfScript_verbose","0");


#define WS_NUM_ACCUMS 8
// whitespace separated token; returns position after it, 0 at the end (p may be 0)
static const char *WS_GetToken(str &out, const char *p) {
	out = "";
	if(p == 0)
		return 0;
	while(*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
		p++;
	const char *start = p;
	while(*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n')
		p++;
	out.setFromTo(start,p);
	while(*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
		p++;
	return *p ? p : 0;
}
// Runs RTCW .script / .ai script blocks on an entity. Like in RTCW, an entity runs one block
// at a time. A new trigger or event is executed immediately. If it ends without waiting for anything,
// the interrupted block continues, otherwise the interrupted block is dropped.
class wsEntityInstance_c {
	class BaseEntity *ent;
	const class wsScriptBlock_c *block;
	u32 statement;
	int waitUntil;
	bool bWaitingForMove;
	// changes when the running block was replaced, so a statement that starts another block
	// on this entity (eg. "trigger self ...") ends the old one
	u32 generation;
	u32 depth;
	bool bDenied;
	int accum[WS_NUM_ACCUMS];

	// returns true if the accum command aborts the block
	bool runAccum(int *values, const char *p, const char *debugName) {
		str numStr, op, valStr;
		p = WS_GetToken(numStr,p);
		p = WS_GetToken(op,p);
		p = WS_GetToken(valStr,p);
		int n = atoi(numStr);
		if(n < 0 || n >= WS_NUM_ACCUMS) {
			g_core->RedWarning("wolfScript: %s index %i out of range\n",debugName,n);
			return false;
		}
		int v = atoi(valStr);
		int &a = values[n];
		if(!_stricmp(op,"inc")) {
			a += valStr.length() ? v : 1;
		} else if(!_stricmp(op,"dec")) {
			a -= valStr.length() ? v : 1;
		} else if(!_stricmp(op,"set")) {
			a = v;
		} else if(!_stricmp(op,"random")) {
			a = v > 0 ? rand() % v : 0;
		} else if(!_stricmp(op,"bitset")) {
			a |= (1 << v);
		} else if(!_stricmp(op,"bitreset")) {
			a &= ~(1 << v);
		} else if(!_stricmp(op,"abort_if_less_than")) {
			return a < v;
		} else if(!_stricmp(op,"abort_if_greater_than")) {
			return a > v;
		} else if(!_stricmp(op,"abort_if_not_equal")) {
			return a != v;
		} else if(!_stricmp(op,"abort_if_equal")) {
			return a == v;
		} else if(!_stricmp(op,"abort_if_bitset")) {
			return (a & (1 << v)) != 0;
		} else if(!_stricmp(op,"abort_if_not_bitset")) {
			return (a & (1 << v)) == 0;
		} else {
			g_core->RedWarning("wolfScript: unknown %s operation '%s'\n",debugName,op.c_str());
		}
		return false;
	}
public:
	wsEntityInstance_c(BaseEntity *ne) {
		ent = ne;
		block = 0;
		statement = 0;
		waitUntil = 0;
		bWaitingForMove = false;
		generation = 0;
		depth = 0;
		bDenied = false;
		for(u32 i = 0; i < WS_NUM_ACCUMS; i++)
			accum[i] = 0;
	}
	bool wasDenied() const {
		return bDenied;
	}
	void startWolfScript(const class wsScriptBlock_c *b, bool bRunNow) {
		if(depth >= 16) {
			g_core->RedWarning("wolfScript: %s: too many nested triggers\n",ent->getWolfScriptName());
			return;
		}
		const class wsScriptBlock_c *oldBlock = block;
		u32 oldStatement = statement;
		int oldWaitUntil = waitUntil;
		bool bOldWaitingForMove = bWaitingForMove;
		u32 oldGeneration = generation;
		wsMoveState_s oldMove;
		ent->takeWolfScriptMove(oldMove);

		block = b;
		statement = 0;
		waitUntil = 0;
		bWaitingForMove = false;
		bDenied = false;
		u32 newGeneration = ++generation;
		if(bRunNow == false)
			return;
		depth++;
		runWolfScript();
		depth--;
		if(block == 0 && generation == newGeneration) {
			// finished at once - continue the old one
			block = oldBlock;
			statement = oldStatement;
			waitUntil = oldWaitUntil;
			bWaitingForMove = bOldWaitingForMove;
			generation = oldGeneration;
			ent->restoreWolfScriptMove(oldMove);
		}
	}
	void runWolfScript() {
		if(block == 0)
			return;
		if(g_time < waitUntil)
			return;
		if(bWaitingForMove) {
			if(ent->isWolfScriptMoveInProgress())
				return;
			bWaitingForMove = false;
		}
		u32 myGeneration = generation;
		while(block && statement < block->getNumStatements()) {
			const str &txt = block->getStatement(statement)->getText();
			statement++;
			str key;
			const char *p = txt.getToken(key);
			str args = p ? p : "";
			args.stripTrailing(" \n\r\t");
			if(g_wolfScript_verbose.getInt()) {
				g_core->Print("wolfScript: %s (%s) at %i: %s %s\n",ent->getWolfScriptName(),ent->getClassName(),g_time,key.c_str(),args.c_str());
			}
			if(!_stricmp(key,"wait")) {
				// wait <msec/forever> [range] [face target]
				str waitVal, range, faceTarget;
				p = WS_GetToken(waitVal,args);
				p = WS_GetToken(range,p);
				p = WS_GetToken(faceTarget,p);
				if(range.length() && (range[0] < '0' || range[0] > '9')) {
					faceTarget = range;
				}
				int msec = 0x3FFFFFFF; // until another block is started on this entity
				if(_stricmp(waitVal,"forever")) {
					msec = atoi(waitVal);
				}
				waitUntil = g_time + msec;
				if(faceTarget.length()) {
					ent->wolfScriptLookAt(faceTarget,msec);
				}
				return; // stop and wait
			} else if(!_stricmp(key,"trigger")) {
				str scriptName, labelName;
				p = WS_GetToken(scriptName,args);
				p = WS_GetToken(labelName,p);
				if(!_stricmp(scriptName,"self")) {
					scriptName = ent->getWolfScriptName();
				}
				G_WolfScript_StartScript(scriptName,labelName);
				if(generation != myGeneration)
					return; // this entity started another block
			} else if(!_stricmp(key,"accum")) {
				if(runAccum(accum,args,"accum")) {
					block = 0; // abort
					return;
				}
			} else if(!_stricmp(key,"globalaccum")) {
				if(runAccum(G_WolfScript_GetGlobalAccums(),args,"globalaccum")) {
					block = 0; // abort
					return;
				}
			} else if(!_stricmp(key,"alertentity")) {
				str targetName;
				WS_GetToken(targetName,args);
				G_WolfScript_AlertEntity(targetName,ent);
			} else if(!_stricmp(key,"print")) {
				g_core->Print("%s\n",args.c_str());
			} else if(!_stricmp(key,"resetscript")) {
				// waits one frame, so the interrupted block won't be continued
				waitUntil = g_time + 1;
				return;
			} else if(!_stricmp(key,"deny")) {
				bDenied = true;
			} else if(!_stricmp(key,"playsound")) {
				str soundName, flag;
				p = WS_GetToken(soundName,args);
				p = WS_GetToken(flag,p);
				if(!_stricmp(flag,"looping")) {
					ent->setLoopSound(soundName);
				} else {
					G_StartSound(soundName,ent);
				}
			} else if(!_stricmp(key,"stopsound")) {
				ent->setLoopSound(0);
			} else if(!_stricmp(key,"remove")) {
				ent->removeAfterDelay(0);
				block = 0;
				return;
			} else if(!_stricmp(key,"gotomarker") && ent->isMover()) {
				// mover: gotomarker <marker> <speed> [wait]
				str targetName, speedStr, waitFlag;
				p = WS_GetToken(targetName,args);
				p = WS_GetToken(speedStr,p);
				p = WS_GetToken(waitFlag,p);
				ent->setKeyValue(key,args);
				if(!_stricmp(waitFlag,"wait")) {
					bWaitingForMove = true;
					return;
				}
			} else if(ent->executeWolfScriptCommand(key,args)) {
				if(generation != myGeneration)
					return;
				if(ent->isWolfScriptMoveInProgress()) {
					bWaitingForMove = true;
					return;
				}
			} else {
				// older behaviour: some commands are handled as entity keys
				ent->setKeyValue(key,args);
			}
		}
		if(generation == myGeneration)
			block = 0;
	}
	int *getAccums() {
		return accum;
	}
};

// use this to force BaseEntity::ctor() to use a specific edict instead of allocating a new one
static edict_s *be_forcedEdict = 0;
void BE_SetForcedEdict(edict_s *nfe) {
	be_forcedEdict = nfe;
}

BaseEntity::BaseEntity() {
	if(be_forcedEdict) {
		myEdict = be_forcedEdict;
		be_forcedEdict = 0;
		// HACK: use playerState_s for players
		Player *pl = (Player*)this;
		// playerState_s is a superset of entityState, so we can point s to ps
		playerState_s *ps = pl->getPlayerState();
		myEdict->s = ps;
		_myEntityState = 0;
		// save clientNum
		ps->clientNum = myEdict - g_entities;
		// set entity type
		myEdict->s->eType = ET_PLAYER;
	} else {
		myEdict = G_AllocEdict();
		// if that's not a player, alloc an entityState_s
		_myEntityState = myEdict->s = new entityState_s;
		// set entity type
		myEdict->s->eType = ET_GENERAL;
	}
	// set entityState_s::number
	myEdict->s->number = myEdict - g_entities;
	myEdict->ent = this;
	parent = 0;
	eventList = 0;
	wsScript = 0;
	matrix.identity();
	bMarkedForDelete = false;
	spawnFlags = 0;
}
BaseEntity::~BaseEntity() {
	if(attachments.size()) {
		for(u32 i = 0; i < attachments.size(); i++) {
			BaseEntity *e = attachments[i];
			e->parent = 0;
			e->myEdict->s->parentNum = ENTITYNUM_NONE;
		}
		attachments.clear();
	}
	detachFromParent();
	unlink(); // fries edict_s::bspBoxDesc
	if(_myEntityState) {
		// free the entityState_s that we have alloced
		assert(_myEntityState == myEdict->s);
		delete _myEntityState;
		_myEntityState = 0;
	}
	if(eventList) {
		delete eventList;
	}
	if(wsScript) {
		delete wsScript;
	}
	memset (myEdict, 0, sizeof(*myEdict));
	myEdict->freetime = g_time;
	myEdict->s = 0;
}
void BaseEntity::printInfo() const {
	// TODO?
}
void BaseEntity::dropToFloor(float zOfs) {
	trace_c tr;
	tr.setupRay(getOrigin(),getOrigin()+vec3_c(0,0,-8192.f));
	g_physWorld->traceRay(tr,this);
	if(tr.hasHit()) {
		this->setOrigin(tr.getHitPos()+vec3_c(0,0,-zOfs));
	}
}
void BaseEntity::printTouchingAreas() const {
	g_core->Print("Bounds: %f %f %f, %f %f %f\n",
		this->myEdict->absBounds.mins.x,
		this->myEdict->absBounds.mins.y,
		this->myEdict->absBounds.mins.z,
		this->myEdict->absBounds.maxs.x,
		this->myEdict->absBounds.maxs.y,
		this->myEdict->absBounds.maxs.z
		);
	bspBoxDesc_s *bd = myEdict->bspBoxDesc;
	g_core->Print("Touching %i areas: ",bd->areas.size());
	for(u32 i = 0; i < bd->areas.size(); i++) {
		if(i)
			g_core->Print(",");
		g_core->Print("%i",bd->areas[i]);
	}
	g_core->Print("\n");
}
void BaseEntity::setKeyValue(const char *key, const char *value) {
	if(key[0] == '@')
		key++;

	if(g_baseEntity_debugSetKeyValue.getInt()) {
		g_core->Print("BaseEntity::setKeyValue: <%s> <%s>\n",key,value);
	}
	if(key[0] == '#' || key[0] == '$') {
		// MoHAA script variables of the entity ("#set 1", "$type metal")
		G_MohScript_SetEntityKey(this,key,value);
	} else if(!_stricmp(key,"setthread")) {
		// MoHAA: level script label started when this (trigger) entity fires
		G_MohScript_SetEntityKey(this,"$setthread",value);
	} else if(!_stricmp(key,"origin")) {
		this->setOrigin(value);
	} else if(!_stricmp(key,"angles")) {
		this->setAngles(value);
	} else if(!_stricmp(key,"rotation")) {
		axis_c ax;
		ax.fromString(value);
		this->setAngles(ax.toAngles());
	} else if(!_stricmp(key,"angle")) {
		// it's used in Q3 maps and somehow
		// in Prey's game/roadhouse as well
		float angle = atof(value);
		this->setAngles(vec3_c(0,angle,0));
	} else if(!_stricmp(key,"targetname")) {
		this->setTargetName(value);
	} else if(!_stricmp(key,"scriptName")) {
		this->setScriptName(value);
	} else if(!_stricmp(key,"target")) {
		this->setTarget(value);
	} else if(!_stricmp(key,"spawnFlags")) {
		this->spawnFlags = atoi(value);
	} else if(!_stricmp(key,"parent")) {
		this->postEvent(0,"setparent",value,"-1","1");
		//this->setParent(value,-1,true);
	} else if(!_stricmp(key,"addAttachment")) {
		// spawn new entity and attach it to this one
		char objName[256];
		char tagName[256];
		int bRemoveWithParent = 1;
		sscanf(value,"%s %s",objName,tagName,&bRemoveWithParent);
		g_core->Print("BaseEntity::addAttachment: %s %s (%i)\n",objName,tagName,bRemoveWithParent);
		BaseEntity *child = G_SpawnClass(objName);
		if(child) {
			child->setParent(this,0);
		} else {

		}
	} else if(!_stricmp(key,"setLastAttachmentKeyValue")) {
		// cast a key-value on the last spawned attachment
		if(attachments.size() == 0) {
			g_core->RedWarning("setLastAttachmentKeyValue: entity has no attachments\n");
		} else {
			// get last attachment
			BaseEntity *be = attachments[attachments.size()-1];
			str txt = value;
			str newKey;
			const char *newValue = txt.getToken(newKey);
			g_core->Print("Passing \"%s %s\" keyvalue to attachemnt\n",newKey.c_str(),newValue);
			be->setKeyValue(newKey.c_str(),newValue);
		}
#if 1
	} else if(!_stricmp(key,"wm_announce")) {
		g_core->Print("^2WM_ANNOUCE: %s\n",value);
	} else if(!_stricmp(key,"setPosition")) {
		const char *posStr = value;
		BaseEntity *e = G_FindFirstEntityWithTargetName(posStr);
		if(e) {
			this->setOrigin(e->getOrigin());
		} 
#endif
	} else if(!_stricmp(key,"printMsg")) {
		g_core->Print("%s\n",value);
	} else {

	}
}	
void BaseEntity::iterateKeyValues(class keyValuesListener_i *listener) const {
	vec3_c curPosition = this->getOrigin();
	if(curPosition.isNull() == false) {
		listener->addKeyValue("origin",curPosition);
	}
	vec3_c curAngles = this->getAngles();
	if(curAngles.isNull() == false) {
		listener->addKeyValue("angles",curAngles);
	}
	if(this->hasTargetName()) {
		listener->addKeyValue("targetname",getTargetName());
	}
	if(this->hasTarget()) {
		listener->addKeyValue("target",getTarget());
	}
}
void BaseEntity::applyKeyValues(const entDefAPI_i *list) {
	for(u32 i = 0; i < list->getNumKeyValues(); i++) {
		const char *k, *v;
		list->getKeyValue(i, &k, &v);
		setKeyValue(k,v);
	}
}
void BaseEntity::setEntityType(int newEType) {
	_myEntityState->eType = newEType;
}
void BaseEntity::processEvent(class eventBaseAPI_i *ev) {
	if(!_stricmp(ev->getEventName(),"setparent")) {
		const char *targetName = ev->getArg(0);
		const char *tag = ev->getArg(1);
		const char *enableLocalOffset = ev->getArg(2);
		this->setParent(targetName,atoi(tag),atoi(enableLocalOffset));
	} else if(!_stricmp(ev->getEventName(),"remove")) {
		bMarkedForDelete = true;
	} else if(!_stricmp(ev->getEventName(),"activateTargets")) {
		// delayed target activation, arg0 is the activator entity number (-1 if none)
		BaseEntity *activator = 0;
		int activatorNum = ev->getArg(0) ? atoi(ev->getArg(0)) : -1;
		if(activatorNum >= 0 && activatorNum < MAX_GENTITIES) {
			activator = g_entities[activatorNum].ent;
		}
		activateTargets(activator);
	}
}
void BaseEntity::activateTargets(class BaseEntity *activator) {
	if(hasTarget() == false)
		return;
	arraySTD_c<BaseEntity *> ents;
	G_GetEntitiesWithTargetName(getTarget(),ents);
	for(u32 i = 0; i < ents.size(); i++) {
		ents[i]->triggerBy(this,activator);
	}
}
void BaseEntity::activateTargetsDelayed(class BaseEntity *activator, int delayInMsec) {
	if(delayInMsec <= 0) {
		activateTargets(activator);
		return;
	}
	char buf[32];
	sprintf(buf,"%i",activator ? activator->getEntNum() : -1);
	postEvent(g_time + delayInMsec,"activateTargets",buf);
}
void BaseEntity::postEvent(int execTime, const char *eventName, const char *arg0, const char *arg1, const char *arg2, const char *arg3) {
	if(eventList == 0) {
		eventList = new eventList_c;
	}
	eventList->addEvent(execTime,eventName,arg0,arg1,arg2,arg3);
}	
void BaseEntity::removeAfterDelay(int delay) {
	postEvent(g_time+delay,"remove");
}
// maybe I should put those functions in ModelEntity...
void BaseEntity::link() {
	// let the server handle the linking
	g_server->linkEntity(this->myEdict);
}
void BaseEntity::unlink() {
	// unlink entity from server
	g_server->unlinkEntity(this->myEdict);
}
void BaseEntity::setOrigin(const vec3_c &newXYZ) {
	myEdict->s->origin = newXYZ;
	matrix.fromAnglesAndOrigin(this->myEdict->s->angles,this->myEdict->s->origin);
	recalcABSBounds();
	link();
}
void BaseEntity::setAngles(const class vec3_c &newAngles) {
	myEdict->s->angles = newAngles;
	matrix.fromAnglesAndOrigin(this->myEdict->s->angles,this->myEdict->s->origin);
	recalcABSBounds();
	link();
}
void BaseEntity::setMatrix(const class matrix_c &newMat) {
	myEdict->s->angles = newMat.getAngles();
	myEdict->s->origin = newMat.getOrigin();	
	this->matrix = newMat;
	recalcABSBounds();
	link();
}
class vec3_c BaseEntity::getCenter() const {
	return myEdict->absBounds.getCenter();
}
const vec3_c &BaseEntity::getOrigin() const {
	return myEdict->s->origin;
}
const class vec3_c &BaseEntity::getScale() const {
	return myEdict->s->scale;
}
const vec3_c &BaseEntity::getAngles() const {
	return myEdict->s->angles;
}
void BaseEntity::recalcABSBounds() {
	aabb tmpLocalBB;
	this->getLocalBounds(tmpLocalBB);
	matrix.transformAABB(tmpLocalBB,myEdict->absBounds);
}
void BaseEntity::getLocalBounds(aabb &out) const {
	out.fromHalfSize(16.f);
}
u32 BaseEntity::getEntNum() const {
	return myEdict->s->number;
}
bool BaseEntity::hasClassName(const char *className) const {
	const char *cn = getClassName();
	return !_stricmp(cn,className);
}
const char *BaseEntity::getScriptName() const {
	return scriptName;
}
void BaseEntity::setScriptName(const char *newScriptName) {
	scriptName = newScriptName;
}
bool BaseEntity::hasScriptName() const {
	if(scriptName.length())
		return true;
	return false;
}
const char *BaseEntity::getTargetName() const {
	return targetName;
}
void BaseEntity::setTargetName(const char *newTargetName) {
	targetName = newTargetName;
}
bool BaseEntity::hasTargetName() const {
	if(targetName.length())
		return true;
	return false;
}
const char *BaseEntity::getTarget() const {
	return target;
}
void BaseEntity::setTarget(const char *newTarget) {
	target = newTarget;
}
bool BaseEntity::hasTarget() const {
	if(target.length())
		return true;
	return false;
}
void BaseEntity::postSpawn() {
	if(scriptName.size()) {
		G_WolfScript_StartSpawnScript(this);
	}
}
u32 BaseEntity::processPendingEvents() {
	if(eventList == 0)
		return 0;
	u32 c_executed = eventList->executeEvents(g_time,this);
	if(bMarkedForDelete) {
		delete this;
	}
	return c_executed;
}
void BaseEntity::hideEntity() {
	myEdict->s->hideEntity();
}
void BaseEntity::showEntity() {
	myEdict->s->showEntity();
}
void BaseEntity::toggleEntityVisibility() {
	if(myEdict->s->isHidden()) {
		myEdict->s->showEntity();
	} else {
		myEdict->s->hideEntity();
	}
}
void BaseEntity::setParent(BaseEntity *newParent, const char *tagName, bool enableLocalOffset) {
	int tagNum = newParent->getBoneNumForName(tagName);
	setParent(newParent,tagNum,enableLocalOffset);
}
void BaseEntity::setParent(BaseEntity *newParent, int tagNum, bool enableLocalOffset) {
	if(parent) {
		detachFromParent();
	}
	if(newParent == 0)
		return;
	parent = newParent;
	myEdict->s->parentNum = newParent->getEntNum();
	myEdict->s->parentTagNum = tagNum;
	if(enableLocalOffset) {
		const matrix_c &thisMat = this->getMatrix();
		const matrix_c &parentMat = parent->getMatrix();
		matrix_c ofs = parentMat.getInversed() * thisMat;
		myEdict->s->parentOffset = ofs.getOrigin();
	} else {
		myEdict->s->parentOffset.zero();
	}
	parent->attachments.push_back(this);
}
void BaseEntity::setParent(const char *parentTargetName, int tagNum, bool enableLocalOffset) {
	setParent(G_FindFirstEntityWithTargetName(parentTargetName),tagNum,enableLocalOffset);
}
int BaseEntity::getParentTagNum() const {
	return myEdict->s->parentTagNum;
}
void BaseEntity::detachFromParent() {
	if(parent == 0) {
		assert(this->myEdict->s->parentNum == ENTITYNUM_NONE);
		return;
	}
	parent->attachments.remove(this);
	parent = 0;
	myEdict->s->parentNum = ENTITYNUM_NONE;
	myEdict->s->parentTagNum = -1;
}
void BaseEntity::setLocalAttachmentAngles(const vec3_c &newAngles) {
	myEdict->s->localAttachmentAngles = newAngles;
}
// BaseEntity has no model so we cant do much here.
// This function is virtual and overriden in ModelEntity
bool BaseEntity::getBoneWorldOrientation(u32 tagNum, class matrix_c &out) {
	out = this->matrix;
	return true; // error
}
// update origin/angles/matrix fields of entity attached to another
void BaseEntity::updateAttachmentOrigin() {
	if(parent == 0) {
		return;
	}
	// recursively update orientation
	parent->updateAttachmentOrigin();

	matrix_c mat;
	if(myEdict->s->parentTagNum == -1) { 
		// parent matrix
		mat = parent->getMatrix();
	} else {
		// get world space matrix of parent tag/bone
		parent->getBoneWorldOrientation(myEdict->s->parentTagNum,mat);
	}
	this->setOrigin(mat.getOrigin());
	this->setAngles(mat.getAngles());
	//if(cent->currentState.parentOffset.isAlmostZero() == false) {
	//	matrix_c matAngles = mat;
	//	matAngles.setOrigin(vec3_origin);
	//	vec3_c ofs;
	//	matAngles.transformPoint(cent->currentState.parentOffset,ofs);
	//	cent->lerpOrigin += ofs;
	//}
}
void BaseEntity::setEntityLightRadius(float newEntityLightRadius) {
	myEdict->s->lightRadius = newEntityLightRadius;
}
void BaseEntity::setEntityLightColor(const vec3_c &color) {
	myEdict->s->lightColor = color;
	myEdict->s->lightFlags |= LF_COLOURED;
}
void BaseEntity::setTrailEmitterMaterial(const char *matName) {
	myEdict->s->trailEmitterMaterial = G_RenderMaterialIndex(matName);
}
void BaseEntity::setTrailEmitterSpriteRadius(float newRadius) {
	myEdict->s->trailEmitterSpriteRadius = newRadius;
}
void BaseEntity::setTrailEmitterInterval(int newInterval) {
	myEdict->s->trailEmitterInterval = newInterval;
}
void BaseEntity::setLoopSound(const char *soundName) {
	if(soundName == 0 || soundName[0] == 0) {
		myEdict->s->loopSound = 0;
		return;
	}
	myEdict->s->loopSound = G_SoundIndex(soundName);
}
const aabb &BaseEntity::getAbsBounds() const {
	return this->myEdict->absBounds;
}
#include <shared/bspBoxDesc.h>
// returns the count of BSP areas touching this entity
u32 BaseEntity::getNumTouchingAreas() const {
	return this->myEdict->bspBoxDesc->getNumAreas();
}
u32 BaseEntity::getTouchingArea(u32 localIdx) const {
	return this->myEdict->bspBoxDesc->getArea(localIdx);
}
bool BaseEntity::openAreaPortalIfPossible() {
	u32 touchingAreas = getNumTouchingAreas();
	if(touchingAreas > 1) {
		if(touchingAreas != 2) {
			g_core->RedWarning("BaseEntity::openAreaPortalIfPossible: entity %i (%s) touches more than two areas - %i\n",
				getEntNum(),getRenderModelName(),touchingAreas);
		}
		int area0 = this->getTouchingArea(0);
		int area1 = this->getTouchingArea(1);
		// mark portal as open 
		g_server->adjustAreaPortalState(area0,area1,true);
		return true;
	}
	return false;
}
bool BaseEntity::closeAreaPortalIfPossible() {
	u32 touchingAreas = getNumTouchingAreas();
	if(touchingAreas > 1) {
		if(touchingAreas != 2) {
			g_core->RedWarning("BaseEntity::openAreaPortalIfPossible: entity %i (%s) touches more than two areas - %i\n",
				getEntNum(),getRenderModelName(),touchingAreas);
		}
		int area0 = this->getTouchingArea(0);
		int area1 = this->getTouchingArea(1);
		// mark portal as closed
		g_server->adjustAreaPortalState(area0,area1,false);
		return true;
	}
	return false;
}
void BaseEntity::startWolfScript(const class wsScriptBlock_c *block, bool bRunNow) {
	if(wsScript == 0)
		wsScript = new wsEntityInstance_c(this);
	wsScript->startWolfScript(block,bRunNow);
}
bool BaseEntity::wasWolfScriptActionDenied() const {
	return wsScript && wsScript->wasDenied();
}
void BaseEntity::runWolfScript() {
	if(wsScript == 0)
		return;
	wsScript->runWolfScript();
}
// for lua wrapper
bool BaseEntity::addLuaEventHandler(struct lua_State *L, const char *eventName, int func) {
#ifdef G_ENABLE_LUA_SCRIPTING
	if(!_stricmp(eventName,"runFrame")) {
		lua_runFrameHandlers.addEventHandler(L,func);
		return false;
	} 
	g_core->RedWarning("BaseEntity::addLuaEventHandler: unknown event name %s\n",eventName);
#else
	g_core->RedWarning("BaseEntity::addLuaEventHandler: LUA scripting disabled\n");
#endif
	return true;
}
#include <api/ddAPI.h>

void BaseEntity::debugDrawAbsBounds(class rDebugDrawer_i *dd) {
	dd->drawBBLines(this->myEdict->absBounds);
}