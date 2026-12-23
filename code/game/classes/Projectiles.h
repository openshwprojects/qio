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
// Projectiles.h - Quake3 projectiles, one class per projectile type
#ifndef __PROJECTILES_H__
#define __PROJECTILES_H__

#include "Projectile.h"

class Projectile_Plasma : public Projectile {
public:
	Projectile_Plasma();
	DECLARE_CLASS( Projectile_Plasma );
};
class Projectile_Rocket : public Projectile {
public:
	Projectile_Rocket();
	DECLARE_CLASS( Projectile_Rocket );
};
class Projectile_Grenade : public Projectile {
public:
	Projectile_Grenade();
	DECLARE_CLASS( Projectile_Grenade );
	virtual void postSpawn();
};
class Projectile_BFG : public Projectile {
public:
	Projectile_BFG();
	DECLARE_CLASS( Projectile_BFG );
};

// shooter_rocket, shooter_grenade, shooter_plasma: fire a projectile when triggered,
// towards the target entity or along the "angles" direction
class Shooter : public BaseEntity {
	// spread angle in degrees
	float randomSpread;
	// shooter_rocket, shooter_grenade or shooter_plasma
	str shooterType;
public:
	Shooter();
	DECLARE_CLASS( Shooter );
	virtual void setKeyValue(const char *key, const char *value);
	virtual void triggerBy(class BaseEntity *from, class BaseEntity *activator);
};

#endif // __PROJECTILES_H__
