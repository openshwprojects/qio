/*
============================================================================
Copyright (C) 2013 V.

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
// Q3Weapon.cpp
#include "Q3Weapon.h"
#include "Player.h"
#include "Projectile.h"
#include "Projectiles.h"
#include "../g_local.h"
#include <api/sndAPI.h>
#include <api/coreAPI.h>
#include <shared/autoCvar.h>

DEFINE_CLASS(Q3Weapon, "Weapon");

static aCvar_c g_q3WeaponsPhysics("g_q3WeaponsPhysics","1");
static aCvar_c g_printQ3WeaponAttacks("g_printQ3WeaponAttacks","0");

enum quake3WeaponType_e {
	EQ3WPN_BAD,
	EQ3WPN_PLASMAGUN,
	EQ3WPN_ROCKETLAUNCHER,
	EQ3WPN_SHOTGUN,
	EQ3WPN_RAILGUN,
	EQ3WPN_GRENADE_LAUNCHER,
	EQ3WPN_MACHINEGUN,
	EQ3WPN_LIGHTNING,
	EQ3WPN_GAUNTLET,
	EQ3WPN_BFG,
	EQ3WPN_GRAPPLING_HOOK,
	// Team Arena
	EQ3WPN_NAILGUN,
	EQ3WPN_PROX_LAUNCHER,
	EQ3WPN_CHAINGUN,

	EQ3WPN_NUM_KNOWN_WEAPONS,
};
Q3Weapon::Q3Weapon() {
	q3WeaponType = EQ3WPN_BAD;
	railMats = 0;
	// let Q3 weapons always have physics
	bRigidBodyPhysicsEnabled = true;
	bUseRModelToCreateDynamicCVXShape = true;
}
Q3Weapon::~Q3Weapon() {
	if(railMats)
		delete railMats;
}
void Q3Weapon::setKeyValue(const char *key, const char *value) {
	if(!_stricmp(key,"giTag")) {
		// "giTag" field of Quake3 gitem_t structure stores weapon type
		//g_core->Print("Q3Weapon::setKeyValue: giTag: %s\n",value);
		if(!_stricmp(value,"WP_PLASMAGUN")) {
			q3WeaponType = EQ3WPN_PLASMAGUN;
			this->setDelayBetweenShots(100);
		} else if(!_stricmp(value,"WP_ROCKET_LAUNCHER")) {
			q3WeaponType = EQ3WPN_ROCKETLAUNCHER;
			this->setDelayBetweenShots(1000);
		} else if(!_stricmp(value,"WP_SHOTGUN")) {
			q3WeaponType = EQ3WPN_SHOTGUN;
			this->setDelayBetweenShots(1000);
		} else if(!_stricmp(value,"WP_RAILGUN")) {
			q3WeaponType = EQ3WPN_RAILGUN;
			this->setDelayBetweenShots(2000);
			// use Quake3 railgun materials
			//if(railMats == 0) {
			//	railMats = new railgunAttackMaterials_s;
			//}
			//railMats->setupQuake3();
		} else if(!_stricmp(value,"WP_GRENADE_LAUNCHER")) {
			q3WeaponType = EQ3WPN_GRENADE_LAUNCHER;
			this->setDelayBetweenShots(800);
		} else if(!_stricmp(value,"WP_MACHINEGUN")) {
			q3WeaponType = EQ3WPN_MACHINEGUN;
			this->setDelayBetweenShots(100);
		} else if(!_stricmp(value,"WP_LIGHTNING")) {
			q3WeaponType = EQ3WPN_LIGHTNING;
			this->setDelayBetweenShots(50);
		} else if(!_stricmp(value,"WP_GAUNTLET")) {
			q3WeaponType = EQ3WPN_GAUNTLET;
			this->setDelayBetweenShots(400);
		} else if(!_stricmp(value,"WP_BFG")) {
			q3WeaponType = EQ3WPN_BFG;
			this->setDelayBetweenShots(200);
		} else if(!_stricmp(value,"WP_GRAPPLING_HOOK")) {
			q3WeaponType = EQ3WPN_GRAPPLING_HOOK;
			this->setDelayBetweenShots(400);
		} else if(!_stricmp(value,"WP_NAILGUN")) {
			q3WeaponType = EQ3WPN_NAILGUN;
			this->setDelayBetweenShots(1000);
		} else if(!_stricmp(value,"WP_PROX_LAUNCHER")) {
			q3WeaponType = EQ3WPN_PROX_LAUNCHER;
			this->setDelayBetweenShots(800);
		} else if(!_stricmp(value,"WP_CHAINGUN")) {
			q3WeaponType = EQ3WPN_CHAINGUN;
			this->setDelayBetweenShots(30);
		}	
	} else {
		Weapon::setKeyValue(key,value);
	}
}

void Q3Weapon::runFrame() {
	if(body) {
		if(g_q3WeaponsPhysics.getInt() == 0) {
			destroyPhysicsObject();
		}
	}
	Weapon::runFrame();
}
void Q3Weapon::doWeaponAttack() {
	if(owner == 0)
		return;
	vec3_c forward = owner->getViewAngles().getForward();
	vec3_c eye = owner->getEyePos();
	const char *fireSound = 0;
	switch(q3WeaponType) {
		case EQ3WPN_PLASMAGUN: fireSound = "sound/weapons/plasma/hyprbf1a.wav"; break;
		case EQ3WPN_ROCKETLAUNCHER: fireSound = "sound/weapons/rocket/rocklf1a.wav"; break;
		case EQ3WPN_SHOTGUN: fireSound = "sound/weapons/shotgun/sshotf1b.wav"; break;
		case EQ3WPN_MACHINEGUN: fireSound = "sound/weapons/machinegun/machgf1b.wav"; break;
		case EQ3WPN_CHAINGUN: fireSound = "sound/weapons/vulcan/vulcanf1b.wav"; break;
		case EQ3WPN_LIGHTNING: fireSound = "sound/weapons/lightning/lg_fire.wav"; break;
		case EQ3WPN_GAUNTLET: fireSound = "sound/weapons/melee/fstatck.wav"; break;
		case EQ3WPN_RAILGUN: fireSound = "sound/weapons/railgun/railgf1a.wav"; break;
		case EQ3WPN_GRENADE_LAUNCHER: fireSound = "sound/weapons/grenade/grenlf1a.wav"; break;
		case EQ3WPN_PROX_LAUNCHER: fireSound = "sound/weapons/proxmine/wstbfire.wav"; break;
		case EQ3WPN_BFG: fireSound = "sound/weapons/bfg/bfg_fire.wav"; break;
		case EQ3WPN_NAILGUN: fireSound = "sound/weapons/nailgun/wnalfire.wav"; break;
		default: break;
	}
	G_StartSound(fireSound,owner,0,SND_CHAN_WEAPON);
	if(g_printQ3WeaponAttacks.getInt()) {
		g_core->Print("Q3Weapon::doWeaponAttack: %s (type %i) fired by %s at %i\n",getClassName(),int(q3WeaponType),owner->getNetName(),g_time);
	}
	if(q3WeaponType == EQ3WPN_PLASMAGUN) {
		Projectile *plasma = new Projectile_Plasma;
		plasma->setOrigin(eye+forward*32);
		plasma->setLinearVelocity(forward*2000.f);
	} else if(q3WeaponType == EQ3WPN_ROCKETLAUNCHER) {
		Projectile *rocket = new Projectile_Rocket;
		rocket->setOrigin(eye+forward*32);
		rocket->setLinearVelocity(forward*900.f);
	} else if(q3WeaponType == EQ3WPN_SHOTGUN) {
		// Quake3: 11 pellets, 10 damage each
		G_MultiBulletAttack(eye, forward, owner, 11, 5, 100, 0, 10);
	} else if(q3WeaponType == EQ3WPN_MACHINEGUN || q3WeaponType == EQ3WPN_CHAINGUN) {
		// Quake3 machinegun: 7 damage (team games use 5), small spread
		G_MultiBulletAttack(eye, forward, owner, 1, 2, 100, 0, 7, "gfx/misc/tracer");
	} else if(q3WeaponType == EQ3WPN_LIGHTNING) {
		// lightning gun is a short continuous hitscan beam
		G_BulletAttack(eye, forward, owner, 0, 8, 768.f);
	} else if(q3WeaponType == EQ3WPN_GAUNTLET) {
		// melee range
		G_BulletAttack(eye, forward, owner, 0, 50, 32.f);
	} else if(q3WeaponType == EQ3WPN_RAILGUN) {
		G_RailGunAttack(eye, forward, owner, railMats);
	} else if(q3WeaponType == EQ3WPN_GRENADE_LAUNCHER || q3WeaponType == EQ3WPN_PROX_LAUNCHER) {
		Projectile *grenade = new Projectile_Grenade;
		grenade->initRigidBodyPhysics();
		grenade->setOrigin(eye+forward*32);
		// grenades are thrown slightly upwards
		vec3_c dir = forward;
		dir.z += 0.2f;
		dir.normalize();
		grenade->setLinearVelocity(dir*700.f);
	} else if(q3WeaponType == EQ3WPN_BFG) {
		Projectile *bfg = new Projectile_BFG;
		bfg->setOrigin(eye+forward*32);
		bfg->setLinearVelocity(forward*2000.f);
	} else if(q3WeaponType == EQ3WPN_NAILGUN) {
		// Team Arena nailgun: 15 nails with big spread
		G_MultiBulletAttack(eye, forward, owner, 15, 15, 100, 0, 20);
	}
	// grappling hook is not implemented
}
