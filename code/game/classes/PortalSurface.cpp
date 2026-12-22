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
// PortalSurface.cpp - Quake3 portal/mirror class

#include "PortalSurface.h"
#include "PortalCamera.h"
#include "../g_local.h"
#include <shared/entityType.h>
#include <math/aabb.h>

DEFINE_CLASS(PortalSurface, "BaseEntity");
DEFINE_CLASS_ALIAS(PortalSurface, misc_portal_surface);

PortalSurface::PortalSurface() {
	this->setEntityType(ET_PORTAL);
}
PortalSurface::~PortalSurface() {

}
void PortalSurface::getLocalBounds(aabb &out) const {
	out.fromHalfSize(64.f);
}
void PortalSurface::postSpawn2() {
	recalcABSBounds();
	link();
	if(!this->hasTarget()) {
		myEdict->s->animIndex = 0;
		myEdict->s->torsoAnim = 0;
		return;
	}
	BaseEntity *owner = G_FindFirstEntityWithTargetName(this->getTarget());
	if(owner == 0) {
		myEdict->s->animIndex = 0;
		myEdict->s->torsoAnim = 0;
		return;
	}
	vec3_c camOrigin = owner->getOrigin();
	vec3_c camDir;
	if(owner->hasTarget()) {
		BaseEntity *tgt = G_FindFirstEntityWithTargetName(owner->getTarget());
		if(tgt) {
			camDir = tgt->getOrigin() - camOrigin;
			if(camDir.lenSQ() > 1e-6f) {
				camDir.normalize();
			} else {
				camDir = owner->getAngles().getForward();
			}
		} else {
			camDir = owner->getAngles().getForward();
		}
	} else {
		camDir = owner->getAngles().getForward();
	}
	float roll = 0.f;
	int camFlags = 0;
	if(owner->hasClassName("PortalCamera") || owner->hasClassName("misc_portal_camera")) {
		PortalCamera *pc = (PortalCamera*)owner;
		roll = pc->getRoll();
		camFlags = pc->getPortalSpawnFlags();
	}
	myEdict->s->parentOffset = camOrigin;
	myEdict->s->localAttachmentAngles = camDir;
	myEdict->s->spotLightRadius = roll;
	// bit 0: has remote portal camera, bit 1: camera swing enabled (Q3 spawnflag 4 = noswing)
	myEdict->s->animIndex = 1 | ((camFlags & 4) ? 0 : 2);
	// Q3 misc_portal_camera: spawnflag 1 = slowrotate (25 deg/s), 2 = fastrotate (75 deg/s)
	myEdict->s->torsoAnim = (camFlags & 1) ? 25 : ((camFlags & 2) ? 75 : 0);
}
