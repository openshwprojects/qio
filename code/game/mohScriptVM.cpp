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
// mohScriptVM.cpp - values, threads and built-in commands of the MoHAA .scr interpreter.
// Semantics follow the Morpheus script VM (see OpenMoHAA code/script and code/fgame):
// "thread" runs the new thread at once until its first wait, "waitthread" suspends the caller
// until the called thread ends, command on a targetname with many entities runs for each of them.
#include "g_local.h"
#include "mohScriptLocal.h"
#include "classes/BaseEntity.h"
#include "classes/ModelEntity.h"
#include "classes/Player.h"
#include <api/coreAPI.h>
#include <api/cvarAPI.h>
#include <api/vfsAPI.h>
#include <math/vec3.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>

// nested "thread" calls deeper than this are started on the next scheduler pass
#define MOH_MAX_EXEC_DEPTH 32
// warnings printed without g_scr_verbose
#define MOH_MAX_WARNINGS 40

struct mohEntityVars_s {
	mohEntityRef_c *ref; // one reference held by this table
	mohVarMap_t vars;
	int soundDoneTime;
	bool bLocked;
	bool bMadeNotSolid;
};

static std::map<BaseEntity*, mohEntityVars_s*> moh_entityVars;
static std::map<int, mohThread_c*> moh_threads;
static int moh_nextThreadId = 1;
static mohVarMap_t moh_levelVars;
static mohVarMap_t moh_gameVars;
static mohVarMap_t moh_parmVars;
static bool moh_bPrespawned = false;
static bool moh_bSpawned = false;
static int moh_frameNum = 0;
static int moh_execDepth = 0;
static int moh_numWarnings = 0;
static std::map<std::string, int> moh_missingTargetNames;

static void MOHVM_Warn(const mohThread_c *t, const char *fmt, ...) {
	moh_numWarnings++;
	if(moh_numWarnings > MOH_MAX_WARNINGS && !MOH_Verbose()) {
		if(moh_numWarnings == MOH_MAX_WARNINGS + 1)
			g_core->Print("MoHScript: further warnings suppressed (set g_scr_verbose 1)\n");
		return;
	}
	char buf[2048];
	va_list argptr;
	va_start(argptr, fmt);
	_vsnprintf(buf, sizeof(buf) - 1, fmt, argptr);
	va_end(argptr);
	buf[sizeof(buf) - 1] = 0;
	if(t && t->script) {
		g_core->Print("^3MoHScript warning: %s:%i: %s\n", t->script->name.c_str(), t->script->getLine(t->pc > 0 ? t->pc - 1 : 0), buf);
	} else {
		g_core->Print("^3MoHScript warning: %s\n", buf);
	}
}

static std::string MOH_FloatToString(float f) {
	char buf[64];
	sprintf(buf, "%f", f);
	// strip trailing zeros
	char *dot = strchr(buf, '.');
	if(dot) {
		char *end = buf + strlen(buf) - 1;
		while(end > dot && *end == '0')
			*end-- = 0;
		if(end == dot)
			*end = 0;
	}
	if(!strcmp(buf, "-0"))
		strcpy(buf, "0");
	return buf;
}

//
// entity table
//
static mohEntityVars_s *MOHVM_GetEntityVars(BaseEntity *e, bool bCreate) {
	if(e == 0)
		return 0;
	std::map<BaseEntity*, mohEntityVars_s*>::iterator it = moh_entityVars.find(e);
	if(it != moh_entityVars.end()) {
		mohEntityVars_s *ev = it->second;
		if(ev->ref->ptr.getPtr() == e)
			return ev;
		// the entity was deleted and a new one got the same address
		ev->ref->release();
		delete ev;
		moh_entityVars.erase(it);
	}
	if(bCreate == false)
		return 0;
	mohEntityVars_s *ev = new mohEntityVars_s;
	ev->ref = new mohEntityRef_c;
	ev->ref->addRef();
	ev->ref->ptr = e;
	ev->soundDoneTime = 0;
	ev->bLocked = false;
	ev->bMadeNotSolid = false;
	moh_entityVars[e] = ev;
	return ev;
}
static void MOHVM_CleanupEntityVars() {
	std::map<BaseEntity*, mohEntityVars_s*>::iterator it = moh_entityVars.begin();
	while(it != moh_entityVars.end()) {
		mohEntityVars_s *ev = it->second;
		if(ev->ref->ptr.getPtr() == 0) {
			ev->ref->release();
			delete ev;
			moh_entityVars.erase(it++);
		} else {
			++it;
		}
	}
}

//
// mohValue_c
//
mohValue_c::mohValue_c() {
	type = MV_NIL;
	intVal = 0;
	extraVal = 0;
	vec[0] = vec[1] = vec[2] = 0.f;
	ref = 0;
}
mohValue_c::mohValue_c(const mohValue_c &other) {
	type = MV_NIL;
	intVal = 0;
	extraVal = 0;
	vec[0] = vec[1] = vec[2] = 0.f;
	ref = 0;
	*this = other;
}
mohValue_c::~mohValue_c() {
	if(ref)
		ref->release();
}
mohValue_c &mohValue_c::operator = (const mohValue_c &other) {
	if(this == &other)
		return *this;
	// copy first; "other" may live inside an array that releasing our ref frees
	mohRefCounted_c *newRef = other.ref;
	if(newRef)
		newRef->addRef();
	mohValueType_e newType = other.type;
	int newInt = other.intVal;
	int newExtra = other.extraVal;
	float newVec[3] = { other.vec[0], other.vec[1], other.vec[2] };
	std::string newStr = other.strVal;
	mohRefCounted_c *oldRef = ref;
	type = newType;
	intVal = newInt;
	extraVal = newExtra;
	vec[0] = newVec[0];
	vec[1] = newVec[1];
	vec[2] = newVec[2];
	strVal.swap(newStr);
	ref = newRef;
	if(oldRef)
		oldRef->release();
	return *this;
}
void mohValue_c::setRef(mohRefCounted_c *r) {
	if(r)
		r->addRef();
	mohRefCounted_c *oldRef = ref;
	ref = r;
	if(oldRef)
		oldRef->release();
}
void mohValue_c::clear() {
	setRef(0);
	type = MV_NIL;
	strVal.clear();
}
void mohValue_c::setString(const char *s) {
	setRef(0);
	type = MV_STRING;
	strVal = s ? s : "";
}
void mohValue_c::setString(const std::string &s) {
	setRef(0);
	type = MV_STRING;
	strVal = s;
}
void mohValue_c::setInt(int i) {
	setRef(0);
	strVal.clear();
	type = MV_INT;
	intVal = i;
}
void mohValue_c::setFloat(float f) {
	setRef(0);
	strVal.clear();
	type = MV_FLOAT;
	vec[0] = f;
}
void mohValue_c::setVector(float x, float y, float z) {
	setRef(0);
	strVal.clear();
	type = MV_VECTOR;
	vec[0] = x;
	vec[1] = y;
	vec[2] = z;
}
void mohValue_c::setVector(const float *v) {
	setVector(v[0], v[1], v[2]);
}
void mohValue_c::setEntity(BaseEntity *e) {
	if(e == 0) {
		setNullEntity();
		return;
	}
	mohEntityVars_s *ev = MOHVM_GetEntityVars(e, true);
	setRef(ev->ref);
	strVal.clear();
	type = MV_ENTITY;
}
void mohValue_c::setNullEntity() {
	setRef(0);
	strVal.clear();
	type = MV_ENTITY;
}
void mohValue_c::setListener(int kind, int extra) {
	setRef(0);
	strVal.clear();
	type = MV_LISTENER;
	intVal = kind;
	extraVal = extra;
}
void mohValue_c::setArray(mohArray_c *a) {
	setRef(a);
	strVal.clear();
	type = MV_ARRAY;
}
void mohValue_c::setConstArray(mohConstArray_c *a) {
	setRef(a);
	strVal.clear();
	type = MV_CONSTARRAY;
}
BaseEntity *mohValue_c::getEntity() const {
	if(type != MV_ENTITY || ref == 0)
		return 0;
	return ((mohEntityRef_c*)ref)->ptr.getPtr();
}
mohArray_c *mohValue_c::getArray() const {
	if(type != MV_ARRAY)
		return 0;
	return (mohArray_c*)ref;
}
mohConstArray_c *mohValue_c::getConstArray() const {
	if(type != MV_CONSTARRAY)
		return 0;
	return (mohConstArray_c*)ref;
}
std::string mohValue_c::toString() const {
	char buf[64];
	switch(type) {
	case MV_NIL:
		return "NIL";
	case MV_STRING:
		return strVal;
	case MV_INT:
		sprintf(buf, "%i", intVal);
		return buf;
	case MV_FLOAT:
		return MOH_FloatToString(vec[0]);
	case MV_VECTOR:
		return "( " + MOH_FloatToString(vec[0]) + " " + MOH_FloatToString(vec[1]) + " " + MOH_FloatToString(vec[2]) + " )";
	case MV_ENTITY:
		{
			BaseEntity *e = getEntity();
			if(e == 0)
				return "NULL";
			if(e->hasTargetName())
				return std::string("$") + e->getTargetName();
			sprintf(buf, "*%i", e->getEntNum());
			return buf;
		}
	case MV_LISTENER:
		switch(intVal) {
		case ML_GAME:
			return "game";
		case ML_LEVEL:
			return "level";
		case ML_LOCAL:
			return "local";
		case ML_PARM:
			return "parm";
		case ML_GROUP:
			return "group";
		default:
			return "listener";
		}
	case MV_ARRAY:
		return "array";
	case MV_CONSTARRAY:
		return "const array";
	}
	return "";
}
int mohValue_c::toInt() const {
	switch(type) {
	case MV_INT:
		return intVal;
	case MV_FLOAT:
		return (int)vec[0];
	case MV_STRING:
		return atoi(strVal.c_str());
	case MV_ENTITY:
		{
			BaseEntity *e = getEntity();
			return e ? (int)e->getEntNum() : 0;
		}
	default:
		return 0;
	}
}
float mohValue_c::toFloat() const {
	switch(type) {
	case MV_INT:
		return (float)intVal;
	case MV_FLOAT:
		return vec[0];
	case MV_STRING:
		return (float)atof(strVal.c_str());
	default:
		return 0.f;
	}
}
bool mohValue_c::toBool() const {
	switch(type) {
	case MV_NIL:
		return false;
	case MV_STRING:
		return strVal.size() != 0;
	case MV_INT:
		return intVal != 0;
	case MV_FLOAT:
		return fabs(vec[0]) >= 0.0001f;
	case MV_ENTITY:
		return getEntity() != 0;
	default:
		return true;
	}
}
bool mohValue_c::toVector(float *out) const {
	if(type == MV_VECTOR) {
		out[0] = vec[0];
		out[1] = vec[1];
		out[2] = vec[2];
		return true;
	}
	if(type == MV_STRING) {
		const char *s = strVal.c_str();
		while(*s == ' ' || *s == '(')
			s++;
		if(sscanf(s, "%f %f %f", &out[0], &out[1], &out[2]) == 3)
			return true;
	}
	if(type == MV_ENTITY) {
		BaseEntity *e = getEntity();
		if(e) {
			const vec3_c &o = e->getOrigin();
			out[0] = o.x;
			out[1] = o.y;
			out[2] = o.z;
			return true;
		}
	}
	return false;
}
int mohValue_c::size() const {
	switch(type) {
	case MV_NIL:
		return -1;
	case MV_STRING:
		return (int)strVal.size();
	case MV_ENTITY:
		return getEntity() ? 1 : 0;
	case MV_ARRAY:
		return (int)getArray()->elements.size();
	case MV_CONSTARRAY:
		return (int)getConstArray()->elements.size();
	default:
		return 1;
	}
}
const char *mohValue_c::typeName() const {
	switch(type) {
	case MV_NIL:
		return "NIL";
	case MV_STRING:
		return "string";
	case MV_INT:
		return "int";
	case MV_FLOAT:
		return "float";
	case MV_VECTOR:
		return "vector";
	case MV_ENTITY:
		return getEntity() ? "listener" : "NULL";
	case MV_LISTENER:
		return "listener";
	case MV_ARRAY:
		return "array";
	case MV_CONSTARRAY:
		return "const array";
	}
	return "unknown";
}
bool mohValue_c::equals(const mohValue_c &o) const {
	if(type == MV_NIL || o.type == MV_NIL)
		return type == o.type;
	if(type == MV_ENTITY && o.type == MV_ENTITY)
		return getEntity() == o.getEntity();
	if(isNumeric() && o.isNumeric()) {
		if(type == MV_INT && o.type == MV_INT)
			return intVal == o.intVal;
		return fabs(toFloat() - o.toFloat()) < 0.0001f;
	}
	if(type == MV_VECTOR && o.type == MV_VECTOR) {
		return fabs(vec[0] - o.vec[0]) < 0.0001f && fabs(vec[1] - o.vec[1]) < 0.0001f && fabs(vec[2] - o.vec[2]) < 0.0001f;
	}
	if(type == MV_STRING || o.type == MV_STRING) {
		if(type == MV_LISTENER || o.type == MV_LISTENER || type == MV_ARRAY || o.type == MV_ARRAY
			|| type == MV_CONSTARRAY || o.type == MV_CONSTARRAY)
			return false;
		return toString() == o.toString();
	}
	if(type == MV_LISTENER && o.type == MV_LISTENER)
		return intVal == o.intVal && extraVal == o.extraVal;
	if((type == MV_ARRAY || type == MV_CONSTARRAY) && type == o.type)
		return ref == o.ref;
	return false;
}

