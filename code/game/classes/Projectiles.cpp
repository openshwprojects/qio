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
// Projectiles.cpp - Quake3 projectiles, one class per projectile type
#include "Projectiles.h"
#include "../g_local.h"
#include <math/math.h>

DEFINE_CLASS(Projectile_Plasma, "Projectile");

Projectile_Plasma::Projectile_Plasma() {
	setImpactSound("sound/weapons/plasma/plasmx1a.wav");
	setSpriteModel("sprites/plasma1",32.f);
	setEntityLightRadius(128.f);
	setEntityLightColor(vec3_c(0.1f,0.1f,1.f));
	setExplosionDelay(500);
	setExplosionMarkMaterial("gfx/damage/plasma_mrk");
	setExplosionMarkRadius(16.f);
	// Quake3: 20 direct damage, 15 splash
	setDirectDamage(20);
}

DEFINE_CLASS(Projectile_Rocket, "Projectile");

Projectile_Rocket::Projectile_Rocket() {
	setImpactSound("sound/weapons/rocket/rocklx1a.wav");
	setRenderModel("models/ammo/rocket/rocket.md3");
	setEntityLightRadius(128.f);
	setProjectileSyncAngles(true);
	setExplosionDelay(0);
	setExplosionRadius(128);
	setExplosionSpriteRadius(64);
	setExplosionSpriteMaterial("rocketExplosion");
	setExplosionForce(2000);
	setExplosionMarkMaterial("gfx/damage/burn_med_mrk");
	setExplosionMarkRadius(32.f);
	// Quake3: 100 direct damage, 100 splash
	setDirectDamage(100);
}

DEFINE_CLASS(Projectile_Grenade, "Projectile");

Projectile_Grenade::Projectile_Grenade() {
	setImpactSound("sound/weapons/rocket/rocklx1a.wav");
	// grenades bounce (rigid body physics), rockets and plasma fly straight
	bRigidBodyPhysicsEnabled = true;
	setRenderModel("models/ammo/grenade1.md3");
	setColModel("models/ammo/grenade1.md3");
	setPhysBounciness(0.5f);
	setEntityLightRadius(128.f);
	setExplosionDelay(0);
	setExplosionRadius(128);
	setExplosionSpriteRadius(64);
	setExplosionSpriteMaterial("rocketExplosion");
	setExplosionForce(2000);
	setExplosionMarkMaterial("gfx/damage/burn_med_mrk");
	setExplosionMarkRadius(32.f);
	// grenades explode after 2.5 seconds in Quake3
	setLifeTime(2500);
	setTrailEmitterMaterial("smokePuff");
	setTrailEmitterSpriteRadius(8.f);
	setTrailEmitterInterval(50);
}
void Projectile_Grenade::postSpawn() {
	Projectile::postSpawn();
}

DEFINE_CLASS(Projectile_BFG, "Projectile");

Projectile_BFG::Projectile_BFG() {
	setImpactSound("sound/weapons/rocket/rocklx1a.wav");
	setSpriteModel("sprites/plasma1",48.f);
	setEntityLightRadius(256.f);
	setEntityLightColor(vec3_c(0.2f,1.f,0.2f));
	setExplosionDelay(0);
	setExplosionRadius(120);
	setExplosionSpriteRadius(96);
	setExplosionSpriteMaterial("rocketExplosion");
	setExplosionForce(3000);
	setExplosionMarkMaterial("gfx/damage/plasma_mrk");
	setExplosionMarkRadius(32.f);
	setDirectDamage(100);
}

//
// Shooter
//
DEFINE_CLASS(Shooter, "BaseEntity");
DEFINE_CLASS_ALIAS(Shooter, shooter_rocket);
DEFINE_CLASS_ALIAS(Shooter, shooter_grenade);
DEFINE_CLASS_ALIAS(Shooter, shooter_plasma);

Shooter::Shooter() {
	randomSpread = 0.f;
}
void Shooter::setKeyValue(const char *key, const char *value) {
	if(!_stricmp(key,"random")) {
		randomSpread = atof(value);
	} else if(!_stricmp(key,"classname")) {
		// map classname selects the projectile type
		shooterType = value;
		BaseEntity::setKeyValue(key,value);
	} else {
		BaseEntity::setKeyValue(key,value);
	}
}
void Shooter::triggerBy(class BaseEntity *from, class BaseEntity *activator) {
	vec3_c dir;
	BaseEntity *target = hasTarget() ? G_FindFirstEntityWithTargetName(getTarget()) : 0;
	if(target) {
		dir = target->getOrigin() - getOrigin();
		dir.normalize();
	} else {
		dir = getAngles().getForward();
	}
	if(randomSpread > 0.f) {
		vec3_c up, right;
		dir.makeNormalVectors(right,up);
		float s = tan(DEG2RAD(randomSpread));
		dir += right * (G_randomFloat(-1.f,1.f) * s) + up * (G_randomFloat(-1.f,1.f) * s);
		dir.normalize();
	}
	Projectile *p;
	float speed;
	if(!_stricmp(shooterType,"shooter_grenade")) {
		p = new Projectile_Grenade;
		p->initRigidBodyPhysics();
		speed = 700.f;
	} else if(!_stricmp(shooterType,"shooter_plasma")) {
		p = new Projectile_Plasma;
		speed = 2000.f;
	} else {
		p = new Projectile_Rocket;
		speed = 900.f;
	}
	p->setOrigin(getOrigin());
	p->setLinearVelocity(dir * speed);
}
