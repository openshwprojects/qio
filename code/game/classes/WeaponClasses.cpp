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
// WeaponClasses.cpp - Quake3 and RTCW weapon pickups, one class per map classname.
// Class names match the map classnames (class lookup is case insensitive).
// Weapon_MP40, Weapon_Panzerfaust and Weapon_Tesla have their own files.
#include "Q3Weapon.h"
#include "../g_local.h"
#include <api/vfsAPI.h>

// returns the first of the given files that exists in the mounted game data
static const char *G_FirstExistingModel(const char *a, const char *b = 0, const char *c = 0) {
	if(a && g_vfs->FS_FileExists(a))
		return a;
	if(b && g_vfs->FS_FileExists(b))
		return b;
	if(c && g_vfs->FS_FileExists(c))
		return c;
	return a;
}

//
// Quake3 (and Team Arena) weapons, fired by Q3Weapon::doWeaponAttack
//
#define QIO_Q3WEAPON_CLASS(className, giTag, model0, model1)					\
class className : public Q3Weapon {													\
public:																				\
	DECLARE_CLASS( className );														\
	className() {																	\
		setKeyValue("world_model",G_FirstExistingModel(model0,model1));				\
		setKeyValue("giTag",giTag);													\
		setKeyValue("bUseRModelToCreateDynamicCVXShape","1");						\
	}																				\
};																					\
DEFINE_CLASS(className, "Q3Weapon");

QIO_Q3WEAPON_CLASS(Weapon_Gauntlet, "WP_GAUNTLET", "models/weapons2/gauntlet/gauntlet.md3", 0)
QIO_Q3WEAPON_CLASS(Weapon_Shotgun, "WP_SHOTGUN", "models/weapons2/shotgun/shotgun.md3", 0)
QIO_Q3WEAPON_CLASS(Weapon_Machinegun, "WP_MACHINEGUN", "models/weapons2/machinegun/machinegun.md3", 0)
// RTCW also has weapon_grenadelauncher and weapon_rocketlauncher, with different models
QIO_Q3WEAPON_CLASS(Weapon_GrenadeLauncher, "WP_GRENADE_LAUNCHER", "models/weapons2/grenadel/grenadel.md3", "models/weapons2/grenade/grenade.mdc")
QIO_Q3WEAPON_CLASS(Weapon_RocketLauncher, "WP_ROCKET_LAUNCHER", "models/weapons2/rocketl/rocketl.md3", "models/weapons2/rocketl/rocketl.mdc")
QIO_Q3WEAPON_CLASS(Weapon_Lightning, "WP_LIGHTNING", "models/weapons2/lightning/lightning.md3", 0)
QIO_Q3WEAPON_CLASS(Weapon_Railgun, "WP_RAILGUN", "models/weapons2/railgun/railgun.md3", 0)
QIO_Q3WEAPON_CLASS(Weapon_Plasmagun, "WP_PLASMAGUN", "models/weapons2/plasma/plasma.md3", 0)
QIO_Q3WEAPON_CLASS(Weapon_BFG, "WP_BFG", "models/weapons2/bfg/bfg.md3", 0)
QIO_Q3WEAPON_CLASS(Weapon_GrapplingHook, "WP_GRAPPLING_HOOK", "models/weapons2/grapple/grapple.md3", 0)
QIO_Q3WEAPON_CLASS(Weapon_Nailgun, "WP_NAILGUN", "models/weapons/nailgun/nailgun.md3", 0)
QIO_Q3WEAPON_CLASS(Weapon_Prox_Launcher, "WP_PROX_LAUNCHER", "models/weapons/proxmine/proxmine.md3", 0)
QIO_Q3WEAPON_CLASS(Weapon_Chaingun, "WP_CHAINGUN", "models/weapons/vulcan/vulcan.md3", 0)

//
// RTCW weapons, hitscan by default (Weapon::doWeaponAttack)
//
// RTCW first person model: models/weapons2/luger/luger -> models/weapons2/luger/v_luger_hand.mdc
// (cgame attaches v_luger.mdc to its tag_weapon)
static void G_SetRTCWViewModel(Weapon *w, const char *worldModelBase) {
	str base = worldModelBase;
	const char *slash = strrchr(worldModelBase,'/');
	if(slash == 0)
		return;
	str dir = base;
	dir.capLen(slash - worldModelBase + 1);
	str hand = dir;
	hand.append("v_");
	hand.append(slash + 1);
	hand.append("_hand.mdc");
	if(g_vfs->FS_FileExists(hand)) {
		w->setKeyValue("model_view",hand);
	}
}
#define setRTCWViewModel(model) G_SetRTCWViewModel(this,model)
// knife and silencer are not heard by RTCW characters
static bool G_IsSilentRTCWWeapon(const char *model) {
	return strstr(model,"/knife") || strstr(model,"/silencer") || strstr(model,"/sten");
}
#define QIO_RTCWWEAPON_CLASS(className, model, delayMsec, clip, bAutoFire)		\
class className : public Weapon {													\
public:																				\
	DECLARE_CLASS( className );														\
	className() {																	\
		setKeyValue("world_model",G_FirstExistingModel(model ".mdc",model ".md3"));	\
		setRTCWViewModel(model);													\
		setDelayBetweenShots(delayMsec);											\
		setKeyValue("clipSize",#clip);												\
		setKeyValue("autoFire",bAutoFire ? "1" : "0");								\
		setSilent(G_IsSilentRTCWWeapon(model));										\
	}																				\
	virtual void postSpawn() {														\
		Weapon::postSpawn();														\
		dropToFloor(0.f);															\
	}																				\
};																					\
DEFINE_CLASS(className, "Weapon");

QIO_RTCWWEAPON_CLASS(Weapon_Knife, "models/weapons2/knife/knife", 400, 1, false)
QIO_RTCWWEAPON_CLASS(Weapon_Luger, "models/weapons2/luger/luger", 300, 8, false)
QIO_RTCWWEAPON_CLASS(Weapon_Colt, "models/weapons2/colt/colt", 300, 8, false)
QIO_RTCWWEAPON_CLASS(Weapon_Silencer, "models/weapons2/silencer/silencer", 300, 8, false)
QIO_RTCWWEAPON_CLASS(Weapon_Thompson, "models/weapons2/thompson/thompson", 85, 30, true)
QIO_RTCWWEAPON_CLASS(Weapon_Sten, "models/weapons2/sten/sten", 100, 32, true)
QIO_RTCWWEAPON_CLASS(Weapon_FG42, "models/weapons2/fg42/fg42", 100, 20, true)
QIO_RTCWWEAPON_CLASS(Weapon_MauserRifle, "models/weapons2/mauser/mauser", 1400, 10, false)
QIO_RTCWWEAPON_CLASS(Weapon_SniperScope, "models/weapons2/mauser/mauser", 1400, 10, false)
QIO_RTCWWEAPON_CLASS(Weapon_SnooperRifle, "models/weapons2/mauser/mauser", 1400, 10, false)
QIO_RTCWWEAPON_CLASS(Weapon_Venom, "models/weapons2/venom/venom", 50, 500, true)
QIO_RTCWWEAPON_CLASS(Weapon_Flamethrower, "models/weapons2/flamethrower/flamethrower", 50, 200, true)
QIO_RTCWWEAPON_CLASS(Weapon_Dynamite, "models/weapons2/dynamite/dynamite", 1000, 1, false)