bool MOH_MakeArrayKey(const mohValue_c &v, mohArrayKey_s &out) {
	out.bInt = false;
	out.i = 0;
	out.s.clear();
	switch(v.getType()) {
	case MV_INT:
		out.bInt = true;
		out.i = v.toInt();
		return true;
	case MV_FLOAT:
		{
			float f = v.toFloat();
			if(floor(f) == f) {
				out.bInt = true;
				out.i = (int)f;
			} else {
				out.s = v.toString();
			}
			return true;
		}
	case MV_STRING:
		{
			std::string s = v.toString();
			const char *p = s.c_str();
			if(*p == '-')
				p++;
			bool bNumber = *p != 0;
			for(const char *q = p; *q; q++) {
				if(*q < '0' || *q > '9') {
					bNumber = false;
					break;
				}
			}
			if(bNumber) {
				out.bInt = true;
				out.i = atoi(s.c_str());
			} else {
				out.s = s;
			}
			return true;
		}
	case MV_ENTITY:
		out.s = v.toString();
		return true;
	default:
		return false;
	}
}

//
// threads
//
static mohThread_c *MOHVM_FindThread(int id) {
	std::map<int, mohThread_c*>::iterator it = moh_threads.find(id);
	if(it == moh_threads.end())
		return 0;
	return it->second;
}
int MOHVM_GetNumThreads() {
	int c = 0;
	for(std::map<int, mohThread_c*>::iterator it = moh_threads.begin(); it != moh_threads.end(); ++it) {
		if(it->second->state != MTS_DONE)
			c++;
	}
	return c;
}
static void MOHVM_FinishThread(mohThread_c *t, const mohValue_c &ret) {
	t->returnValue = ret;
	t->state = MTS_DONE;
	t->stack.clear();
	if(MOH_Verbose()) {
		g_core->Print("MoHScript: thread %i (%s::%s) ended\n", t->id, t->script->name.c_str(), t->startLabel.c_str());
	}
	if(t->parentWaiting) {
		mohThread_c *p = MOHVM_FindThread(t->parentWaiting);
		if(p && p->state == MTS_WAIT_THREAD && p->waitThreadId == t->id) {
			p->state = MTS_READY;
			p->waitThreadId = 0;
			if(p->bPushOnResume)
				p->resumeValue = ret;
		}
		t->parentWaiting = 0;
	}
}
static void MOHVM_Execute(mohThread_c *t);

mohThread_c *MOHVM_StartThread(mohScriptFile_c *scr, int pos, const mohValue_c &self, const mohValue_c *args, int numArgs, const char *labelName) {
	mohThread_c *t = new mohThread_c;
	t->id = moh_nextThreadId++;
	t->script = scr;
	t->pc = pos;
	t->self = self;
	for(int i = 0; i < numArgs; i++)
		t->args.push_back(args[i]);
	t->startLabel = labelName ? labelName : "";
	moh_threads[t->id] = t;
	if(MOH_Verbose()) {
		g_core->Print("MoHScript: thread %i started at %s::%s\n", t->id, scr->name.c_str(), t->startLabel.c_str());
	}
	if(moh_execDepth < MOH_MAX_EXEC_DEPTH)
		MOHVM_Execute(t);
	return t;
}

static mohVarMap_t *MOHVM_GetListenerVars(const mohThread_c *t, const mohValue_c &v) {
	switch(v.getListenerKind()) {
	case ML_GAME:
		return &moh_gameVars;
	case ML_LEVEL:
		return &moh_levelVars;
	case ML_PARM:
		return &moh_parmVars;
	case ML_LOCAL:
		{
			if(t && t->id == v.getListenerExtra())
				return (mohVarMap_t*)&t->locals;
			mohThread_c *o = MOHVM_FindThread(v.getListenerExtra());
			if(o)
				return &o->locals;
			return 0;
		}
	case ML_GROUP:
		{
			mohScriptFile_c *s = MOH_GetScriptByIndex(v.getListenerExtra());
			if(s)
				return &s->groupVars;
			return 0;
		}
	}
	return 0;
}

