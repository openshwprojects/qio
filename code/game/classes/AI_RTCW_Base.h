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
// AI_RTCW_Base.h - base class of Return To Castle Wolfenstein characters (ai_soldier, ai_loper, ...)
// Behaviour is written from scratch for Qio (basic stage): RTCW-like alertness states, sight,
// AAS chase, melee or ranged attack, pain and death. Per character numbers are set by subclasses.
#ifndef __AI_RTCW_BASE_H__
#define __AI_RTCW_BASE_H__

#include "Actor.h"
#include <shared/array.h>

enum aiRTCWState_e {
	AIRTCW_RELAXED,	// didn't notice enemy yet
	AIRTCW_QUERY,	// noticed enemy, waiting reaction time
	AIRTCW_COMBAT,	// chasing and attacking enemy
	AIRTCW_ALERT,	// lost enemy, looking around
	AIRTCW_DEAD,
};
enum aiRTCWTeam_e {
	AIRTCW_TEAM_AXIS,
	AIRTCW_TEAM_ALLIES,		// player team
	AIRTCW_TEAM_MONSTER,
	AIRTCW_TEAM_NEUTRAL,
};
enum aiRTCWAnim_e {
	AIRTCW_ANIM_RELAXED_IDLE,
	AIRTCW_ANIM_ALERT_IDLE,
	AIRTCW_ANIM_WALK,
	AIRTCW_ANIM_RUN,
	AIRTCW_ANIM_ATTACK,
	AIRTCW_ANIM_PAIN,
	AIRTCW_ANIM_DEATH,
	AIRTCW_NUM_ANIMS
};
// per character numbers (like RTCW character table)
struct aiRTCWCharacter_s {
	float runSpeed;			// units per second
	float walkSpeed;
	float fov;				// full field of view in degrees
	float yawSpeed;			// degrees per second
	float aimAccuracy;		// 0..1
	float reactionTime;		// seconds between noticing enemy and attacking
	int health;
	float detectionRadius;	// relaxed AI notices enemies behind its back inside this radius
	int team;
	bool bBigAAS;			// uses <map>_b1.aas (lopers, bosses)
	float capsuleHeight;	// cylinder part of collision capsule
	float capsuleRadius;
	// attack
	bool bMelee;
	float attackRange;		// melee reach or max fire distance
	int attackDamage;		// per melee hit or per bullet
	int attackDelay;		// msec between bullets or melee attacks
	int burstMin, burstMax;	// bullets per burst
	int burstPauseMin, burstPauseMax; // msec between bursts
	const char *tracerMaterial;
	// played when firing a bullet / starting a melee attack
	const char *fireSound;
	const char *meleeSound;

	void setSoldierDefaults();
	void setMelee(float range, int damage, int delay) {
		bMelee = true;
		attackRange = range;
		attackDamage = damage;
		attackDelay = delay;
	}
	void setRanged(float range, int damage, int delay, int newBurstMin, int newBurstMax, int pauseMin, int pauseMax) {
		bMelee = false;
		attackRange = range;
		attackDamage = damage;
		attackDelay = delay;
		burstMin = newBurstMin;
		burstMax = newBurstMax;
		burstPauseMin = pauseMin;
		burstPauseMax = pauseMax;
	}
};

class AI_RTCW_Base : public Actor {
	str skin;
	str aiName;
	str defaultSkin;
	bool bHealthSet;
	bool bWaitingForTriggerSpawn;
	// wolfAnim.cfg of current model and anims available for every role
	const class wolfAnimCfg_c *animCfg;
	arraySTD_c<str> anims[AIRTCW_NUM_ANIMS];
	str actionAnim;
	str deathAnim;

