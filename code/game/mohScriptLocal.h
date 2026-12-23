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
// mohScriptLocal.h - internals of the MoHAA "Morpheus" .scr interpreter
// (values, compiled scripts, threads). Public interface is in mohScript.h.
#ifndef __MOHSCRIPTLOCAL_H__
#define __MOHSCRIPTLOCAL_H__

#include <string>
#include <vector>
#include <map>
#include <shared/safePtr.h>

class BaseEntity;

//
// values
//
enum mohValueType_e {
	MV_NIL,
	MV_STRING,
	MV_INT,
	MV_FLOAT,
	MV_VECTOR,
	MV_ENTITY, // entity reference; NULL listener if the entity is gone (or "NULL")
	MV_LISTENER, // game / level / parm / local / group variable table
	MV_ARRAY, // associative array (shared, reference counted)
	MV_CONSTARRAY // 1-based list: targetname with many entities, a::b::c, makearray rows
};

// listener keywords; also used by MV_LISTENER values
enum mohListener_e {
	ML_GAME,
	ML_LEVEL,
	ML_LOCAL,
	ML_PARM,
	ML_SELF,
	ML_GROUP,
	ML_OWNER,
	ML_NUM
};

class mohRefCounted_c {
	int refCount;
public:
	mohRefCounted_c() {
		refCount = 0;
	}
	virtual ~mohRefCounted_c() {
	}
	void addRef() {
		refCount++;
	}
	void release() {
		refCount--;
		if(refCount <= 0)
			delete this;
	}
};

// one shared reference object per entity, nulled when the entity is deleted
class mohEntityRef_c : public mohRefCounted_c {
public:
	safePtr_c<BaseEntity> ptr;
};

class mohValue_c {
	mohValueType_e type;
	int intVal; // MV_INT, MV_LISTENER kind
	int extraVal; // MV_LISTENER: thread id (local) or script index (group)
	float vec[3]; // MV_FLOAT uses vec[0]
	std::string strVal;
	mohRefCounted_c *ref; // MV_ENTITY, MV_ARRAY, MV_CONSTARRAY

	void setRef(mohRefCounted_c *r);
public:
	mohValue_c();
	mohValue_c(const mohValue_c &other);
	~mohValue_c();
	mohValue_c &operator = (const mohValue_c &other);

	void clear();
	void setString(const char *s);
	void setString(const std::string &s);
	void setInt(int i);
	void setFloat(float f);
	void setVector(float x, float y, float z);
	void setVector(const float *v);
	void setEntity(BaseEntity *e);
	void setNullEntity();
	void setListener(int kind, int extra);
	void setArray(class mohArray_c *a);
	void setConstArray(class mohConstArray_c *a);

	mohValueType_e getType() const {
		return type;
	}
	bool isNil() const {
		return type == MV_NIL;
	}
	bool isNumeric() const {
		return type == MV_INT || type == MV_FLOAT;
	}
	int getListenerKind() const {
		return intVal;
	}
	int getListenerExtra() const {
		return extraVal;
	}
	const float *getVector() const {
		return vec;
	}
	// conversions
	std::string toString() const;
	int toInt() const;
	float toFloat() const;
	bool toBool() const;
	bool toVector(float *out) const;
	BaseEntity *getEntity() const; // MV_ENTITY only
	class mohArray_c *getArray() const; // MV_ARRAY only
	class mohConstArray_c *getConstArray() const; // MV_CONSTARRAY only
	// number of elements (-1 for NIL)
	int size() const;
	const char *typeName() const;
	bool equals(const mohValue_c &other) const;
};

// associative array key: integers and strings (numeric strings become integers)
struct mohArrayKey_s {
	bool bInt;
	int i;
	std::string s;

	bool operator < (const mohArrayKey_s &o) const {
		if(bInt != o.bInt)
			return bInt;
		if(bInt)
			return i < o.i;
		return s < o.s;
	}
};
bool MOH_MakeArrayKey(const mohValue_c &v, mohArrayKey_s &out);

class mohArray_c : public mohRefCounted_c {
public:
	std::map<mohArrayKey_s, mohValue_c> elements;
};
class mohConstArray_c : public mohRefCounted_c {
public:
	std::vector<mohValue_c> elements; // index 1 is elements[0]
};

typedef std::map<std::string, mohValue_c> mohVarMap_t;

//
// compiled script
//
enum mohOpcode_e {
	MOP_NOP,
	MOP_PUSH_STR, // string index
	MOP_PUSH_INT, // value
	MOP_PUSH_FLOAT, // float bits
	MOP_PUSH_NIL,
	MOP_PUSH_NULL,
	MOP_PUSH_LISTENER, // mohListener_e
	MOP_TARGETNAME, // pop name, push entity / const array / NULL
	MOP_FIELD, // field name index; pop object, push value
	MOP_SIZE,
	MOP_INDEX, // pop index, pop object, push element
	MOP_VECTOR, // pop z, y, x
	MOP_BINOP, // mohBinOp_e
	MOP_NOT,
	MOP_NEG,
	MOP_COMPL,
	MOP_TOBOOL,
	MOP_JUMP, // target
	MOP_JUMP_FALSE, // target (pops)
	MOP_JUMP_TRUE, // target (pops)
	MOP_AND, // target: pop, if false push 0 and jump
	MOP_OR, // target: pop, if true push 1 and jump
	MOP_CMD, // name index, arg count
	MOP_CMD_EXPR, // name index, arg count; pushes result
	MOP_METHOD, // name index, arg count; object on top of args
	MOP_METHOD_EXPR, // name index, arg count; pushes result
	MOP_ASSIGN, // path index; stack: value, base, index values...
	MOP_PARAM, // listener kind, name index; stores next thread argument
	MOP_CONSTARRAY, // element count
	MOP_MAKEARRAY, // row count
	MOP_SWITCH, // switch table index; pops value
	MOP_END, // end thread
	MOP_END_VALUE // end thread with return value (pops)
};