static void MOHVM_LookupTargetName(const std::string &name, mohValue_c &out) {
	arraySTD_c<BaseEntity*> ents;
	if(name.size()) {
		G_GetEntitiesWithTargetName(name.c_str(), ents);
		if(ents.size() == 0 && !_stricmp(name.c_str(), "player")) {
			for(u32 i = 0; i < MAX_CLIENTS; i++) {
				BaseEntity *e = g_entities[i].ent;
				if(e && g_entities[i].s && dynamic_cast<Player*>(e))
					ents.push_back(e);
			}
		}
	}
	if(ents.size() == 0) {
		std::string l = name;
		MOH_ToLower(l);
		int &c = moh_missingTargetNames[l];
		c++;
		if(c == 1 && MOH_Verbose())
			g_core->Print("MoHScript: targetname $%s does not exist\n", name.c_str());
		out.setNullEntity();
	} else if(ents.size() == 1) {
		out.setEntity(ents[0]);
	} else {
		mohConstArray_c *a = new mohConstArray_c;
		for(u32 i = 0; i < ents.size(); i++) {
			mohValue_c v;
			v.setEntity(ents[i]);
			a->elements.push_back(v);
		}
		out.setConstArray(a);
	}
}

static int MOHVM_GetEntityHealth(BaseEntity *e) {
	Player *pl = dynamic_cast<Player*>(e);
	if(pl)
		return pl->getHealth();
	ModelEntity *me = dynamic_cast<ModelEntity*>(e);
	if(me)
		return me->getHealth();
	return 100;
}

static std::string MOH_FixModelPath(const std::string &name) {
	if(name.size() == 0 || g_vfs->FS_FileExists(name.c_str()))
		return name;
	std::string tries[3];
	tries[0] = "models/" + name;
	tries[1] = name + ".tik";
	tries[2] = "models/" + name + ".tik";
	for(int i = 0; i < 3; i++) {
		if(g_vfs->FS_FileExists(tries[i].c_str()))
			return tries[i];
	}
	return name;
}

static void MOHVM_GetField(mohThread_c *t, const mohValue_c &obj, const std::string &name, mohValue_c &out) {
	out.clear();
	switch(obj.getType()) {
	case MV_LISTENER:
		{
			if(obj.getListenerKind() == ML_LEVEL && name == "time") {
				out.setFloat((g_time - g_startTime) * 0.001f);
				return;
			}
			if(obj.getListenerKind() == ML_LOCAL && name == "self") {
				// "local.self" is the self of that thread
				mohThread_c *o = (t && t->id == obj.getListenerExtra()) ? t : MOHVM_FindThread(obj.getListenerExtra());
				if(o)
					out = o->self;
				return;
			}
			mohVarMap_t *vars = MOHVM_GetListenerVars(t, obj);
			if(vars == 0)
				return;
			mohVarMap_t::iterator it = vars->find(name);
			if(it != vars->end())
				out = it->second;
			return;
		}
	case MV_ENTITY:
		{
			BaseEntity *e = obj.getEntity();
			if(e == 0) {
				if(MOH_Verbose() >= 2)
					MOHVM_Warn(t, "field '%s' of NULL entity", name.c_str());
				return;
			}
			if(name == "origin") {
				out.setVector(e->getOrigin());
				return;
			}
			if(name == "angles") {
				out.setVector(e->getAngles());
				return;
			}
			if(name == "targetname") {
				out.setString(e->getTargetName());
				return;
			}
			if(name == "target") {
				out.setString(e->getTarget());
				return;
			}
			if(name == "classname") {
				out.setString(e->getClassName());
				return;
			}
			if(name == "model") {
				out.setString(e->getRenderModelName());
				return;
			}
			if(name == "health") {
				out.setInt(MOHVM_GetEntityHealth(e));
				return;
			}
			if(name == "entnum") {
				out.setInt(e->getEntNum());
				return;
			}
			if(name == "centroid") {
				out.setVector(e->getCenter());
				return;
			}
			if(name == "forwardvector") {
				out.setVector(e->getForward());
				return;
			}
			if(name == "leftvector") {
				out.setVector(e->getLeft());
				return;
			}
			if(name == "upvector") {
				out.setVector(e->getUp());
				return;
			}
			mohEntityVars_s *ev = MOHVM_GetEntityVars(e, false);
			if(ev) {
				mohVarMap_t::iterator it = ev->vars.find(name);
				if(it != ev->vars.end())
					out = it->second;
			}
			return;
		}
	case MV_CONSTARRAY:
		{
			// field of a targetname with many entities: read the first one
			mohConstArray_c *a = obj.getConstArray();
			if(a->elements.size())
				MOHVM_GetField(t, a->elements[0], name, out);
			return;
		}
	default:
		if(MOH_Verbose() >= 2)
			MOHVM_Warn(t, "field '%s' of %s", name.c_str(), obj.typeName());
		return;
	}
}

// returns true if the field is a built-in entity property
static bool MOHVM_SetEntityBuiltinField(mohThread_c *t, BaseEntity *e, const std::string &name, const mohValue_c &value) {
	float v[3];
	if(name == "origin") {
		if(value.toVector(v))
			e->setOrigin(vec3_c(v[0], v[1], v[2]));
		else
			MOHVM_Warn(t, "origin set to %s", value.typeName());
		return true;
	}
	if(name == "angles") {
		if(value.toVector(v))
			e->setAngles(vec3_c(v[0], v[1], v[2]));
		else
			MOHVM_Warn(t, "angles set to %s", value.typeName());
		return true;
	}
	if(name == "angle") {
		e->setAngles(vec3_c(0, value.toFloat(), 0));
		return true;
	}
	if(name == "targetname") {
		e->setTargetName(value.toString().c_str());
		return true;
	}
	if(name == "target") {
		e->setTarget(value.toString().c_str());
		return true;
	}
	if(name == "health") {
		ModelEntity *me = dynamic_cast<ModelEntity*>(e);
		if(me)
			me->setHealth(value.toInt());
		return true;
	}
	if(name == "model") {
		e->setRenderModel(MOH_FixModelPath(value.toString()).c_str());
		return true;
	}
	return false;
}

static void MOHVM_Index(mohThread_c *t, const mohValue_c &obj, const mohValue_c &idx, mohValue_c &out) {
	out.clear();
	switch(obj.getType()) {
	case MV_ARRAY:
		{
			mohArrayKey_s key;
			if(!MOH_MakeArrayKey(idx, key))
				return;
			mohArray_c *a = obj.getArray();
			std::map<mohArrayKey_s, mohValue_c>::iterator it = a->elements.find(key);
			if(it != a->elements.end())
				out = it->second;
			return;
		}
	case MV_CONSTARRAY:
		{
			int i = idx.toInt();
			mohConstArray_c *a = obj.getConstArray();
			if(i >= 1 && i <= (int)a->elements.size())
				out = a->elements[i - 1];
			return;
		}
	case MV_ENTITY:
		if(idx.toInt() == 1)
			out = obj;
		return;
	case MV_STRING:
		{
			std::string s = obj.toString();
			int i = idx.toInt();
			if(i >= 0 && i < (int)s.size())
				out.setString(s.substr(i, 1));
			return;
		}
	case MV_VECTOR:
		{
			int i = idx.toInt();
			if(i >= 0 && i < 3)
				out.setFloat(obj.getVector()[i]);
			return;
		}
	case MV_NIL:
		return;
	default:
		if(MOH_Verbose() >= 2)
			MOHVM_Warn(t, "index applied to %s", obj.typeName());
		return;
	}
}

static void MOHVM_Assign(mohThread_c *t, const mohValue_c &base, const mohAssignPath_s &path, const std::vector<mohValue_c> &indexes, const mohValue_c &value) {
	mohValue_c cur = base;
	mohValue_c *slot = 0;
	size_t idxPos = 0;
	for(size_t i = 0; i < path.names.size(); i++) {
		bool bLast = (i + 1 == path.names.size());
		mohValue_c obj = slot ? *slot : cur;
		if(path.bIndex[i] == false) {
			const std::string &name = path.names[i];
			if(obj.getType() == MV_ENTITY) {
				BaseEntity *e = obj.getEntity();
				if(e == 0) {
					MOHVM_Warn(t, "assignment to field '%s' of NULL entity", name.c_str());
					return;
				}
				if(bLast && MOHVM_SetEntityBuiltinField(t, e, name, value))
					return;
				slot = &MOHVM_GetEntityVars(e, true)->vars[name];
			} else if(obj.getType() == MV_LISTENER) {
				mohVarMap_t *vars = MOHVM_GetListenerVars(t, obj);
				if(vars == 0) {
					MOHVM_Warn(t, "assignment to field '%s' of a dead listener", name.c_str());
					return;
				}
				slot = &(*vars)[name];
			} else if(obj.getType() == MV_CONSTARRAY && bLast) {
				// "$name.field = x" with many entities: set it on each
				mohConstArray_c *a = obj.getConstArray();
				for(size_t j = 0; j < a->elements.size(); j++) {
					BaseEntity *e = a->elements[j].getEntity();
					if(e && !MOHVM_SetEntityBuiltinField(t, e, name, value))
						MOHVM_GetEntityVars(e, true)->vars[name] = value;
				}
				return;
			} else {
				MOHVM_Warn(t, "assignment to field '%s' of %s", name.c_str(), obj.typeName());
				return;
			}
			if(bLast) {
				*slot = value;
				return;
			}
		} else {
			const mohValue_c &idx = indexes[idxPos++];
			if(slot && slot->getType() == MV_VECTOR && bLast) {
				// "local.v[2] += 32"
				int c = idx.toInt();
				if(c < 0 || c > 2) {
					MOHVM_Warn(t, "vector index %i out of range", c);
					return;
				}
				float v[3] = { slot->getVector()[0], slot->getVector()[1], slot->getVector()[2] };
				v[c] = value.toFloat();
				slot->setVector(v);
				return;
			}
			if(slot && (slot->getType() == MV_NIL || slot->getType() == MV_ARRAY)) {
				if(slot->getType() != MV_ARRAY) {
					// arrays are created on first use
					slot->setArray(new mohArray_c);
				}
				mohArrayKey_s key;
				if(!MOH_MakeArrayKey(idx, key)) {
					MOHVM_Warn(t, "bad array index type %s", idx.typeName());
					return;
				}
				mohArray_c *a = slot->getArray();
				if(bLast) {
					a->elements[key] = value;
					return;
				}
				slot = &a->elements[key];
			} else if(obj.getType() == MV_ARRAY) {
				mohArrayKey_s key;
				if(!MOH_MakeArrayKey(idx, key)) {
					MOHVM_Warn(t, "bad array index type %s", idx.typeName());
					return;
				}
				mohArray_c *a = obj.getArray();
				if(bLast) {
					a->elements[key] = value;
					return;
				}
				slot = &a->elements[key];
			} else {
				// entity lists and targetnames are read only, index them as values
				if(bLast) {
					MOHVM_Warn(t, "cannot assign to an element of %s", obj.typeName());
					return;
				}
				MOHVM_Index(t, obj, idx, cur);
				slot = 0;
			}
		}
	}
}

