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
// AI_RTCW_Base.cpp
#include "AI_RTCW_Base.h"
#include "Player.h"
#include "Triggers.h"
#include "../g_local.h"
#include "../g_aas.h"
#include <api/serverAPI.h>
#include <api/vfsAPI.h>
#include <api/coreAPI.h>
#include <api/physCharacterControllerAPI.h>
#include <shared/wolfAnimCfg.h>
#include <shared/autoCvar.h>
#include <shared/trace.h>
#include <api/physAPI.h>
#include <shared/autoCmd.h>
#include <api/sndAPI.h>

DEFINE_CLASS(AI_RTCW_Base, "Actor");

// disables thinking of all RTCW AI
static aCvar_c g_ai_rtcw_disable("g_ai_rtcw_disable","0");
// AI doesn't notice players (like Quake3 notarget)
static aCvar_c g_ai_rtcw_noTarget("g_ai_rtcw_noTarget","0");
// prints state changes, attacks and paths
static aCvar_c g_ai_rtcw_debug("g_ai_rtcw_debug","0");
// max distance at which AI can see enemies
static aCvar_c g_ai_rtcw_sightRange("g_ai_rtcw_sightRange","2048");

static const char *g_aiStateNames[] = {
	"RELAXED", "QUERY", "COMBAT", "ALERT", "DEAD"
};

// default candidate animation names for every role; the first ones that exist in the model's
// wolfAnim.cfg are used (soldiers, zombies, warriors, lopers and bosses use different names)
static const char *g_aiAnims_relaxedIdle[] = { "relaxed_idle_1h_1", "relaxed_idle_2h_1", "relaxed_idle_no", "relaxed_idle_1", "relaxed_idle", "idle", "idle_1", "alert_idle", "legs_idle", "alert_idle_1h", 0 };
static const char *g_aiAnims_alertIdle[] = { "alert_idle_1h", "alert_idle_2h", "alert_idle", "combat_idle_1", "combat_idle", "idle", "idle_1", "legs_idle", "alert_idle_no", 0 };
static const char *g_aiAnims_walk[] = { "alert_walk_1h", "alert_walk_2h", "alert_walk", "walk_1", "walk", "legs_walk", "combat_walk_1", "relaxed_walk_no", 0 };
static const char *g_aiAnims_run[] = { "alert_run_1h", "alert_run_2h", "alert_run_no", "combat_walk_run_1", "run", "run_1", "legs_run", "alert_walk_1h", 0 };
static const char *g_aiAnims_rangedAttack[] = { "firing_machinegun", "firing_venom", "combat_firing_1", "firing_pistolA_1", "firing_rifle", "firing", 0 };
static const char *g_aiAnims_meleeAttack[] = { "attack1", "attack2", "attack3", "attack4", "torso_attack", "torso_attack2", "torso_attack3", "torso_attack4", "firing_knifeA", 0 };
static const char *g_aiAnims_pain[] = { "pain_chest", "pain_gut", "pain_head", "pain_shoulderR", "pain_shoulderL", "pain1", "pain2", "pain3", "pain4", "both_pain1", "pain_daze", 0 };
static const char *g_aiAnims_death[] = { "death_machinegun_1", "death_machinegun_2", "death_gut", "death_1", "death_2", "death_3", "both_death1", "both_death2", "death", 0 };

// wolfAnim.cfg files are shared by all characters using the same model
struct aiAnimCfgCache_s {
	str fileName;
	wolfAnimCfg_c *cfg;
};
static arraySTD_c<aiAnimCfgCache_s> g_aiAnimCfgs;

static const wolfAnimCfg_c *AI_RTCW_RegisterAnimCfg(const char *fileName) {
	for(u32 i = 0; i < g_aiAnimCfgs.size(); i++) {
		if(!stricmp(g_aiAnimCfgs[i].fileName,fileName))
			return g_aiAnimCfgs[i].cfg;
	}
	aiAnimCfgCache_s n;
	n.fileName = fileName;
	n.cfg = new wolfAnimCfg_c;
	if(n.cfg->parse(fileName)) {
		delete n.cfg;
		n.cfg = 0;
	}
	g_aiAnimCfgs.push_back(n);
	return n.cfg;
}
static float AI_AngleNormalize180(float a) {
	while(a > 180.f)
		a -= 360.f;
	while(a < -180.f)
		a += 360.f;
	return a;
}
static int AI_RandomInt(int min, int max) {
	if(max <= min)
		return min;
	return min + rand() % (max - min + 1);
}

void aiRTCWCharacter_s::setSoldierDefaults() {
	runSpeed = 220.f;
	walkSpeed = 90.f;
	fov = 90.f;
	yawSpeed = 200.f;
	aimAccuracy = 0.5f;
	reactionTime = 0.5f;
	health = 100;
	detectionRadius = 512.f;
	team = AIRTCW_TEAM_AXIS;
	bBigAAS = false;
	// RTCW player sized box is 36x36x72 (-24..48 z)
	capsuleHeight = 36.f;
	capsuleRadius = 16.f;
	// MP40
	setRanged(1024.f,6,100,3,6,600,1400);
	tracerMaterial = 0;
	fireSound = "sound/weapons/mp40/mp40f1.wav";
	meleeSound = 0;
}