enum mohBinOp_e {
	MBO_PLUS,
	MBO_MINUS,
	MBO_MUL,
	MBO_DIV,
	MBO_MOD,
	MBO_EQ,
	MBO_NE,
	MBO_LT,
	MBO_GT,
	MBO_LE,
	MBO_GE,
	MBO_BITAND,
	MBO_BITOR,
	MBO_BITXOR,
	MBO_SHL,
	MBO_SHR
};

// lvalue path of an assignment: base object, then fields (names) or indexes ("" with bIndex)
struct mohAssignPath_s {
	std::vector<std::string> names;
	std::vector<bool> bIndex;
};

struct mohSwitchTable_s {
	std::map<std::string, int> cases; // lowercased case value -> code position
	int defaultPos;
	int endPos;

	mohSwitchTable_s() {
		defaultPos = -1;
		endPos = -1;
	}
};

class mohScriptFile_c {
public:
	std::string name; // lowercase path, eg. "maps/training.scr"
	int index;
	std::vector<int> code;
	std::vector<int> lines; // source line of each code word
	std::vector<std::string> strings;
	std::map<std::string, int> labels; // lowercase label -> code position
	std::vector<mohAssignPath_s> paths;
	std::vector<mohSwitchTable_s> switches;
	mohVarMap_t groupVars;

	mohScriptFile_c() {
		index = 0;
	}
	int addString(const std::string &s);
	int findLabel(const char *labelName) const; // -1 if not found
	int getLine(int pc) const {
		if(pc < 0 || pc >= (int)lines.size())
			return 0;
		return lines[pc];
	}
};

// mohScriptParser.cpp
// compiles script text; returns false on error (message in err)
bool MOH_CompileScript(mohScriptFile_c *out, const char *text, std::string &err);

//
// threads
//
enum mohThreadState_e {
	MTS_READY,
	MTS_WAIT_TIME,
	MTS_WAIT_FRAME,
	MTS_WAIT_THREAD,
	MTS_WAIT_EVENT,
	MTS_WAIT_MOVE,
	MTS_DONE
};

class mohThread_c {
public:
	int id;
	mohScriptFile_c *script;
	int pc;
	std::vector<mohValue_c> stack;
	mohVarMap_t locals;
	mohValue_c self;
	std::vector<mohValue_c> args; // thread parameters, stored by label parameters
	unsigned int argIndex;
	mohThreadState_e state;
	int wakeTime;
	int waitFrame;
	int waitThreadId; // MTS_WAIT_THREAD
	int parentWaiting; // thread in "waitthread" on this one
	bool bPushOnResume; // resumed command was an expression; push resumeValue
	mohValue_c resumeValue;
	mohValue_c returnValue;
	std::string waitEvent; // MTS_WAIT_EVENT
	mohValue_c waitObject; // MTS_WAIT_EVENT / MTS_WAIT_MOVE
	int budgetFrame; // frame in which the instruction budget ran out
	bool bBudgetWarned;
	std::string startLabel;

	mohThread_c() {
		id = 0;
		script = 0;
		pc = 0;
		argIndex = 0;
		state = MTS_READY;
		wakeTime = 0;
		waitFrame = 0;
		waitThreadId = 0;
		parentWaiting = 0;
		bPushOnResume = false;
		budgetFrame = -1;
		bBudgetWarned = false;
	}
};

// mohScript.cpp
mohScriptFile_c *MOH_LoadScript(const char *fileName); // cached; 0 on error
mohScriptFile_c *MOH_GetScriptByIndex(int index);
// counts an unsupported command; returns how many times it was used
int MOH_CountUnknown(const char *what);
// g_scr_verbose: 1 = threads, events, first use of unsupported commands; 2 = every unsupported call
int MOH_Verbose();
int MOH_MaxInstructions();
// sound alias -> file name (0 if unknown)
const char *MOH_ResolveSound(const char *aliasOrFile);
// length of a .wav file in milliseconds (0 if unknown)
int MOH_GetSoundDurationMs(const char *fileName);
void MOH_ToLower(std::string &s);

// mohScriptVM.cpp
void MOHVM_Init();
void MOHVM_Shutdown();
mohThread_c *MOHVM_StartThread(mohScriptFile_c *scr, int pos, const mohValue_c &self, const mohValue_c *args, int numArgs, const char *labelName);
void MOHVM_RunFrame();
// runs threads that are ready now (without starting a new frame)
void MOHVM_RunReady();
// these only mark waiting threads ready
void MOHVM_LevelEvent(const char *eventName);
void MOHVM_EntityEvent(BaseEntity *ent, const char *eventName);
int MOHVM_GetNumThreads();
void MOHVM_SetEntityVar(BaseEntity *ent, const char *name, const mohValue_c &value);
bool MOHVM_GetEntityVar(BaseEntity *ent, const char *name, mohValue_c &out);
// creates a thread that first runs on the next scheduler pass
mohThread_c *MOHVM_QueueThread(mohScriptFile_c *scr, int pos, const mohValue_c &self, const char *labelName);
void MOHVM_PrintThreads();
void MOHVM_PrintMissingTargetNames();

#endif // __MOHSCRIPTLOCAL_H__