static void MOHVM_BinaryOp(mohThread_c *t, int op, const mohValue_c &a, const mohValue_c &b, mohValue_c &out) {
	if(op == MBO_EQ) {
		out.setInt(a.equals(b) ? 1 : 0);
		return;
	}
	if(op == MBO_NE) {
		out.setInt(a.equals(b) ? 0 : 1);
		return;
	}
	if(a.isNil() || b.isNil()) {
		if(MOH_Verbose() >= 2)
			MOHVM_Warn(t, "binary operator applied to %s and %s", a.typeName(), b.typeName());
		if(op == MBO_PLUS && (a.getType() == MV_STRING || b.getType() == MV_STRING)) {
			out.setString(a.toString() + b.toString());
			return;
		}
		out.clear();
		return;
	}
	mohValueType_e ta = a.getType();
	mohValueType_e tb = b.getType();
	switch(op) {
	case MBO_PLUS:
		if(ta == MV_STRING || tb == MV_STRING) {
			out.setString(a.toString() + b.toString());
			return;
		}
		if(ta == MV_VECTOR && tb == MV_VECTOR) {
			const float *x = a.getVector();
			const float *y = b.getVector();
			out.setVector(x[0] + y[0], x[1] + y[1], x[2] + y[2]);
			return;
		}
		if(ta == MV_INT && tb == MV_INT) {
			out.setInt(a.toInt() + b.toInt());
			return;
		}
		out.setFloat(a.toFloat() + b.toFloat());
		return;
	case MBO_MINUS:
		if(ta == MV_VECTOR && tb == MV_VECTOR) {
			const float *x = a.getVector();
			const float *y = b.getVector();
			out.setVector(x[0] - y[0], x[1] - y[1], x[2] - y[2]);
			return;
		}
		if(ta == MV_INT && tb == MV_INT) {
			out.setInt(a.toInt() - b.toInt());
			return;
		}
		out.setFloat(a.toFloat() - b.toFloat());
		return;
	case MBO_MUL:
		if(ta == MV_VECTOR && tb == MV_VECTOR) {
			const float *x = a.getVector();
			const float *y = b.getVector();
			out.setFloat(x[0] * y[0] + x[1] * y[1] + x[2] * y[2]);
			return;
		}
		if(ta == MV_VECTOR || tb == MV_VECTOR) {
			const float *x = (ta == MV_VECTOR) ? a.getVector() : b.getVector();
			float s = (ta == MV_VECTOR) ? b.toFloat() : a.toFloat();
			out.setVector(x[0] * s, x[1] * s, x[2] * s);
			return;
		}
		if(ta == MV_INT && tb == MV_INT) {
			out.setInt(a.toInt() * b.toInt());
			return;
		}
		out.setFloat(a.toFloat() * b.toFloat());
		return;
	case MBO_DIV:
		if(ta == MV_VECTOR) {
			const float *x = a.getVector();
			float s = b.toFloat();
			if(s == 0.f) {
				MOHVM_Warn(t, "division by zero");
				out.clear();
				return;
			}
			out.setVector(x[0] / s, x[1] / s, x[2] / s);
			return;
		}
		if(ta == MV_INT && tb == MV_INT) {
			if(b.toInt() == 0) {
				MOHVM_Warn(t, "division by zero");
				out.clear();
				return;
			}
			out.setInt(a.toInt() / b.toInt());
			return;
		}
		if(b.toFloat() == 0.f) {
			MOHVM_Warn(t, "division by zero");
			out.clear();
			return;
		}
		out.setFloat(a.toFloat() / b.toFloat());
		return;
	case MBO_MOD:
		if(ta == MV_INT && tb == MV_INT) {
			if(b.toInt() == 0) {
				MOHVM_Warn(t, "modulo by zero");
				out.clear();
				return;
			}
			out.setInt(a.toInt() % b.toInt());
			return;
		}
		if(b.toFloat() == 0.f) {
			out.clear();
			return;
		}
		out.setFloat(fmodf(a.toFloat(), b.toFloat()));
		return;
	case MBO_LT:
		out.setInt(a.toFloat() < b.toFloat() ? 1 : 0);
		return;
	case MBO_GT:
		out.setInt(a.toFloat() > b.toFloat() ? 1 : 0);
		return;
	case MBO_LE:
		out.setInt(a.toFloat() <= b.toFloat() ? 1 : 0);
		return;
	case MBO_GE:
		out.setInt(a.toFloat() >= b.toFloat() ? 1 : 0);
		return;
	case MBO_BITAND:
		out.setInt(a.toInt() & b.toInt());
		return;
	case MBO_BITOR:
		out.setInt(a.toInt() | b.toInt());
		return;
	case MBO_BITXOR:
		out.setInt(a.toInt() ^ b.toInt());
		return;
	case MBO_SHL:
		out.setInt(a.toInt() << b.toInt());
		return;
	case MBO_SHR:
		out.setInt(a.toInt() >> b.toInt());
		return;
	}
	out.clear();
}

static std::string MOHVM_JoinArgs(const std::vector<mohValue_c> &args, size_t first, const char *separator) {
	std::string s;
	for(size_t i = first; i < args.size(); i++) {
		if(i != first && separator)
			s += separator;
		s += args[i].toString();
	}
	return s;
}

//
// thread creation commands: thread, waitthread, exec, waitexec
//
static void MOHVM_ThreadCommand(mohThread_c *t, const mohValue_c &self, const std::string &cmd, const std::vector<mohValue_c> &args, mohValue_c &result) {
	if(args.size() == 0) {
		MOHVM_Warn(t, "%s without label", cmd.c_str());
		return;
	}
	bool bExec = (cmd == "exec" || cmd == "waitexec");
	bool bWait = (cmd == "waitthread" || cmd == "waitexec");
	mohScriptFile_c *scr = t->script;
	std::string labelName;
	const mohValue_c &label = args[0];
	mohConstArray_c *ca = label.getConstArray();
	if(ca && ca->elements.size() >= 2) {
		scr = MOH_LoadScript(ca->elements[0].toString().c_str());
		labelName = ca->elements[1].toString();
	} else {
		std::string s = label.toString();
		size_t sep = s.find("::");
		if(sep != std::string::npos) {
			scr = MOH_LoadScript(s.substr(0, sep).c_str());
			labelName = s.substr(sep + 2);
		} else if(bExec) {
			scr = MOH_LoadScript(s.c_str());
		} else {
			labelName = s;
		}
	}
	if(scr == 0) {
		MOHVM_Warn(t, "%s: can't load script for '%s'", cmd.c_str(), label.toString().c_str());
		return;
	}
	int pos = 0;
	if(labelName.size()) {
		pos = scr->findLabel(labelName.c_str());
		if(pos < 0) {
			MOHVM_Warn(t, "%s: label '%s' not found in %s", cmd.c_str(), labelName.c_str(), scr->name.c_str());
			return;
		}
	}
	mohThread_c *child = MOHVM_StartThread(scr, pos, self, args.size() > 1 ? &args[1] : 0, (int)args.size() - 1, labelName.c_str());
	if(child->state == MTS_DONE) {
		result = child->returnValue;
		return;
	}
	if(bWait) {
		t->state = MTS_WAIT_THREAD;
		t->waitThreadId = child->id;
		child->parentWaiting = t->id;
	}
}

static void MOHVM_SetWaitTime(mohThread_c *t, float seconds) {
	if(seconds <= 0.f) {
		t->state = MTS_WAIT_FRAME;
		t->waitFrame = moh_frameNum;
		return;
	}
	t->state = MTS_WAIT_TIME;
	t->wakeTime = g_time + (int)(seconds * 1000.f + 0.5f);
}