AI_RTCW_Base::AI_RTCW_Base() {
	ch.setSoldierDefaults();
	// RTCW entity origin is 24 units above the feet (bounding box mins z is -24), .mds models are made that way
	characterOriginHeight = 24.f;
	health = ch.health;
	bTakeDamage = true;
	bHealthSet = false;
	bWaitingForTriggerSpawn = false;
	animCfg = 0;
	aiState = AIRTCW_RELAXED;
	stateTime = 0;
	lastEnemySightTime = 0;
	actionEndTime = 0;
	meleeHitTime = 0;
	bMeleeHitPending = false;
	nextAttackTime = 0;
	firingAnimEndTime = 0;
	burstLeft = 0;
	lastPainTime = 0;
	idealYaw = 0.f;
	pathIndex = 0;
	nextPathTime = 0;
	bScriptMove = false;
	bScriptMoveRun = true;
	bEnemySightEventDone = false;
	noSightUntil = 0;
	noAttackUntil = 0;
	bHasWeapon = true;
	scriptBusyUntil = 0;
	bScriptAnim = false;
	scriptFireUntil = 0;
	scriptLookUntil = 0;
	bInspecting = false;
	nextSoundEventTime = 0;
	hearingScale = 1.f;
	hearingScaleNotVisible = 1.f;
	sightRange = 0.f;
	lastMoveProgressTime = 0;
	defaultSkin = "infantryss/default";
}
void AI_RTCW_Base::setSkin(const char *skinName) {
	this->skin = skinName;

	// "skin" "infantryss/assault1"
	// modelName / skinName
	str modelName = skinName;
	modelName.stripAfterFirst('/');
	str modelDir = "models/players/";
	modelDir.append(modelName);
	modelDir.append("/");
	str modelPath = modelDir;
	modelPath.append("body.mds");
	if(g_vfs && g_vfs->FS_FileExists(modelPath) == false && stricmp(skinName,defaultSkin)) {
		g_core->RedWarning("AI_RTCW_Base::setSkin: %s does not exist, using default skin %s\n",modelPath.c_str(),defaultSkin.c_str());
		setSkin(defaultSkin);
		return;
	}
	str headPath = modelDir;
	headPath.append("head.mdc");
	if(g_vfs && !g_vfs->FS_FileExists(headPath)) {
		str altHead = modelDir;
		altHead.append("head.md3");
		if(g_vfs->FS_FileExists(altHead)) {
			headPath = altHead;
		} else {
			altHead = modelDir;
			altHead.append("head2.mdc");
			if(g_vfs->FS_FileExists(altHead)) {
				headPath = altHead;
			}
		}
	}
	setRenderModel(modelPath);
	setRenderModelAttachment(0,"tag_head",headPath);
	const char *skinPart = strchr(skinName,'/');
	if(skinPart) {
		skinPart++; // skip /
		setRenderModelSkin(skinPart);
	} else {
		setRenderModelSkin("default");
	}
	// animations names are in wolfAnim.cfg next to the model
	str cfgPath = modelDir;
	cfgPath.append("wolfanim.cfg");
	animCfg = AI_RTCW_RegisterAnimCfg(cfgPath);
	resolveAnimations();
	setAnimation(getAnim(AIRTCW_ANIM_RELAXED_IDLE));
	onModelSet();
}
void AI_RTCW_Base::resolveAnimations() {
	const char **lists[AIRTCW_NUM_ANIMS] = {
		g_aiAnims_relaxedIdle,
		g_aiAnims_alertIdle,
		g_aiAnims_walk,
		g_aiAnims_run,
		ch.bMelee ? g_aiAnims_meleeAttack : g_aiAnims_rangedAttack,
		g_aiAnims_pain,
		g_aiAnims_death,
	};
	for(u32 i = 0; i < AIRTCW_NUM_ANIMS; i++) {
		anims[i].clear();
		if(animCfg == 0)
			continue;
		for(const char **n = lists[i]; *n; n++) {
			const wolfAnimDef_s *a = animCfg->findAnim(*n);
			if(a == 0 || a->numFrames == 0 || a->FPS <= 0.f)
				continue;
			anims[i].push_back(*n);
		}
	}
}
const char *AI_RTCW_Base::getAnim(aiRTCWAnim_e role) const {
	if(anims[role].size())
		return anims[role][0];
	// fall back to idle
	if(role != AIRTCW_ANIM_ALERT_IDLE && anims[AIRTCW_ANIM_ALERT_IDLE].size())
		return anims[AIRTCW_ANIM_ALERT_IDLE][0];
	if(anims[AIRTCW_ANIM_RELAXED_IDLE].size())
		return anims[AIRTCW_ANIM_RELAXED_IDLE][0];
	return "alert_idle_1h";
}
const char *AI_RTCW_Base::getRandomAnim(aiRTCWAnim_e role) const {
	if(anims[role].size() == 0)
		return 0;
	return anims[role][rand() % anims[role].size()];
}
int AI_RTCW_Base::getAnimTimeMs(const char *animName) const {
	if(animCfg == 0 || animName == 0)
		return 0;
	const wolfAnimDef_s *a = animCfg->findAnim(animName);
	if(a == 0 || a->FPS <= 0.f)
		return 0;
	return int(1000.f * float(a->numFrames) / a->FPS);
}
void AI_RTCW_Base::setKeyValue(const char *key, const char *value) {
	if(!stricmp(key,"skin")) {
		// "skin" "infantryss/assault1"
		// modelName / skinName
		this->setSkin(value);
	} else if(!stricmp(key,"ainame")) {
		aiName = value;
	} else if(!stricmp(key,"aiteam")) {
		// RTCW: 0 axis, 1 allies, 2 monster, 3 neutral...
		ch.team = atoi(value);
	} else if(!stricmp(key,"health")) {
		health = atoi(value);
		bHealthSet = true;
	} else if(!stricmp(key,"head") || !stricmp(key,"weapon") || !stricmp(key,"accum") || !stricmp(key,"wait")) {
		// TODO: custom heads, weapon overrides
	} else {
		Actor::setKeyValue(key,value);
	}
}
void AI_RTCW_Base::postSpawn() {
	if(skin.length() == 0) {
		setSkin(defaultSkin);
	}
	if(bHealthSet == false) {
		health = ch.health;
	}
	setColModel(va("_c%f_%f",ch.capsuleHeight,ch.capsuleRadius));
	idealYaw = getAngles().y;
	// RTCW spawnflag 1 (TRIGGERSPAWN): hidden until a script or trigger spawns it
	if(spawnFlags & 1) {
		bWaitingForTriggerSpawn = true;
		bTakeDamage = false;
		hideEntity();
		return;
	}
	Actor::postSpawn();
	G_WolfScript_ApplyAIAttributes(this,aiName);
	// other map entities (markers) might be not spawned yet, run it on the first frame
	G_WolfScript_StartAIEvent(this,aiName,"spawn",0,false);
}
void AI_RTCW_Base::spawnNow() {
	if(bWaitingForTriggerSpawn == false)
		return;
	bWaitingForTriggerSpawn = false;
	bTakeDamage = true;
	showEntity();
	Actor::postSpawn();
	G_WolfScript_ApplyAIAttributes(this,aiName);
	G_WolfScript_StartAIEvent(this,aiName,"spawn");
	if(g_ai_rtcw_debug.getInt()) {
		g_core->Print("AI_RTCW_Base::spawnNow: %s (%s) spawned\n",getClassName(),aiName.c_str());
	}
}
void AI_RTCW_Base::deactivate() {
	if(g_ai_rtcw_debug.getInt()) {
		g_core->Print("AI_RTCW_Base::deactivate: %s (%s)\n",getClassName(),aiName.c_str());
	}
	disableCharacterController();
	hideEntity();
	bTakeDamage = false;
	bScriptMove = false;
	enemy = 0;
	aiState = AIRTCW_DEAD;
	deathAnim = getAnim(AIRTCW_ANIM_ALERT_IDLE);
}
void AI_RTCW_Base::triggerBy(class BaseEntity *from, class BaseEntity *activator) {
	if(bWaitingForTriggerSpawn) {
		spawnNow();
		return;
	}
	Actor::triggerBy(from,activator);
}
void AI_RTCW_Base::setState(aiRTCWState_e newState, bool bScriptEvent) {
	if(aiState == newState)
		return;
	aiRTCWState_e oldState = aiState;
	if(g_ai_rtcw_debug.getInt()) {
		g_core->Print("AI_RTCW_Base: %s %i (%s): %s -> %s at %i\n",getClassName(),getEntNum(),aiName.c_str(),
			g_aiStateNames[aiState],g_aiStateNames[newState],g_time);
	}
	aiState = newState;
	stateTime = g_time;
	if(newState == AIRTCW_COMBAT) {
		// force path recalculation
		nextPathTime = 0;
		bInspecting = false;
		if(bScriptAnim) {
			// no more scripted idle animations
			bScriptAnim = false;
			actionEndTime = 0;
			scriptBusyUntil = 0;
		}
	}
	if(newState == AIRTCW_DEAD || oldState == AIRTCW_DEAD || bScriptEvent == false)
		return;
	static const char *scriptNames[] = { "relaxed", "query", "combat", "alert" };
	str param = scriptNames[oldState];
	param.append(" ");
	param.append(scriptNames[newState]);
	G_WolfScript_StartAIEvent(this,aiName,"statechange",param);
	if(newState == AIRTCW_COMBAT) {
		// friends that see us fighting come to help
		for(u32 i = MAX_CLIENTS; i < g_numEdicts; i++) {
			edict_s *ed = &g_entities[i];
			if(ed->s == 0 || ed->ent == 0 || ed->ent == this)
				continue;
			AI_RTCW_Base *ai = dynamic_cast<AI_RTCW_Base*>(ed->ent);
			if(ai && ai->ch.team == ch.team) {
				ai->onFriendlyCombat(this);
			}
		}
	}
}
// RTCW: weapon fire is heard from about 1000 units
#define AIRTCW_WEAPON_HEAR_RANGE 1000.f
#define AIRTCW_BULLET_IMPACT_RANGE 128.f
#define AIRTCW_FRIENDLY_COMBAT_RANGE 768.f

