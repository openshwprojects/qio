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
// FuncRotating.cpp
#include "FuncRotating.h"
#include "../g_local.h"
#include <shared/autoCvar.h>
#include <api/coreAPI.h>

DEFINE_CLASS(FuncRotating, "ModelEntity");
DEFINE_CLASS_ALIAS(FuncRotating, func_rotating);

static aCvar_c g_funcRotating_printOrientation("g_funcRotating_printOrientation","0");

FuncRotating::FuncRotating() {
	//bPhysicsBodyKinematic = true;
	bRigidBodyPhysicsEnabled = false;
	// HACK for q3dm0 rotating skeleton models!
	pvsBoundsSkinWidth = 96.f;
	rotateSpeed = 100.f;
	bAxisSetByKey = false;
	// default rotation axis
	rotationAxis = 1; // rotate around Z axis - yaw 
}

void FuncRotating::setKeyValue(const char *key, const char *value) {
	if(!_stricmp(key,"speed")) {
		rotateSpeed = (float)atof(value);
		if(rotateSpeed == 0.f) {
			rotateSpeed = 100.f;
		}
	} else if(!_stricmp(key,"x_axis")) {
		if(atoi(value)) {
			rotationAxis = 2;
			bAxisSetByKey = true;
		}
	} else if(!_stricmp(key,"y_axis")) {
		// "y_axis" "1" is used on Prey's maps/game/shuttlea.map
		int bYAxis = atoi(value);
		if(bYAxis) {
			rotationAxis = 0; // rotate around Y
			bAxisSetByKey = true;
		}
	} else {
		ModelEntity::setKeyValue(key,value);
		if(!_stricmp(key,"spawnflags") && !bAxisSetByKey) {
			if(this->spawnFlags & 4) {
				rotationAxis = 2; // Q3 X_AXIS -> roll
			} else if(this->spawnFlags & 8) {
				rotationAxis = 0; // Q3 Y_AXIS -> pitch
			} else {
				rotationAxis = 1; // default Z_AXIS -> yaw
			}
		}
	}
}
void FuncRotating::runFrame() {
	float curSpeed = this->rotateSpeed;
	float delta = curSpeed * g_frameTime;
	if(0) {
	float rotateSpeed = 10;
	float delta = rotateSpeed * g_frameTime;
	}
	vec3_c a = this->getAngles();
	// rotationAxis == 1 -> rotate around Z axis
	// rotationAxis == 0 -> rotate around Y axis
	a[rotationAxis] = fmodf(a[rotationAxis] + delta, 360.f);
	if(a[rotationAxis] < 0.f) {
		a[rotationAxis] += 360.f;
	}
	this->setAngles(a);

	if(g_funcRotating_printOrientation.getInt()) {
		g_core->Print("FuncRotating::runFrame(): pos %f %f %f rot %f %f %f\n",getOrigin().x,getOrigin().y,getOrigin().z,a.x,a.y,a.z);
	}
}