static BaseEntity *MOHVM_Spawn(mohThread_c *t, const std::vector<mohValue_c> &args) {
	if(args.size() == 0) {
		MOHVM_Warn(t, "spawn without class name");
		return 0;
	}
	std::string className = args[0].toString();
	BaseEntity *e = G_SpawnClass(className.c_str());
	bool bPostSpawned = false;
	if(e == 0) {
		// TIKI model name (with or without "models/" and ".tik")
		std::string tries[4];
		tries[0] = className;
		tries[1] = className + ".tik";
		tries[2] = "models/" + className;
		tries[3] = "models/" + className + ".tik";
		for(int i = 0; i < 4; i++) {
			if(tries[i].find('.') != std::string::npos && g_vfs->FS_FileExists(tries[i].c_str())) {
				e = G_SpawnGeneric(tries[i].c_str());
				bPostSpawned = true;
				break;
			}
		}
	}
	if(e == 0) {
		// script_model, trigger_save etc.: a model entity without physics (the model can be set later)
		e = G_SpawnClass("ModelEntity");
		if(e == 0)
			return 0;
		ModelEntity *me = dynamic_cast<ModelEntity*>(e);
		if(me)
			me->setRigidBodyPhysicsEnabled(false);
		if(MOH_Verbose())
			g_core->Print("MoHScript: spawn: unknown class '%s', using %s\n", className.c_str(), e->getClassName());
	}
	for(size_t i = 1; i + 1 < args.size(); i += 2) {
		std::string key = args[i].toString();
		std::string value = args[i + 1].toString();
		if(!_stricmp(key.c_str(), "model"))
			value = MOH_FixModelPath(value);
		e->setKeyValue(key.c_str(), value.c_str());
	}
	if(bPostSpawned == false)
		e->postSpawn();
	return e;
}

// built-in commands that need no object; returns false if the command is unknown
static bool MOHVM_GlobalCommand(mohThread_c *t, const std::string &cmd, const std::vector<mohValue_c> &args, mohValue_c &result) {
	const char *c = cmd.c_str();
	if(!strcmp(c, "__pop"))
		return true;
	if(!strcmp(c, "println") || !strcmp(c, "dprintln") || !strcmp(c, "print") || !strcmp(c, "dprint")
		|| !strcmp(c, "conprintf")) {
		std::string s = MOHVM_JoinArgs(args, 0, 0);
		g_core->Print("%s%s", s.c_str(), (c[0] == 'p' && c[5] == 0) || (c[0] == 'd' && c[6] == 0) || c[0] == 'c' ? "" : "\n");
		return true;
	}
	if(!strcmp(c, "iprintln") || !strcmp(c, "iprintlnbold") || !strcmp(c, "iprintln_noloc")
		|| !strcmp(c, "iprintlnbold_noloc") || !strcmp(c, "centerprint") || !strcmp(c, "locprint")) {
		std::string s = MOHVM_JoinArgs(args, 0, 0);
		g_core->Print("^5[%s] %s\n", c, s.c_str());
		return true;
	}
	if(!strcmp(c, "wait")) {
		MOHVM_SetWaitTime(t, args.size() ? args[0].toFloat() : 0.f);
		return true;
	}
	if(!strcmp(c, "waitframe")) {
		MOHVM_SetWaitTime(t, 0.f);
		return true;
	}
	if(!strcmp(c, "thread") || !strcmp(c, "waitthread") || !strcmp(c, "exec") || !strcmp(c, "waitexec")) {
		MOHVM_ThreadCommand(t, t->self, cmd, args, result);
		return true;
	}
	if(!strcmp(c, "goto")) {
		std::string label = args.size() ? args[0].toString() : "";
		int pos = t->script->findLabel(label.c_str());
		if(pos < 0) {
			MOHVM_Warn(t, "goto: label '%s' not found", label.c_str());
		} else {
			t->pc = pos;
		}
		return true;
	}
	if(!strcmp(c, "end")) {
		MOHVM_FinishThread(t, args.size() ? args[0] : mohValue_c());
		return true;
	}
	if(!strcmp(c, "spawn")) {
		BaseEntity *e = MOHVM_Spawn(t, args);
		if(e)
			result.setEntity(e);
		return true;
	}
	if(!strcmp(c, "randomint")) {
		int n = args.size() ? args[0].toInt() : 0;
		result.setInt(n > 0 ? rand() % n : 0);
		return true;
	}
	if(!strcmp(c, "randomfloat")) {
		float f = args.size() ? args[0].toFloat() : 0.f;
		result.setFloat(f * (float)rand() / (float)RAND_MAX);
		return true;
	}
	if(!strcmp(c, "int")) {
		result.setInt(args.size() ? args[0].toInt() : 0);
		return true;
	}
	if(!strcmp(c, "float")) {
		result.setFloat(args.size() ? args[0].toFloat() : 0.f);
		return true;
	}
	if(!strcmp(c, "abs")) {
		if(args.size() && args[0].getType() == MV_INT)
			result.setInt(abs(args[0].toInt()));
		else
			result.setFloat(fabs(args.size() ? args[0].toFloat() : 0.f));
		return true;
	}
	if(!strcmp(c, "typeof")) {
		result.setString(args.size() ? args[0].typeName() : "NIL");
		return true;
	}
	if(!strcmp(c, "getcvar")) {
		char buf[256];
		buf[0] = 0;
		if(args.size())
			g_cvars->Cvar_VariableStringBuffer(args[0].toString().c_str(), buf, sizeof(buf));
		result.setString(buf);
		return true;
	}
	if(!strcmp(c, "setcvar")) {
		if(args.size() >= 2)
			g_cvars->Cvar_Set(args[0].toString().c_str(), args[1].toString().c_str());
		return true;
	}
	if(!strcmp(c, "loc_convert_string")) {
		result.setString(MOHVM_JoinArgs(args, 0, 0));
		return true;
	}
	if(!strcmp(c, "getboundkey1") || !strcmp(c, "getboundkey2")) {
		// key bindings live on the client; return the command name
		result.setString(args.size() ? args[0].toString() : "");
		return true;
	}
	if(!strcmp(c, "isalive")) {
		BaseEntity *e = args.size() ? args[0].getEntity() : 0;
		result.setInt((e && MOHVM_GetEntityHealth(e) > 0) ? 1 : 0);
		return true;
	}
	if(!strncmp(c, "vector_", 7)) {
		float a[3] = { 0, 0, 0 };
		float b[3] = { 0, 0, 0 };
		if(args.size() > 0)
			args[0].toVector(a);
		if(args.size() > 1)
			args[1].toVector(b);
		if(!strcmp(c, "vector_length")) {
			result.setFloat(sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]));
			return true;
		}
		if(!strcmp(c, "vector_normalize")) {
			float l = sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
			if(l > 0.f)
				result.setVector(a[0] / l, a[1] / l, a[2] / l);
			else
				result.setVector(0, 0, 0);
			return true;
		}
		if(!strcmp(c, "vector_add")) {
			result.setVector(a[0] + b[0], a[1] + b[1], a[2] + b[2]);
			return true;
		}
		if(!strcmp(c, "vector_subtract")) {
			result.setVector(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
			return true;
		}
		if(!strcmp(c, "vector_scale")) {
			float s = args.size() > 1 ? args[1].toFloat() : 1.f;
			result.setVector(a[0] * s, a[1] * s, a[2] * s);
			return true;
		}
		if(!strcmp(c, "vector_dot")) {
			result.setFloat(a[0] * b[0] + a[1] * b[1] + a[2] * b[2]);
			return true;
		}
		if(!strcmp(c, "vector_cross")) {
			result.setVector(a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]);
			return true;
		}
		if(!strcmp(c, "vector_within")) {
			float d[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
			float dist = args.size() > 2 ? args[2].toFloat() : 0.f;
			result.setInt((d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) <= dist * dist ? 1 : 0);
			return true;
		}
		if(!strcmp(c, "vector_x") || !strcmp(c, "vector_y") || !strcmp(c, "vector_z")) {
			result.setFloat(a[c[7] - 'x']);
			return true;
		}
	}
	return false;
}

// keys that BaseEntity::setKeyValue (or its subclasses) handle with a single plain value
static bool MOHVM_IsSafeKeyValueCommand(const char *cmd) {
	static const char *keys[] = {
		"target", "scale", "modelscale", "skin", "wait", "lip", "team", "color", "_color",
		"light", "light_radius", "radius", "noshadows", "speed", 0
	};
	for(int i = 0; keys[i]; i++) {
		if(!strcmp(cmd, keys[i]))
			return true;
	}
	return false;
}