void AI_RTCW_Base::startInspecting(const vec3_c &pos) {
	if(ch.team == AIRTCW_TEAM_NEUTRAL)
		return;
	setState(AIRTCW_ALERT);
	if(aiState != AIRTCW_ALERT)
		return; // the script changed it
	stateTime = g_time;
	bInspecting = true;
	inspectPos = pos;
	nextPathTime = 0;
}
void AI_RTCW_Base::onWeaponSound(const vec3_c &pos) {
	if(bWaitingForTriggerSpawn || aiState == AIRTCW_DEAD || aiState == AIRTCW_COMBAT || g_time < nextSoundEventTime)
		return;
	if(g_time < noSightUntil)
		return;
	float dist = pos.dist(getOrigin());
	float maxScale = (hearingScale > hearingScaleNotVisible) ? hearingScale : hearingScaleNotVisible;
	if(dist > AIRTCW_WEAPON_HEAR_RANGE * maxScale)
		return;
	trace_c tr;
	tr.setupRay(getOrigin() + vec3_c(0,0,32),pos);
	bool bVisible = g_physWorld->traceRay(tr,this) == false || tr.getHitPos().dist(pos) < 64.f;
	if(dist > AIRTCW_WEAPON_HEAR_RANGE * (bVisible ? hearingScale : hearingScaleNotVisible))
		return;
	nextSoundEventTime = g_time + 3000;
	if(g_ai_rtcw_debug.getInt()) {
		g_core->Print("AI_RTCW_Base: %s (%s) heard weapon %.0f units away\n",getClassName(),aiName.c_str(),dist);
	}
	if(G_WolfScript_StartAIEvent(this,aiName,"inspectsoundstart","player"))
		return; // denied
	if(aiState != AIRTCW_COMBAT) {
		startInspecting(pos);
	}
}
void AI_RTCW_Base::onBulletImpact(const vec3_c &pos) {
	if(bWaitingForTriggerSpawn || aiState == AIRTCW_DEAD || aiState == AIRTCW_COMBAT)
		return;
	if(g_time < noSightUntil || pos.dist(getOrigin()) > AIRTCW_BULLET_IMPACT_RANGE)
		return;
	if(G_WolfScript_StartAIEvent(this,aiName,"bulletimpact"))
		return; // denied
	if(aiState == AIRTCW_RELAXED || aiState == AIRTCW_QUERY) {
		startInspecting(pos);
	}
}
void AI_RTCW_Base::onFriendlyCombat(AI_RTCW_Base *other) {
	if(bWaitingForTriggerSpawn || aiState == AIRTCW_DEAD || aiState == AIRTCW_COMBAT)
		return;
	if(g_time < noSightUntil || other->getOrigin().dist(getOrigin()) > AIRTCW_FRIENDLY_COMBAT_RANGE)
		return;
	if(canSee(other) == false)
		return;
	if(G_WolfScript_StartAIEvent(this,aiName,"inspectfriendlycombatstart",other->getAIName()))
		return; // denied
	if(aiState != AIRTCW_COMBAT) {
		startInspecting(other->enemy ? other->enemy->getOrigin() : other->getOrigin());
	}
}
void G_AI_PlayerWeaponSound(const vec3_c &pos) {
	for(u32 i = MAX_CLIENTS; i < g_numEdicts; i++) {
		edict_s *ed = &g_entities[i];
		if(ed->s == 0 || ed->ent == 0)
			continue;
		AI_RTCW_Base *ai = dynamic_cast<AI_RTCW_Base*>(ed->ent);
		if(ai) {
			ai->onWeaponSound(pos);
		}
	}
}
void G_AI_PlayerBulletImpact(const vec3_c &pos) {
	for(u32 i = MAX_CLIENTS; i < g_numEdicts; i++) {
		edict_s *ed = &g_entities[i];
		if(ed->s == 0 || ed->ent == 0)
			continue;
		AI_RTCW_Base *ai = dynamic_cast<AI_RTCW_Base*>(ed->ent);
		if(ai) {
			ai->onBulletImpact(pos);
		}
	}
}
// closest living player, if this character is hostile to players
Player *AI_RTCW_Base::findTarget() const {
	if(g_ai_rtcw_noTarget.getInt())
		return 0;
	if(ch.team == AIRTCW_TEAM_ALLIES || ch.team == AIRTCW_TEAM_NEUTRAL)
		return 0;
	Player *best = 0;
	float bestDist = 0.f;
	for(u32 i = 0; i < MAX_CLIENTS; i++) {
		Player *pl = G_GetPlayer(i);
		if(pl == 0 || pl->getHealth() <= 0)
			continue;
		// player entity exists at 0 0 0 before it's placed at spawn point
		if(pl->pers.connected != CON_CONNECTED)
			continue;
		float d = pl->getOrigin().dist(getOrigin());
		if(best == 0 || d < bestDist) {
			best = pl;
			bestDist = d;
		}
	}
	return best;
}
bool AI_RTCW_Base::canSeeTarget(Player *target) const {
	if(target == 0)
		return false;
	if(g_time < noSightUntil)
		return false;
	vec3_c d = target->getOrigin() - getOrigin();
	float dist = d.len();
	if(dist > (sightRange > 0.f ? sightRange : g_ai_rtcw_sightRange.getFloat()))
		return false;
	// relaxed characters see only in front of them, unless the enemy is very close
	if(aiState == AIRTCW_RELAXED && dist > ch.detectionRadius * 0.25f) {
		d.z = 0;
		float yawError = AI_AngleNormalize180(d.getYaw() - getAngles().y);
		if(fabs(yawError) > ch.fov * 0.5f)
			return false;
	}
	return canSee(target);
}
void AI_RTCW_Base::faceTowards(const vec3_c &pos) {
	vec3_c d = pos - getOrigin();
	d.z = 0;
	if(d.lenSQ() < 1.f)
		return;
	idealYaw = d.getYaw();
}
float AI_RTCW_Base::getYawErrorTo(const vec3_c &pos) const {
	vec3_c d = pos - getOrigin();
	d.z = 0;
	return fabs(AI_AngleNormalize180(d.getYaw() - getAngles().y));
}
void AI_RTCW_Base::turnTowardsIdealYaw() {
	vec3_c a = getAngles();
	float delta = AI_AngleNormalize180(idealYaw - a.y);
	float step = ch.yawSpeed * g_frameTime;
	if(delta > step)
		delta = step;
	else if(delta < -step)
		delta = -step;
	if(delta == 0.f)
		return;
	a.y = AI_AngleNormalize180(a.y + delta);
	setAngles(a);
}
void AI_RTCW_Base::followPathTo(const vec3_c &goal, vec3_c &outMoveDir) {
	outMoveDir.clear();
	if(g_time >= nextPathTime || goal.dist(pathGoal) > 64.f) {
		path.clear();
		pathIndex = 1;
		pathGoal = goal;
		nextPathTime = g_time + 1000;
		bool bPartial = false;
		if(g_aasWorld.findPath(getOrigin(),goal,ch.bBigAAS ? AAS_SIZE_BIG : AAS_SIZE_NORMAL,path,true,&bPartial) == false) {
			// no AAS data - go straight
			path.clear();
		}
		if(g_ai_rtcw_debug.getInt() > 1) {
			g_core->Print("AI_RTCW_Base::followPathTo: %s %i: %i points%s\n",getClassName(),getEntNum(),path.size(),bPartial ? " (partial)" : "");
			if(g_ai_rtcw_debug.getInt() > 2) {
				for(u32 i = 0; i < path.size(); i++) {
					g_core->Print("   %i: %.0f %.0f %.0f\n",i,path[i].x,path[i].y,path[i].z);
				}
			}
		}
	}
	const vec3_c &o = getOrigin();
	// skip reached waypoints
	while(pathIndex < path.size()) {
		vec3_c d = path[pathIndex] - o;
		d.z = 0;
		if(d.len() > 24.f)
			break;
		pathIndex++;
	}
	vec3_c target = (pathIndex < path.size()) ? path[pathIndex] : goal;
	vec3_c d = target - o;
	d.z = 0;
	if(d.len() < 8.f)
		return;
	d.normalize();
	idealYaw = d.getYaw();
	outMoveDir = d;
}
vec3_c AI_RTCW_Base::getMuzzlePos() const {
	vec3_c f = getAngles().getForward();
	f.z = 0;
	f.normalize();
	float h = (ch.capsuleHeight + 2.f * ch.capsuleRadius) * 0.75f - characterOriginHeight;
	return getOrigin() + vec3_c(0,0,h) + f * (ch.capsuleRadius + 4.f);
}
void AI_RTCW_Base::startAction(const char *animName, int maxTimeMs) {
	int t = getAnimTimeMs(animName);
	if(t <= 0 || t > maxTimeMs)
		t = maxTimeMs;
	actionAnim = animName;
	actionEndTime = g_time + t;
	setAnimation(animName);
}
void AI_RTCW_Base::startMeleeAttack() {
	const char *a = getRandomAnim(AIRTCW_ANIM_ATTACK);
	if(a == 0)
		a = getAnim(AIRTCW_ANIM_ALERT_IDLE);
	startAction(a,1500);
	G_StartSound(ch.meleeSound,this,0,SND_CHAN_WEAPON);
	// the hit happens in the middle of the swing
	meleeHitTime = g_time + (actionEndTime - g_time) / 2;
	bMeleeHitPending = true;
	if(g_ai_rtcw_debug.getInt()) {
		g_core->Print("AI_RTCW_Base: %s %i melee attack %s\n",getClassName(),getEntNum(),a);
	}
}
void AI_RTCW_Base::fireAtEnemy() {
	if(enemy == 0 || g_time < nextAttackTime || g_time < noAttackUntil)
		return;
	if(burstLeft <= 0) {
		burstLeft = AI_RandomInt(ch.burstMin,ch.burstMax);
		if(g_ai_rtcw_debug.getInt()) {
			g_core->Print("AI_RTCW_Base: %s %i fires burst of %i at %i\n",getClassName(),getEntNum(),burstLeft,g_time);
		}
	}
	fireBullet(enemy->getCenter());
	burstLeft--;
	if(burstLeft <= 0) {
		nextAttackTime = g_time + AI_RandomInt(ch.burstPauseMin,ch.burstPauseMax);
	}
}
void AI_RTCW_Base::fireBullet(const vec3_c &target) {
	vec3_c muzzle = getMuzzlePos();
	vec3_c dir = target - muzzle;
	dir.normalize();
	// worse aim gives bigger spread (in units at 100 units distance)
	float spread = (1.f - ch.aimAccuracy) * 12.f + 1.f;
	G_MultiBulletAttack(muzzle,dir,this,1,spread,100.f,"gfx/damage/bullet_mrk",ch.attackDamage,ch.tracerMaterial);
	G_StartSound(ch.fireSound,this,0,SND_CHAN_WEAPON);
	nextAttackTime = g_time + ch.attackDelay;
	firingAnimEndTime = g_time + ch.attackDelay + 150;
}
void AI_RTCW_Base::combatThink(vec3_c &outMoveDir, float &outSpeed) {
	if(g_time < actionEndTime) {
		// pain or melee attack animation is playing
		if(bMeleeHitPending && g_time >= meleeHitTime) {
			bMeleeHitPending = false;
			if(enemy && enemy->getOrigin().dist(getOrigin()) < ch.attackRange * 1.3f) {
				if(g_ai_rtcw_debug.getInt()) {
					g_core->Print("AI_RTCW_Base: %s %i melee hit for %i\n",getClassName(),getEntNum(),ch.attackDamage);
				}
				enemy->damage(ch.attackDamage);
			}
		}
		return;
	}
	if(bMeleeHitPending) {
		bMeleeHitPending = false;
		// short pause between melee attacks (shows idle, so the next attack animation restarts)
		nextAttackTime = g_time + 250;
	}
	Player *pl = dynamic_cast<Player*>(enemy);
	if(enemy == 0 || (pl && pl->getHealth() <= 0)) {
		enemy = 0;
		setState(AIRTCW_ALERT);
		return;
	}
	bool bSeen = (g_time - lastEnemySightTime) < 300;
	if(bSeen == false && (g_time - lastEnemySightTime) > 6000) {
		setState(AIRTCW_ALERT);
		return;
	}
	float dist = enemy->getOrigin().dist(getOrigin());
	if(bSeen && dist < ch.attackRange) {
		faceTowards(enemy->getOrigin());
		if(ch.bMelee) {
			if(g_time >= nextAttackTime && g_time >= noAttackUntil && getYawErrorTo(enemy->getOrigin()) < 45.f) {
				startMeleeAttack();
			}
			return;
		}
		// ranged: stop and shoot when facing the enemy
		if(bHasWeapon && getYawErrorTo(enemy->getOrigin()) < 15.f) {
			fireAtEnemy();
		}
		return;
	}
	// chase enemy (or go to the last place where it was seen)
	vec3_c goal = bSeen ? enemy->getOrigin() : lastEnemyPos;
	followPathTo(goal,outMoveDir);
	outSpeed = ch.runSpeed;
	if(bSeen == false && outMoveDir.lenSQ() == 0.f) {
		// reached last known position and enemy is not there
		setState(AIRTCW_ALERT);
	}
}
// enemy is a raw pointer; players are deleted when they disconnect
bool AI_RTCW_Base::isEnemyStillPlayer() const {
	if(enemy == 0)
		return false;
	for(u32 i = 0; i < MAX_CLIENTS; i++) {
		if((ModelEntity*)G_GetPlayer(i) == enemy)
			return true;
	}
	return false;
}
void AI_RTCW_Base::think(vec3_c &outMoveDir, float &outSpeed) {
	outMoveDir.clear();
	outSpeed = 0.f;
	if(enemy && isEnemyStillPlayer() == false) {
		enemy = 0;
	}
	Player *target = findTarget();
	if(canSeeTarget(target)) {
		enemy = target;
		lastEnemySightTime = g_time;
		lastEnemyPos = target->getOrigin();
	}
	bool bSeen = enemy && (g_time - lastEnemySightTime) < 300;
	switch(aiState) {
		case AIRTCW_RELAXED:
			if(bSeen) {
				setState(AIRTCW_QUERY);
				if(bEnemySightEventDone == false) {
					bEnemySightEventDone = true;
					G_WolfScript_StartAIEvent(this,aiName,"enemysight","player");
				}
			}
			break;
		case AIRTCW_QUERY:
			faceTowards(lastEnemyPos);
			if(g_time - stateTime >= u32(ch.reactionTime * 1000.f)) {
				if(g_time - lastEnemySightTime < 2000) {
					setState(AIRTCW_COMBAT);
				} else {
					setState(AIRTCW_RELAXED);
				}
			}
			break;
		case AIRTCW_COMBAT:
			combatThink(outMoveDir,outSpeed);
			break;
		case AIRTCW_ALERT:
			if(bSeen) {
				setState(AIRTCW_COMBAT);
			} else if(bInspecting && bScriptMove == false) {
				followPathTo(inspectPos,outMoveDir);
				outSpeed = ch.runSpeed;
				stateTime = g_time;
				vec3_c d = inspectPos - getOrigin();
				d.z = 0;
				if(outMoveDir.lenSQ() == 0.f || d.len() < 64.f) {
					// nothing here, look around
					bInspecting = false;
				}
			} else if(g_time - stateTime > 10000) {
				setState(AIRTCW_RELAXED);
			} else if(((g_time - stateTime) / 2000) % 2) {
				// look around
				idealYaw = getAngles().y + 45.f;
			}
			break;
		default:
			break;
	}
	if(g_time < scriptFireUntil) {
		// "fireattarget"
		faceTowards(scriptFireTarget);
		outMoveDir.clear();
		outSpeed = 0.f;
		if(g_time >= nextAttackTime && getYawErrorTo(scriptFireTarget) < 10.f) {
			fireBullet(scriptFireTarget);
		}
		return;
	}
	if(bScriptMove && g_time >= actionEndTime) {
		vec3_c d = scriptMoveGoal - getOrigin();
		d.z = 0;
		if(d.len() < 24.f) {
			bScriptMove = false;
		} else {
			// when fighting, ranged characters shoot while they run to the marker
			outMoveDir.clear();
			followPathTo(scriptMoveGoal,outMoveDir);
			outSpeed = bScriptMoveRun ? ch.runSpeed : ch.walkSpeed;
			if(aiState == AIRTCW_COMBAT && bSeen && ch.bMelee == false && bHasWeapon) {
				faceTowards(enemy->getOrigin());
			}
		}
	} else if(g_time < scriptLookUntil && aiState != AIRTCW_COMBAT && outMoveDir.lenSQ() == 0.f) {
		// "wait <msec> <player/ainame/marker>"
		BaseEntity *lookAt = 0;
		if(!_stricmp(scriptLookTarget,"player")) {
			lookAt = G_GetPlayer(0);
		} else {
			arraySTD_c<BaseEntity*> ents;
			G_GetEntitiesWithAIName(scriptLookTarget,ents);
			if(ents.size() == 0) {
				G_GetEntitiesWithTargetName(scriptLookTarget,ents);
			}
			if(ents.size()) {
				lookAt = ents[0];
			}
		}
		if(lookAt) {
			faceTowards(lookAt->getOrigin());
		}
	}
}
void AI_RTCW_Base::wolfScriptLookAt(const char *targetName, int msec) {
	scriptLookTarget = targetName;
	scriptLookUntil = g_time + msec;
}
bool AI_RTCW_Base::isWolfScriptMoveInProgress() const {
	return bScriptMove || int(g_time) < scriptBusyUntil;
}
void AI_RTCW_Base::takeWolfScriptMove(wsMoveState_s &out) {
	out.bActive = bScriptMove;
	out.bRun = bScriptMoveRun;
	out.goal = scriptMoveGoal;
	out.busyUntil = scriptBusyUntil;
	bScriptMove = false;
	scriptBusyUntil = 0;
}
void AI_RTCW_Base::restoreWolfScriptMove(const wsMoveState_s &in) {
	bScriptMove = in.bActive;
	bScriptMoveRun = in.bRun;
	scriptMoveGoal = in.goal;
	scriptBusyUntil = in.busyUntil;
	nextPathTime = 0;
}
static BaseEntity *AI_FindScriptMarker(const char *name) {
	arraySTD_c<BaseEntity*> ents;
	G_GetEntitiesWithTargetName(name,ents);
	if(ents.size() == 0) {
		g_core->RedWarning("AI_RTCW_Base: script marker %s not found\n",name);
		return 0;
	}
	return ents[0];
}
void AI_RTCW_Base::checkBlockedByDoor(const vec3_c &moveDir) {
	if(getOrigin().dist(lastMovePos) > 8.f) {
		lastMovePos = getOrigin();
		lastMoveProgressTime = g_time;
		return;
	}
	if(g_time - lastMoveProgressTime < 500)
		return;
	lastMoveProgressTime = g_time;
	// look for a closed door in front of us
	vec3_c start = getOrigin() + vec3_c(0,0,16);
	trace_c tr;
	tr.setupRay(start,start + moveDir * (ch.capsuleRadius + 40.f));
	BaseEntity *hit = 0;
	if(g_physWorld->traceRay(tr,this)) {
		hit = tr.getHitEntity();
	}
	if(hit && hit->isClosedDoor()) {
		if(g_ai_rtcw_debug.getInt()) {
			g_core->Print("AI_RTCW_Base: %s %i opens blocking door %s\n",getClassName(),getEntNum(),hit->getTargetName());
		}
		hit->triggerBy(this,this);
		return;
	}
	// The character controller sometimes sticks on stairs at walking speed.
	// If the next waypoint is a bit higher, lift the character onto the step.
	if(pathIndex < path.size()) {
		// RTCW AAS points are at bounding box center height (24 above the feet, like our origin)
		float dz = path[pathIndex].z - getOrigin().z;
		if(dz > 2.f && dz <= 32.f) {
			if(g_ai_rtcw_debug.getInt()) {
				g_core->Print("AI_RTCW_Base: %s %i stuck below a step (%.0f units), lifting\n",getClassName(),getEntNum(),dz);
			}
			setOrigin(getOrigin() + vec3_c(0,0,dz + 2.f) + moveDir * 8.f);
		}
	}
}
// RTCW .ai script commands of characters (basic set)
bool AI_RTCW_Base::executeWolfScriptCommand(const char *cmd, const char *args) {
	str a0;
	const char *p = args;
	while(*p == ' ' || *p == '\t')
		p++;
	const char *e = p;
	while(*e && *e != ' ' && *e != '\t')
		e++;
	a0.setFromTo(p,e);
	if(!_stricmp(cmd,"runtomarker") || !_stricmp(cmd,"walktomarker") || !_stricmp(cmd,"gotomarker") || !_stricmp(cmd,"crouchtomarker")) {
		BaseEntity *m = AI_FindScriptMarker(a0);
		if(m) {
			bScriptMove = true;
			bScriptMoveRun = _stricmp(cmd,"walktomarker") && _stricmp(cmd,"crouchtomarker");
			scriptMoveGoal = m->getOrigin();
			nextPathTime = 0;
			// "nostop" style arguments are ignored; the script waits until the marker is reached
		}
		return true;
	}
	if(!_stricmp(cmd,"facetargetangles")) {
		BaseEntity *m = AI_FindScriptMarker(a0);
		if(m) {
			idealYaw = m->getAngles().y;
		}
		return true;
	}
	if(!_stricmp(cmd,"playanim")) {
		// playanim <name> <legs/torso/both> [holdframe] [<loops>/forever]
		if(animCfg && animCfg->findAnim(a0)) {
			str rest = args;
			int loops = 1;
			const char *lastSpace = strrchr(rest.c_str(),' ');
			if(lastSpace && atoi(lastSpace + 1) > 0) {
				loops = atoi(lastSpace + 1);
			}
			int t = getAnimTimeMs(a0) * loops;
			if(strstr(rest,"forever") || strstr(rest,"FOREVER")) {
				t = 0x3FFFFFFF;
			}
			actionAnim = a0;
			actionEndTime = g_time + t;
			setAnimation(a0);
			// the script continues when the animation ends
			bScriptAnim = true;
			scriptBusyUntil = actionEndTime;
		} else {
			g_core->RedWarning("playanim: %s has no animation %s\n",aiName.c_str(),a0.c_str());
		}
		return true;
	}
	if(!_stricmp(cmd,"clearanim")) {
		if(bScriptAnim) {
			bScriptAnim = false;
			actionEndTime = 0;
			scriptBusyUntil = 0;
		}
		return true;
	}
	if(!_stricmp(cmd,"statetype")) {
		// this doesn't start "statechange" events
		if(aiState == AIRTCW_COMBAT) {
			// already fighting
		} else if(!_stricmp(a0,"relaxed")) {
			setState(AIRTCW_RELAXED,false);
		} else if(!_stricmp(a0,"query")) {
			setState(AIRTCW_QUERY,false);
		} else if(!_stricmp(a0,"alert")) {
			setState(AIRTCW_ALERT,false);
		}
		return true;
	}
	if(!_stricmp(cmd,"attack")) {
		noAttackUntil = 0;
		return true;
	}
	if(!_stricmp(cmd,"noattack")) {
		noAttackUntil = g_time + atoi(a0);
		return true;
	}
	if(!_stricmp(cmd,"fireattarget")) {
		// fireattarget <targetname> [msec]
		BaseEntity *m = AI_FindScriptMarker(a0);
		if(m && bHasWeapon) {
			int t = atoi(args + a0.length());
			if(t < 500)
				t = 500;
			ModelEntity *me = dynamic_cast<ModelEntity*>(m);
			scriptFireTarget = me ? me->getCenter() : m->getOrigin();
			scriptFireUntil = g_time + t;
			scriptBusyUntil = scriptFireUntil;
		}
		return true;
	}
	if(!_stricmp(cmd,"teleport")) {
		BaseEntity *m = AI_FindScriptMarker(a0);
		if(m) {
			setOrigin(m->getOrigin());
			vec3_c a = getAngles();
			a.y = m->getAngles().y;
			setAngles(a);
			idealYaw = a.y;
		}
		return true;
	}
	if(!_stricmp(cmd,"attrib")) {
		// attrib <attribute> <value>
		const char *v = args + a0.length();
		while(*v == ' ' || *v == '\t')
			v++;
		return executeWolfScriptCommand(a0,v);
	}
	if(!_stricmp(cmd,"hearing_scale")) {
		hearingScale = atof(a0);
		return true;
	}
	if(!_stricmp(cmd,"hearing_scale_not_pvs")) {
		hearingScaleNotVisible = atof(a0);
		return true;
	}
	if(!_stricmp(cmd,"alertness")) {
		// distance at which enemies are noticed
		sightRange = atof(a0);
		return true;
	}
	if(!_stricmp(cmd,"reaction_time")) {
		ch.reactionTime = atof(a0);
		return true;
	}
	if(!_stricmp(cmd,"running_speed")) {
		ch.runSpeed = atof(a0);
		return true;
	}
	if(!_stricmp(cmd,"walking_speed")) {
		ch.walkSpeed = atof(a0);
		return true;
	}
	if(!_stricmp(cmd,"inner_detection_radius")) {
		ch.detectionRadius = atof(a0);
		return true;
	}
	if(!_stricmp(cmd,"nosight")) {
		noSightUntil = g_time + atoi(a0);
		return true;
	}
	if(!_stricmp(cmd,"sight")) {
		noSightUntil = 0;
		return true;
	}
	if(!_stricmp(cmd,"takeweapon")) {
		if(!_stricmp(a0,"all")) {
			bHasWeapon = false;
		}
		return true;
	}
	if(!_stricmp(cmd,"giveweapon")) {
		bHasWeapon = true;
		return true;
	}
	if(!_stricmp(cmd,"starting_health")) {
		health = atoi(a0);
		return true;
	}
	if(!_stricmp(cmd,"aim_accuracy")) {
		ch.aimAccuracy = atof(a0);
		return true;
	}
	if(!_stricmp(cmd,"fov")) {
		ch.fov = atof(a0);
		return true;
	}
	// weapons, sounds, cameras, attributes... not supported yet
	return true;
}
void AI_RTCW_Base::updateAnimation(bool bMoving, float speed) {
	if(g_time < actionEndTime && actionAnim.length()) {
		setAnimation(actionAnim);
		return;
	}
	if(bMoving) {
		if(speed > ch.walkSpeed * 1.5f) {
			setAnimation(getAnim(AIRTCW_ANIM_RUN));
		} else {
			setAnimation(getAnim(AIRTCW_ANIM_WALK));
		}
		return;
	}
	if(g_time < firingAnimEndTime && anims[AIRTCW_ANIM_ATTACK].size()) {
		setAnimation(anims[AIRTCW_ANIM_ATTACK][0]);
		return;
	}
	if(aiState == AIRTCW_RELAXED) {
		setAnimation(getAnim(AIRTCW_ANIM_RELAXED_IDLE));
	} else {
		setAnimation(getAnim(AIRTCW_ANIM_ALERT_IDLE));
	}
}
void AI_RTCW_Base::runFrame() {
	updateAnimations();
	if(bWaitingForTriggerSpawn)
		return;
	if(aiState == AIRTCW_DEAD) {
		setAnimation(deathAnim);
		return;
	}
	vec3_c moveDir(0,0,0);
	float speed = 0.f;
	if(g_ai_rtcw_disable.getInt() == 0) {
		think(moveDir,speed);
	}
	turnTowardsIdealYaw();
	// don't run sideways - turn first
	if(speed > 0.f && fabs(AI_AngleNormalize180(idealYaw - getAngles().y)) > 60.f) {
		speed *= 0.25f;
	}
	// doors without trigger_aidoor: open them when they block the way
	if(speed > 0.f && moveDir.lenSQ() > 0.f) {
		checkBlockedByDoor(moveDir);
	} else {
		lastMoveProgressTime = g_time;
		lastMovePos = getOrigin();
	}
	// trigger_aidoor: open doors on the way
	if(speed > 0.f) {
		arraySTD_c<class Trigger*> triggers;
		G_BoxTriggers(getAbsBounds(),triggers);
		for(u32 i = 0; i < triggers.size(); i++) {
			if(triggers[i]->isAIDoorTrigger()) {
				((TriggerAIDoor*)triggers[i])->onAIContact(this);
			}
		}
	}
	if(characterController) {
		// walk direction is the move of one physics step (60Hz, at most 2 steps per frame)
		int numSteps = int(g_frameTime * 60.f + 0.5f);
		if(numSteps < 1)
			numSteps = 1;
		else if(numSteps > 2)
			numSteps = 2;
		vec3_c walk = moveDir * (speed * g_frameTime / float(numSteps));
		characterController->update(walk);
		vec3_c p = characterController->getPos() - characterControllerOffset;
		myEdict->s->origin = p;
		recalcABSBounds();
	}
	updateAnimation(speed > 0.f && moveDir.lenSQ() > 0.f,speed);
	if(g_ai_rtcw_debug.getInt() > 1 && (g_time / 1000) != ((g_time - u32(g_frameTime * 1000.f)) / 1000)) {
		const vec3_c &o = getOrigin();
		g_core->Print("AI_RTCW_Base: %s %i %s: origin %.0f %.0f %.0f, enemy dist %.0f, seen %i ms ago, path %i/%i, speed %.0f, anim %s, controller %i, enemy %s %i at %.0f %.0f %.0f\n",
			getClassName(),getEntNum(),g_aiStateNames[aiState],o.x,o.y,o.z,enemy ? enemy->getOrigin().dist(o) : -1.f,
			g_time - lastEnemySightTime,pathIndex,path.size(),speed,animName.c_str(),characterController != 0,enemy ? enemy->getClassName() : "none",enemy ? enemy->getEntNum() : -1,
			enemy ? enemy->getOrigin().x : 0.f,enemy ? enemy->getOrigin().y : 0.f,enemy ? enemy->getOrigin().z : 0.f);
	}
}
void AI_RTCW_Base::damage(int amount) {
	if(aiState == AIRTCW_DEAD || bTakeDamage == false)
		return;
	ModelEntity::damage(amount);
	if(aiState == AIRTCW_DEAD)
		return;
	// getting hurt always starts combat
	if(aiState != AIRTCW_COMBAT) {
		Player *t = findTarget();
		if(t) {
			enemy = t;
			lastEnemySightTime = g_time;
			lastEnemyPos = t->getOrigin();
			setState(AIRTCW_COMBAT);
		}
	}
	if(g_time - lastPainTime > 1200 && bMeleeHitPending == false && anims[AIRTCW_ANIM_PAIN].size()) {
		lastPainTime = g_time;
		startAction(getRandomAnim(AIRTCW_ANIM_PAIN),700);
	}
}
void AI_RTCW_Base::onBulletHit(const vec3_c &hitPosWorld, const vec3_c &dirWorld, int damageCount) {
	this->damage(damageCount);
}
// debug command: ai_rtcw_damage <amount> - damages every spawned RTCW character
static void AI_RTCW_Damage_f() {
	int amount = 50;
	if(g_core->Argc() > 1)
		amount = atoi(g_core->Argv(1));
	u32 c = 0;
	for(u32 i = 0; i < g_numEdicts; i++) {
		edict_s *ed = &g_entities[i];
		if(ed->s == 0 || ed->ent == 0)
			continue;
		AI_RTCW_Base *ai = dynamic_cast<AI_RTCW_Base*>(ed->ent);
		if(ai == 0 || ai->getAIState() == AIRTCW_DEAD)
			continue;
		ai->damage(amount);
		c++;
	}
	g_core->Print("ai_rtcw_damage: damaged %i characters by %i\n",c,amount);
}
static aCmd_c ai_rtcw_damage("ai_rtcw_damage",AI_RTCW_Damage_f);

void AI_RTCW_Base::onDeath() {
	if(aiState == AIRTCW_DEAD)
		return;
	setState(AIRTCW_DEAD);
	bTakeDamage = false;
	bMeleeHitPending = false;
	actionEndTime = 0;
	disableCharacterController();
	const char *d = getRandomAnim(AIRTCW_ANIM_DEATH);
	deathAnim = d ? d : getAnim(AIRTCW_ANIM_ALERT_IDLE);
	setAnimation(deathAnim);
	bScriptMove = false;
	G_WolfScript_StartAIEvent(this,aiName,"death");
}