	aiRTCWState_e aiState;
	u32 stateTime;
	u32 lastEnemySightTime;
	vec3_c lastEnemyPos;
	// pain and melee attacks stop movement until this time
	u32 actionEndTime;
	u32 meleeHitTime;
	bool bMeleeHitPending;
	u32 nextAttackTime;
	u32 firingAnimEndTime;
	int burstLeft;
	u32 lastPainTime;
	float idealYaw;
	// AAS path
	arraySTD_c<vec3_c> path;
	u32 pathIndex;
	u32 nextPathTime;
	vec3_c pathGoal;
	// movement started by .ai script (runtomarker, walktomarker)
	bool bScriptMove;
	bool bScriptMoveRun;
	vec3_c scriptMoveGoal;
	bool bEnemySightEventDone;
	// blocked movement detection (opens doors in the way)
	vec3_c lastMovePos;
	u32 lastMoveProgressTime;
	void checkBlockedByDoor(const vec3_c &moveDir);
	// .ai script "nosight <msec>"
	u32 noSightUntil;
	// .ai script "noattack <msec>"
	u32 noAttackUntil;
	// .ai script "takeweapon all" leaves ranged characters without weapon
	bool bHasWeapon;
	// .ai script "playanim" and "fireattarget" block the script until this time
	int scriptBusyUntil;
	bool bScriptAnim;
	u32 scriptFireUntil;
	vec3_c scriptFireTarget;
	// .ai script "wait <msec> <target>"
	str scriptLookTarget;
	u32 scriptLookUntil;
	// going to look at a noise or a place of fight
	bool bInspecting;
	vec3_c inspectPos;
	u32 nextSoundEventTime;
	float hearingScale;
	float hearingScaleNotVisible;
	float sightRange;

	void resolveAnimations();
	const char *getAnim(aiRTCWAnim_e role) const;
	const char *getRandomAnim(aiRTCWAnim_e role) const;
	int getAnimTimeMs(const char *animName) const;
	void setState(aiRTCWState_e newState, bool bScriptEvent = true);
	void startInspecting(const vec3_c &pos);
	void onFriendlyCombat(AI_RTCW_Base *other);
	void fireBullet(const vec3_c &target);
	class Player *findTarget() const;
	bool isEnemyStillPlayer() const;
	bool canSeeTarget(class Player *target) const;
	void think(vec3_c &outMoveDir, float &outSpeed);
	void combatThink(vec3_c &outMoveDir, float &outSpeed);
	void followPathTo(const vec3_c &goal, vec3_c &outMoveDir);
	void faceTowards(const vec3_c &pos);
	float getYawErrorTo(const vec3_c &pos) const;
	void turnTowardsIdealYaw();
	void startAction(const char *animName, int maxTimeMs);
	void startMeleeAttack();
	void fireAtEnemy();
	vec3_c getMuzzlePos() const;
	void updateAnimation(bool bMoving, float speed);
	void spawnNow();
protected:
	aiRTCWCharacter_s ch;

	void setDefaultSkin(const char *s) {
		defaultSkin = s;
	}
	// called after the render model and wolfAnim.cfg are set
	virtual void onModelSet() { }
public:
	AI_RTCW_Base();

	DECLARE_CLASS( AI_RTCW_Base );

	virtual void postSpawn();
	virtual void runFrame();
	virtual void setKeyValue(const char *key, const char *value);
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator);
	virtual void damage(int damage);
	virtual void onBulletHit(const vec3_c &hitPosWorld, const vec3_c &dirWorld, int damage);
	virtual void onDeath();

	void setSkin(const char *skinName);
	// RTCW "aiInactive" (target_kill): hidden, no collision, no thinking
	void deactivate();

	// RTCW .ai scripts
	virtual const char *getWolfScriptName() const {
		return aiName;
	}
	virtual bool executeWolfScriptCommand(const char *cmd, const char *args);
	virtual bool isWolfScriptMoveInProgress() const;
	virtual void wolfScriptLookAt(const char *targetName, int msec);
	virtual void takeWolfScriptMove(struct wsMoveState_s &out);
	virtual void restoreWolfScriptMove(const struct wsMoveState_s &in);

	// player weapon was fired / bullet hit something (called for every living character)
	void onWeaponSound(const vec3_c &pos);
	void onBulletImpact(const vec3_c &pos);

	aiRTCWState_e getAIState() const {
		return aiState;
	}
	const char *getAIName() const {
		return aiName;
	}
};

#endif // __AI_RTCW_BASE_H__