static void MOHVM_WaitTill(mohThread_c *t, const mohValue_c &obj, const std::string &eventName) {
	std::string name = eventName;
	MOH_ToLower(name);
	if(obj.getType() == MV_LISTENER && obj.getListenerKind() == ML_LEVEL) {
		if(name == "prespawn" && moh_bPrespawned)
			return;
		if(name == "spawn" && moh_bSpawned)
			return;
	}
	BaseEntity *e = obj.getEntity();
	if(e) {
		if(name == "sounddone") {
			mohEntityVars_s *ev = MOHVM_GetEntityVars(e, true);
			if(ev->soundDoneTime > (int)g_time) {
				t->state = MTS_WAIT_TIME;
				t->wakeTime = ev->soundDoneTime;
			}
			return;
		}
		if(name == "movedone" || name == "move") {
			if(e->isMoverMoving()) {
				t->state = MTS_WAIT_MOVE;
				t->waitObject = obj;
			}
			return;
		}
	}
	t->state = MTS_WAIT_EVENT;
	t->waitObject = obj;
	t->waitEvent = name;
}

// commands on one entity; returns false if unknown
static bool MOHVM_EntityCommand(mohThread_c *t, const mohValue_c &obj, BaseEntity *e, const std::string &cmd, const std::vector<mohValue_c> &args, mohValue_c &result) {
	const char *c = cmd.c_str();
	if(!strcmp(c, "thread") || !strcmp(c, "waitthread") || !strcmp(c, "exec") || !strcmp(c, "waitexec")) {
		MOHVM_ThreadCommand(t, obj, cmd, args, result);
		return true;
	}
	if(!strcmp(c, "waittill")) {
		if(args.size())
			MOHVM_WaitTill(t, obj, args[0].toString());
		return true;
	}
	if(!strcmp(c, "waitmove")) {
		MOHVM_WaitTill(t, obj, "movedone");
		return true;
	}
	if(!strcmp(c, "hide")) {
		e->hideEntity();
		return true;
	}
	if(!strcmp(c, "show")) {
		e->showEntity();
		return true;
	}
	if(!strcmp(c, "notsolid")) {
		ModelEntity *me = dynamic_cast<ModelEntity*>(e);
		if(me && dynamic_cast<Player*>(e) == 0 && me->hasPhysicsObject()) {
			me->destroyPhysicsObject();
			MOHVM_GetEntityVars(e, true)->bMadeNotSolid = true;
		}
		return true;
	}
	if(!strcmp(c, "solid")) {
		ModelEntity *me = dynamic_cast<ModelEntity*>(e);
		mohEntityVars_s *ev = MOHVM_GetEntityVars(e, true);
		if(me && ev->bMadeNotSolid && me->hasPhysicsObject() == false) {
			me->initStaticBodyPhysics();
			ev->bMadeNotSolid = false;
		}
		return true;
	}
	if(!strcmp(c, "remove") || !strcmp(c, "delete") || !strcmp(c, "immediateremove")) {
		if(dynamic_cast<Player*>(e)) {
			MOHVM_Warn(t, "%s on a player ignored", c);
			return true;
		}
		e->hideEntity();
		e->removeAfterDelay(0);
		return true;
	}
	if(!strcmp(c, "playsound")) {
		if(args.size() == 0)
			return true;
		std::string alias = args[0].toString();
		const char *file = MOH_ResolveSound(alias.c_str());
		mohEntityVars_s *ev = MOHVM_GetEntityVars(e, true);
		if(file) {
			G_StartSound(file, e);
			ev->soundDoneTime = g_time + MOH_GetSoundDurationMs(file);
		} else {
			ev->soundDoneTime = g_time;
			if(MOH_Verbose() >= 2)
				MOHVM_Warn(t, "playsound: unknown sound '%s'", alias.c_str());
		}
		return true;
	}
	if(!strcmp(c, "stopsound")) {
		MOHVM_GetEntityVars(e, true)->soundDoneTime = g_time;
		return true;
	}
	if(!strcmp(c, "loopsound")) {
		if(args.size() == 0)
			return true;
		std::string alias = args[0].toString();
		const char *file = MOH_ResolveSound(alias.c_str());
		if(file) {
			e->setLoopSound(file);
		} else if(MOH_Verbose() >= 2) {
			MOHVM_Warn(t, "loopsound: unknown sound '%s'", alias.c_str());
		}
		return true;
	}
	if(!strcmp(c, "stoploopsound")) {
		e->setLoopSound(0);
		return true;
	}
	if(!strcmp(c, "lock") || !strcmp(c, "unlock")) {
		// Qio doors have no lock yet; remember the state for scripts
		MOHVM_GetEntityVars(e, true)->bLocked = (c[0] == 'l');
		return true;
	}
	if(!strcmp(c, "anim")) {
		ModelEntity *me = dynamic_cast<ModelEntity*>(e);
		if(me && args.size()) {
			str modelName = me->getRenderModelName();
			std::string anim = args[0].toString();
			if(modelName.hasExt("tik") && me->findAnimationIndex(anim.c_str()) >= 0)
				me->setAnimation(anim.c_str());
		}
		return true;
	}
	if(!strcmp(c, "model")) {
		if(args.size())
			e->setRenderModel(MOH_FixModelPath(args[0].toString()).c_str());
		return true;
	}
	if(!strcmp(c, "origin") || !strcmp(c, "angles") || !strcmp(c, "angle") || !strcmp(c, "targetname") || !strcmp(c, "health")) {
		if(args.size()) {
			mohValue_c v = args[0];
			if(args.size() >= 3 && (!strcmp(c, "origin") || !strcmp(c, "angles")))
				v.setVector(args[0].toFloat(), args[1].toFloat(), args[2].toFloat());
			MOHVM_SetEntityBuiltinField(t, e, cmd, v);
		}
		return true;
	}
	if(args.size() && MOHVM_IsSafeKeyValueCommand(c)) {
		std::string value = MOHVM_JoinArgs(args, 0, " ");
		e->setKeyValue(c, value.c_str());
		return true;
	}
	return false;
}

static void MOHVM_MethodCommand(mohThread_c *t, const mohValue_c &obj, const std::string &cmd, const std::vector<mohValue_c> &args, bool bExpr, mohValue_c &result) {
	switch(obj.getType()) {
	case MV_CONSTARRAY:
		{
			mohValue_c list = obj; // keep the list alive while commands run
			mohConstArray_c *a = list.getConstArray();
			bool bOnce = bExpr || cmd == "waittill" || cmd == "waitmove";
			for(size_t i = 0; i < a->elements.size(); i++) {
				MOHVM_MethodCommand(t, a->elements[i], cmd, args, bExpr, result);
				// stop if the command suspended or ended this thread (eg. "$list waitthread x")
				if(bOnce || t->state != MTS_READY)
					break;
			}
			return;
		}
	case MV_ENTITY:
		{
			BaseEntity *e = obj.getEntity();
			if(e == 0) {
				std::string what = "(NULL listener) " + cmd;
				int n = MOH_CountUnknown(what.c_str());
				if(MOH_Verbose() >= 2 || (n == 1 && MOH_Verbose() >= 1))
					MOHVM_Warn(t, "command '%s' applied to NULL listener", cmd.c_str());
				return;
			}
			if(!MOHVM_EntityCommand(t, obj, e, cmd, args, result)) {
				int n = MOH_CountUnknown(cmd.c_str());
				if(MOH_Verbose() >= 2 || (n == 1 && MOH_Verbose() >= 1)) {
					std::string a = MOHVM_JoinArgs(args, 0, " ");
					MOHVM_Warn(t, "unsupported entity command: %s %s %s", obj.toString().c_str(), cmd.c_str(), a.c_str());
				}
			}
			return;
		}
	case MV_LISTENER:
		if(cmd == "waittill") {
			if(args.size())
				MOHVM_WaitTill(t, obj, args[0].toString());
			return;
		}
		if(cmd == "thread" || cmd == "waitthread" || cmd == "exec" || cmd == "waitexec") {
			MOHVM_ThreadCommand(t, t->self, cmd, args, result);
			return;
		}
		{
			std::string what = obj.toString() + " " + cmd;
			int n = MOH_CountUnknown(what.c_str());
			if(MOH_Verbose() >= 2 || (n == 1 && MOH_Verbose() >= 1))
				MOHVM_Warn(t, "unsupported command: %s", what.c_str());
		}
		return;
	default:
		{
			std::string what = std::string("(") + obj.typeName() + ") " + cmd;
			int n = MOH_CountUnknown(what.c_str());
			if(MOH_Verbose() >= 2 || (n == 1 && MOH_Verbose() >= 1))
				MOHVM_Warn(t, "command '%s' applied to %s", cmd.c_str(), obj.typeName());
		}
		return;
	}
}

static void MOHVM_StoreParam(mohThread_c *t, int kind, const std::string &name) {
	mohValue_c v;
	if(t->argIndex < t->args.size())
		v = t->args[t->argIndex++];
	mohVarMap_t *vars = 0;
	switch(kind) {
	case ML_LOCAL:
		vars = &t->locals;
		break;
	case ML_LEVEL:
		vars = &moh_levelVars;
		break;
	case ML_GAME:
		vars = &moh_gameVars;
		break;
	case ML_PARM:
		vars = &moh_parmVars;
		break;
	case ML_GROUP:
		vars = &t->script->groupVars;
		break;
	}
	if(vars)
		(*vars)[name] = v;
}

