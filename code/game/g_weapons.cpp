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
// g_weapons.cpp - helper functions for Weapon class
#include "g_local.h"
#include "explosionInfo.h"
#include "classes/BaseEntity.h"
#include "classes/Projectile.h"
#include <shared/trace.h>
#include <shared/autoCvar.h>
#include <api/rApi.h>
#include <api/serverApi.h>
#include <api/physAPI.h>
#include <api/declManagerAPI.h>
#include <api/coreAPI.h>
#include <shared/cgMessage.h>

static aCvar_c g_showBulletTraces("g_showBulletTraces","0");
static aCvar_c g_printBulletAttackCalls("g_printBulletAttackCalls","0");
static aCvar_c g_printRailgunAttackCalls("g_printRailgunAttackCalls","0");

void G_SendCGMessage(const cgMessageWriter_c &msg, int clientNum) {
	if(msg.hasOverflowed()) {
		g_core->RedWarning("G_SendCGMessage: message overflowed\n");
		return;
	}
	char buf[4 + CGM_MAX_MESSAGE_BYTES * 2 + 1];
	strcpy(buf,"cgm ");
	msg.toHex(buf + 4);
	g_server->SendServerCommand(clientNum,buf);
}
static const char *G_DefaultBulletMark(const char *markMaterial) {
	if(markMaterial)
		return markMaterial;
#if 0
	// default Q3 mark material
	return "gfx/damage/bullet_mrk";
#else
	// default our mark material
	return "xrealBulletMark";
#endif
}
// traces single bullet and applies damage; returns true if something was hit
static bool G_BulletTrace(const vec3_c &muzzle, const vec3_c &dir, BaseEntity *baseSkip, int damage, float range) {
	trace_c tr;
	tr.setupRay(muzzle,muzzle + dir * range);
	// don't hit the shooter's own body (character controller capsule)
	g_physWorld->traceRay(tr,baseSkip);
	if(g_printBulletAttackCalls.getInt()) {
		g_core->Print("G_BulletAttack: hit %f %f %f\n",tr.getHitPos().x,tr.getHitPos().y,tr.getHitPos().z);
	}
	if(rf && g_showBulletTraces.getInt()) {
		rf->addDebugLine(tr.getStartPos(),tr.getHitPos(),vec3_c(1,0,0),5.f);
	}
	if(tr.hasHit() == false)
		return false;
	BaseEntity *h = tr.getHitEntity();
	if(h) {
		h->onBulletHit(tr.getHitPos(), dir, damage);
	}
	if(baseSkip && baseSkip->getEntNum() < MAX_CLIENTS) {
		G_AI_PlayerBulletImpact(tr.getHitPos());
	}
	return true;
}
// one CGM_BULLET message per shot, cgame recomputes bullet directions from seed
static void G_SendBulletMessage(const vec3_c &muzzle, const vec3_c &dir, BaseEntity *baseSkip, u32 numBullets, float spread, float spreadDist,
								float range, unsigned int seed, const char *markMaterial, const char *tracerMaterial) {
	cgMessageWriter_c m(CGM_BULLET);
	m.writeVec3(muzzle);
	m.writeVec3(dir);
	m.writeShort(baseSkip ? baseSkip->getEntNum() : ENTITYNUM_NONE);
	m.writeByte(numBullets);
	m.writeFloat(spread);
	m.writeFloat(spreadDist);
	m.writeFloat(range);
	m.writeLong(seed);
	m.writeString(G_DefaultBulletMark(markMaterial));
	m.writeString(tracerMaterial);
	G_SendCGMessage(m);
}
void G_BulletAttack(const vec3_c &muzzle, const vec3_c &dir, BaseEntity *baseSkip, const char *markMaterial, int damage, float range, const char *tracerMaterial) {
	bool bHit = G_BulletTrace(muzzle,dir,baseSkip,damage,range);
	// short range attacks (gauntlet, lightning gun) leave marks only when they hit something
	if(bHit || range >= 10000.f) {
		G_SendBulletMessage(muzzle,dir,baseSkip,1,0.f,0.f,range,0,markMaterial,tracerMaterial);
	}
}
void G_RailGunAttack(const vec3_c &muzzle, const vec3_c &dir, BaseEntity *baseSkip, const railgunAttackMaterials_s *mats) {
	trace_c tr;
	tr.setupRay(muzzle,muzzle + dir * 10000.f);
	g_physWorld->traceRay(tr);
	if(g_printRailgunAttackCalls.getInt()) {
		g_core->Print("G_RailGunAttack: hit %f %f %f\n",tr.getHitPos().x,tr.getHitPos().y,tr.getHitPos().z);
	}

	railgunAttackMaterials_s defaultMats;
	if(mats == 0) {
		mats = &defaultMats;
	}

	cgMessageWriter_c m(CGM_RAILGUN);
	m.writeVec3(muzzle);
	m.writeVec3(dir);
	m.writeShort(baseSkip ? baseSkip->getEntNum() : ENTITYNUM_NONE);
	m.writeString(mats->railCore);
	m.writeString(mats->railDisc);
	m.writeString(mats->railExplosion);
	m.writeString(mats->markMaterial);
	G_SendCGMessage(m);
	if(tr.hasHit()) {
		BaseEntity *h = tr.getHitEntity();
		if(h) {
			// apply extra impulse (before damage, which may delete the entity)
			h->applyPointImpulse(dir*500.f,tr.getHitPos());
			h->onBulletHit(tr.getHitPos(), dir, 100);
		}
	}
}
void G_FireProjectile(const char *projectileDefName, const vec3_c &muzzle, const vec3_c &dir, BaseEntity *baseSkip) {
//	BaseEntity *e = G_SpawnClass(projectileDefName);
	// Use SpawnGeneric because it's more generic and support TIKIs
	BaseEntity *e = G_SpawnGeneric(projectileDefName);
	Projectile *p = dynamic_cast<Projectile*>(e);
	if(p == 0) {
		g_core->RedWarning("G_FireProjectile: spawned entity was not a subclass of projectile\n");
		delete e;
		return;
	}
	p->setOrigin(muzzle+dir*32);
	p->setAngles(dir.toAngles());
	if(p->hasStartVelocitySet()) {
		vec3_c left, down;
		dir.makeNormalVectors(left,down);
		vec3_c startVel = p->getStartVelocity();
		p->setLinearVelocity(dir * startVel.x - left * startVel.y - down * startVel.z);
	} else {
		p->setLinearVelocity(dir*1000.f);
	}
}
float G_randomFloat(float min, float max) {
    float random = ((float) rand()) / (float) RAND_MAX;
    float range = max - min;  
    return (random*range) + min;
}
void G_MultiBulletAttack(const vec3_c &muzzle, const vec3_c &dir, BaseEntity *baseSkip, u32 numBullets, float maxSpread, float spreadDist, const char *markMaterial, int damage, const char *tracerMaterial) {
	if(numBullets > 255)
		numBullets = 255;
	unsigned int seed = (unsigned int)(rand() ^ (rand() << 15));
	unsigned int s = seed;
	for(u32 i = 0; i < numBullets; i++) {
		vec3_c newDir = CGM_BulletSpreadDir(dir,maxSpread,spreadDist,s);
		G_BulletTrace(muzzle,newDir,baseSkip,damage,10000.f);
	}
	G_SendBulletMessage(muzzle,dir,baseSkip,numBullets,maxSpread,spreadDist,10000.f,seed,markMaterial,tracerMaterial);
}

