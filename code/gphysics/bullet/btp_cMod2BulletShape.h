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
// btp_cMod2BulletShape.h
#ifndef __BTP_CMOD2BULLETSHAPE_H__
#define __BTP_CMOD2BULLETSHAPE_H__

class btConvexHullShape *BT_CModelHullToConvex(const class cmHull_i *h, const class vec3_c *ofs = 0, const class vec3_c *pScale = 0, bool deferPolyhedralFeatures = false);
// deferPolyhedralFeatures builds faces/edges on first use instead of immediately.
class btConvexHullShape *BT_ConvexHullShapeFromVerticesArray(const btAlignedObjectArray<btVector3> &vertices, bool deferPolyhedralFeatures = false);
void BT_ConvertVerticesArrayFromQioToBullet(btAlignedObjectArray<btVector3> &vertices);
btConvexHullShape *BT_CModelTriMeshToConvex(const class cmTriMesh_i *triMesh, const class vec3_c *ofs = 0, const class vec3_c *pScale = 0);
btCollisionShape *BT_CModelToBulletCollisionShape(const class cMod_i *cModel, bool bIsStatic, class vec3_c *extraCenterOfMassOffset = 0, const vec3_c *pScale = 0);
void BT_AddCModelToCompoundShape(btCompoundShape *compound, const class btTransform &localTrans, const class cMod_i *cmodel);
void BT_ShutdownCachedBvhs();

#endif // __BTP_CMOD2BULLETSHAPE_H__