static void MOHVM_Pop(mohThread_c *t, mohValue_c &out) {
	if(t->stack.size() == 0) {
		MOHVM_Warn(t, "stack underflow");
		out.clear();
		return;
	}
	out = t->stack.back();
	t->stack.pop_back();
}
static void MOHVM_PopArgs(mohThread_c *t, int count, std::vector<mohValue_c> &out) {
	out.clear();
	if(count > (int)t->stack.size()) {
		MOHVM_Warn(t, "stack underflow");
		count = (int)t->stack.size();
	}
	size_t first = t->stack.size() - count;
	for(size_t i = first; i < t->stack.size(); i++)
		out.push_back(t->stack[i]);
	t->stack.resize(first);
}

static void MOHVM_Execute(mohThread_c *t) {
	if(t->state != MTS_READY)
		return;
	moh_execDepth++;
	if(t->bPushOnResume) {
		t->stack.push_back(t->resumeValue);
		t->resumeValue.clear();
		t->bPushOnResume = false;
	}
	mohScriptFile_c *scr = t->script;
	const std::vector<int> &code = scr->code;
	int budget = MOH_MaxInstructions();
	std::vector<mohValue_c> args;
	mohValue_c a, b, result;
	while(t->state == MTS_READY) {
		if(budget-- <= 0) {
			t->budgetFrame = moh_frameNum;
			if(t->bBudgetWarned == false) {
				t->bBudgetWarned = true;
				MOHVM_Warn(t, "thread %i used %i instructions in one frame (possible infinite loop), continuing next frame", t->id, MOH_MaxInstructions());
			}
			break;
		}
		if(t->pc < 0 || t->pc >= (int)code.size()) {
			MOHVM_FinishThread(t, mohValue_c());
			break;
		}
		int op = code[t->pc++];
		switch(op) {
		case MOP_NOP:
			break;
		case MOP_PUSH_STR:
			a.setString(scr->strings[code[t->pc++]]);
			t->stack.push_back(a);
			break;
		case MOP_PUSH_INT:
			a.setInt(code[t->pc++]);
			t->stack.push_back(a);
			break;
		case MOP_PUSH_FLOAT:
			{
				int bits = code[t->pc++];
				float f;
				memcpy(&f, &bits, sizeof(f));
				a.setFloat(f);
				t->stack.push_back(a);
			}
			break;
		case MOP_PUSH_NIL:
			a.clear();
			t->stack.push_back(a);
			break;
		case MOP_PUSH_NULL:
			a.setNullEntity();
			t->stack.push_back(a);
			break;
		case MOP_PUSH_LISTENER:
			{
				int kind = code[t->pc++];
				if(kind == ML_SELF) {
					a = t->self;
				} else if(kind == ML_LOCAL) {
					a.setListener(ML_LOCAL, t->id);
				} else if(kind == ML_GROUP) {
					a.setListener(ML_GROUP, scr->index);
				} else if(kind == ML_OWNER) {
					a.clear();
				} else {
					a.setListener(kind, 0);
				}
				t->stack.push_back(a);
			}
			break;
		case MOP_TARGETNAME:
			MOHVM_Pop(t, a);
			MOHVM_LookupTargetName(a.toString(), result);
			t->stack.push_back(result);
			break;
		case MOP_FIELD:
			MOHVM_Pop(t, a);
			MOHVM_GetField(t, a, scr->strings[code[t->pc++]], result);
			t->stack.push_back(result);
			break;
		case MOP_SIZE:
			MOHVM_Pop(t, a);
			result.setInt(a.size());
			t->stack.push_back(result);
			break;
		case MOP_INDEX:
			MOHVM_Pop(t, b);
			MOHVM_Pop(t, a);
			MOHVM_Index(t, a, b, result);
			t->stack.push_back(result);
			break;
		case MOP_VECTOR:
			{
				mohValue_c z, y, x;
				MOHVM_Pop(t, z);
				MOHVM_Pop(t, y);
				MOHVM_Pop(t, x);
				result.setVector(x.toFloat(), y.toFloat(), z.toFloat());
				t->stack.push_back(result);
			}
			break;
		case MOP_BINOP:
			{
				int bop = code[t->pc++];
				MOHVM_Pop(t, b);
				MOHVM_Pop(t, a);
				MOHVM_BinaryOp(t, bop, a, b, result);
				t->stack.push_back(result);
			}
			break;
		case MOP_NOT:
			MOHVM_Pop(t, a);
			result.setInt(a.toBool() ? 0 : 1);
			t->stack.push_back(result);
			break;
		case MOP_NEG:
			MOHVM_Pop(t, a);
			if(a.getType() == MV_INT) {
				result.setInt(-a.toInt());
			} else if(a.getType() == MV_VECTOR) {
				const float *v = a.getVector();
				result.setVector(-v[0], -v[1], -v[2]);
			} else if(a.isNil()) {
				result.clear();
			} else {
				result.setFloat(-a.toFloat());
			}
			t->stack.push_back(result);
			break;
		case MOP_COMPL:
			MOHVM_Pop(t, a);
			result.setInt(~a.toInt());
			t->stack.push_back(result);
			break;
		case MOP_TOBOOL:
			MOHVM_Pop(t, a);
			result.setInt(a.toBool() ? 1 : 0);
			t->stack.push_back(result);
			break;
		case MOP_JUMP:
			t->pc = code[t->pc];
			break;
		case MOP_JUMP_FALSE:
			MOHVM_Pop(t, a);
			if(a.toBool())
				t->pc++;
			else
				t->pc = code[t->pc];
			break;
		case MOP_JUMP_TRUE:
			MOHVM_Pop(t, a);
			if(a.toBool())
				t->pc = code[t->pc];
			else
				t->pc++;
			break;
		case MOP_AND:
		case MOP_OR:
			{
				int target = code[t->pc++];
				MOHVM_Pop(t, a);
				bool bv = a.toBool();
				if(op == MOP_AND && !bv) {
					result.setInt(0);
					t->stack.push_back(result);
					t->pc = target;
				} else if(op == MOP_OR && bv) {
					result.setInt(1);
					t->stack.push_back(result);
					t->pc = target;
				}
			}
			break;
		case MOP_CMD:
		case MOP_CMD_EXPR:
			{
				const std::string &name = scr->strings[code[t->pc++]];
				int count = code[t->pc++];
				MOHVM_PopArgs(t, count, args);
				result.clear();
				if(!MOHVM_GlobalCommand(t, name, args, result)) {
					int n = MOH_CountUnknown(name.c_str());
					if(MOH_Verbose() >= 2 || (n == 1 && MOH_Verbose() >= 1)) {
						std::string s = MOHVM_JoinArgs(args, 0, " ");
						MOHVM_Warn(t, "unsupported command: %s %s", name.c_str(), s.c_str());
					}
				}
				if(op == MOP_CMD_EXPR) {
					if(t->state == MTS_READY) {
						t->stack.push_back(result);
					} else if(t->state != MTS_DONE) {
						t->bPushOnResume = true;
						t->resumeValue = result;
					}
				}
			}
			break;
		case MOP_METHOD:
		case MOP_METHOD_EXPR:
			{
				const std::string &name = scr->strings[code[t->pc++]];
				int count = code[t->pc++];
				mohValue_c obj;
				MOHVM_Pop(t, obj);
				MOHVM_PopArgs(t, count, args);
				result.clear();
				MOHVM_MethodCommand(t, obj, name, args, op == MOP_METHOD_EXPR, result);
				if(op == MOP_METHOD_EXPR) {
					if(t->state == MTS_READY) {
						t->stack.push_back(result);
					} else if(t->state != MTS_DONE) {
						t->bPushOnResume = true;
						t->resumeValue = result;
					}
				}
			}
			break;
		case MOP_ASSIGN:
			{
				const mohAssignPath_s &path = scr->paths[code[t->pc++]];
				int numIndexes = 0;
				for(size_t i = 0; i < path.bIndex.size(); i++) {
					if(path.bIndex[i])
						numIndexes++;
				}
				MOHVM_PopArgs(t, numIndexes, args);
				mohValue_c base, value;
				MOHVM_Pop(t, base);
				MOHVM_Pop(t, value);
				MOHVM_Assign(t, base, path, args, value);
			}
			break;
		case MOP_PARAM:
			{
				int kind = code[t->pc++];
				const std::string &name = scr->strings[code[t->pc++]];
				MOHVM_StoreParam(t, kind, name);
			}
			break;
		case MOP_CONSTARRAY:
			{
				int count = code[t->pc++];
				MOHVM_PopArgs(t, count, args);
				mohConstArray_c *ca = new mohConstArray_c;
				ca->elements = args;
				result.setConstArray(ca);
				t->stack.push_back(result);
			}
			break;
		case MOP_MAKEARRAY:
			{
				int count = code[t->pc++];
				MOHVM_PopArgs(t, count, args);
				mohArray_c *arr = new mohArray_c;
				for(size_t i = 0; i < args.size(); i++) {
					mohArrayKey_s key;
					key.bInt = true;
					key.i = (int)i + 1;
					arr->elements[key] = args[i];
				}
				result.setArray(arr);
				t->stack.push_back(result);
			}
			break;
		case MOP_SWITCH:
			{
				const mohSwitchTable_s &tab = scr->switches[code[t->pc++]];
				MOHVM_Pop(t, a);
				std::string key;
				if(a.getType() == MV_FLOAT && floor(a.toFloat()) == a.toFloat()) {
					char buf[32];
					sprintf(buf, "%i", a.toInt());
					key = buf;
				} else {
					key = a.toString();
				}
				MOH_ToLower(key);
				std::map<std::string, int>::const_iterator it = tab.cases.find(key);
				if(it != tab.cases.end())
					t->pc = it->second;
				else if(tab.defaultPos >= 0)
					t->pc = tab.defaultPos;
				else
					t->pc = tab.endPos;
			}
			break;
		case MOP_END:
			MOHVM_FinishThread(t, mohValue_c());
			break;
		case MOP_END_VALUE:
			MOHVM_Pop(t, a);
			MOHVM_FinishThread(t, a);
			break;
		default:
			MOHVM_Warn(t, "bad opcode %i", op);
			MOHVM_FinishThread(t, mohValue_c());
			break;
		}
	}
	moh_execDepth--;
}