void G_Explosion(const vec3_c &pos, const struct explosionInfo_s &explosionInfo, const char *extraDamageDefName) {
	if(explosionInfo.radius <= 0.f) {
		g_core->RedWarning("G_Explosion: radius is %f\n",explosionInfo.radius);
		return;
	}
	aabb bb;
	bb.fromPointAndRadius(pos,explosionInfo.radius);
	arraySTD_c<BaseEntity*> ents;
	G_BoxEntities(bb,ents);
	int damage = 200;
	for(u32 i = 0; i < ents.size(); i++) {
		BaseEntity *be = ents[i];
		vec3_c dir = be->getOrigin() - pos;
		float dist = dir.len();
		if(dist > explosionInfo.radius)
			continue;
		float frac = 1.f - dist / explosionInfo.radius;
		int damageScaled = int(float(damage)*frac);
		if(be->hasPhysicsObject()) {
			dir.normalize();
			dir *= (explosionInfo.force * frac);
			be->applyCentralForce(dir);
		}
		// last, damage may delete the entity
		be->damage(damageScaled);
	}
	// add clientside effect
	if(explosionInfo.materialName.length()) {
		cgMessageWriter_c m(CGM_EXPLOSION);
		m.writeVec3(pos);
		m.writeFloat(explosionInfo.spriteRadius);
		m.writeString(explosionInfo.materialName);
		G_SendCGMessage(m);
	}
}