static bool MOHVM_IsLevel(const mohValue_c &v) {
	return v.getType() == MV_LISTENER && v.getListenerKind() == ML_LEVEL;
}

// runs threads that are ready; returns the number of executed threads
static int MOHVM_RunReadyThreads() {
	int total = 0;
	for(int pass = 0; pass < 16; pass++) {
		std::vector<int> ids;
		for(std::map<int, mohThread_c*>::iterator it = moh_threads.begin(); it != moh_threads.end(); ++it)
			ids.push_back(it->first);
		int ran = 0;
		for(size_t i = 0; i < ids.size(); i++) {
			mohThread_c *t = MOHVM_FindThread(ids[i]);
			if(t == 0)
				continue;
			switch(t->state) {
			case MTS_WAIT_TIME:
				if((int)g_time >= t->wakeTime)
					t->state = MTS_READY;
				break;
			case MTS_WAIT_FRAME:
				if(t->waitFrame < moh_frameNum)
					t->state = MTS_READY;
				break;
			case MTS_WAIT_MOVE:
				{
					BaseEntity *e = t->waitObject.getEntity();
					if(e == 0 || e->isMoverMoving() == false) {
						t->state = MTS_READY;
						t->waitObject.clear();
					}
				}
				break;
			case MTS_WAIT_EVENT:
				if(t->waitObject.getType() == MV_ENTITY && t->waitObject.getEntity() == 0) {
					// waiting on an entity that was removed
					if(MOH_Verbose())
						g_core->Print("MoHScript: thread %i waited for '%s' on a removed entity, ending it\n", t->id, t->waitEvent.c_str());
					MOHVM_FinishThread(t, mohValue_c());
				}
				break;
			default:
				break;
			}
			if(t->state == MTS_READY && t->budgetFrame != moh_frameNum) {
				MOHVM_Execute(t);
				ran++;
			}
		}
		total += ran;
		if(ran == 0)
			break;
	}
	return total;
}

void MOHVM_RunFrame() {
	moh_frameNum++;
	MOHVM_RunReadyThreads();
	// free finished threads
	std::map<int, mohThread_c*>::iterator it = moh_threads.begin();
	while(it != moh_threads.end()) {
		if(it->second->state == MTS_DONE) {
			delete it->second;
			moh_threads.erase(it++);
		} else {
			++it;
		}
	}
	if((moh_frameNum % 100) == 0)
		MOHVM_CleanupEntityVars();
}

void MOHVM_LevelEvent(const char *eventName) {
	if(!_stricmp(eventName, "prespawn"))
		moh_bPrespawned = true;
	if(!_stricmp(eventName, "spawn"))
		moh_bSpawned = true;
	for(std::map<int, mohThread_c*>::iterator it = moh_threads.begin(); it != moh_threads.end(); ++it) {
		mohThread_c *t = it->second;
		if(t->state == MTS_WAIT_EVENT && MOHVM_IsLevel(t->waitObject) && !_stricmp(t->waitEvent.c_str(), eventName)) {
			t->state = MTS_READY;
			t->waitObject.clear();
		}
	}
}

void MOHVM_RunReady() {
	MOHVM_RunReadyThreads();
}

void MOHVM_SetEntityVar(BaseEntity *ent, const char *name, const mohValue_c &value) {
	std::string n = name;
	MOH_ToLower(n);
	// "$targetname" etc. set the entity property, like "self.targetname = ..." does
	if(MOHVM_SetEntityBuiltinField(0, ent, n, value))
		return;
	MOHVM_GetEntityVars(ent, true)->vars[n] = value;
}

mohThread_c *MOHVM_QueueThread(mohScriptFile_c *scr, int pos, const mohValue_c &self, const char *labelName) {
	mohThread_c *t = new mohThread_c;
	t->id = moh_nextThreadId++;
	t->script = scr;
	t->pc = pos;
	t->self = self;
	t->startLabel = labelName ? labelName : "";
	moh_threads[t->id] = t;
	if(MOH_Verbose()) {
		g_core->Print("MoHScript: thread %i queued at %s::%s\n", t->id, scr->name.c_str(), t->startLabel.c_str());
	}
	return t;
}

bool MOHVM_GetEntityVar(BaseEntity *ent, const char *name, mohValue_c &out) {
	mohEntityVars_s *ev = MOHVM_GetEntityVars(ent, false);
	if(ev == 0)
		return false;
	mohVarMap_t::iterator it = ev->vars.find(name);
	if(it == ev->vars.end())
		return false;
	out = it->second;
	return true;
}

void MOHVM_PrintThreads() {
	static const char *stateNames[] = { "ready", "wait time", "wait frame", "waitthread", "waittill", "waitmove", "done" };
	g_core->Print("MoHScript: %i threads (frame %i, time %i):\n", (int)moh_threads.size(), moh_frameNum, (int)g_time);
	for(std::map<int, mohThread_c*>::iterator it = moh_threads.begin(); it != moh_threads.end(); ++it) {
		mohThread_c *t = it->second;
		std::string extra;
		char buf[256];
		if(t->state == MTS_WAIT_TIME) {
			sprintf(buf, " (%i ms left)", t->wakeTime - (int)g_time);
			extra = buf;
		} else if(t->state == MTS_WAIT_EVENT) {
			extra = " " + t->waitObject.toString() + " " + t->waitEvent;
		} else if(t->state == MTS_WAIT_THREAD) {
			sprintf(buf, " (thread %i)", t->waitThreadId);
			extra = buf;
		}
		g_core->Print("  %4i %s::%s line %i self %s: %s%s\n", t->id, t->script->name.c_str(), t->startLabel.c_str(),
			t->script->getLine(t->pc > 0 ? t->pc - 1 : 0), t->self.toString().c_str(), stateNames[t->state], extra.c_str());
	}
}

void MOHVM_EntityEvent(BaseEntity *ent, const char *eventName) {
	for(std::map<int, mohThread_c*>::iterator it = moh_threads.begin(); it != moh_threads.end(); ++it) {
		mohThread_c *t = it->second;
		if(t->state == MTS_WAIT_EVENT && t->waitObject.getEntity() == ent && !_stricmp(t->waitEvent.c_str(), eventName)) {
			if(MOH_Verbose())
				g_core->Print("MoHScript: event '%s' on %s continues thread %i\n", eventName, t->waitObject.toString().c_str(), t->id);
			t->state = MTS_READY;
			t->waitObject.clear();
		}
	}
}

void MOHVM_Init() {
	moh_nextThreadId = 1;
	moh_bPrespawned = false;
	moh_bSpawned = false;
	moh_frameNum = 0;
	moh_execDepth = 0;
	moh_numWarnings = 0;
	moh_missingTargetNames.clear();
}

void MOHVM_PrintMissingTargetNames() {
	if(moh_missingTargetNames.size() == 0)
		return;
	g_core->Print("MoHScript: %i targetnames used by scripts do not exist:", (int)moh_missingTargetNames.size());
	int n = 0;
	for(std::map<std::string, int>::iterator it = moh_missingTargetNames.begin(); it != moh_missingTargetNames.end(); ++it) {
		g_core->Print(" $%s(%i)", it->first.c_str(), it->second);
		if(++n >= 40) {
			g_core->Print(" ...");
			break;
		}
	}
	g_core->Print("\n");
}

void MOHVM_Shutdown() {
	for(std::map<int, mohThread_c*>::iterator it = moh_threads.begin(); it != moh_threads.end(); ++it)
		delete it->second;
	moh_threads.clear();
	moh_levelVars.clear();
	moh_gameVars.clear();
	moh_parmVars.clear();
	for(std::map<BaseEntity*, mohEntityVars_s*>::iterator it = moh_entityVars.begin(); it != moh_entityVars.end(); ++it) {
		it->second->vars.clear();
		it->second->ref->release();
		delete it->second;
	}
	moh_entityVars.clear();
	moh_missingTargetNames.clear();
}
