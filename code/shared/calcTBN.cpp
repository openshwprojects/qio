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
// calcTBN.cpp
#include <math/vec3.h>
#include <math/vec2.h>
#include <math.h>

void R_CalcTBN(const vec3_c &v0, const vec3_c &v1, const vec3_c &v2,
	const vec2_c &st0, const vec2_c &st1, const vec2_c &st2,
	vec3_c &outNorm, vec3_c &outTan, vec3_c &outBin) {

	const float dx1 = v1.x - v0.x;
	const float dy1 = v1.y - v0.y;
	const float dz1 = v1.z - v0.z;

	const float dx2 = v2.x - v0.x;
	const float dy2 = v2.y - v0.y;
	const float dz2 = v2.z - v0.z;

	// outNorm = normalize((v2 - v0) x (v1 - v0))
	outNorm.x = dy2 * dz1 - dz2 * dy1;
	outNorm.y = dz2 * dx1 - dx2 * dz1;
	outNorm.z = dx2 * dy1 - dy2 * dx1;
	outNorm.normalizeFast();

	const float du1 = st1.x - st0.x;
	const float dv1 = st1.y - st0.y;
	const float du2 = st2.x - st0.x;
	const float dv2 = st2.y - st0.y;

	// UV determinant (cp[0] = du1 * dv2 - dv1 * du2), computed once instead of 3 cross products + 6 divisions
	const float det = du1 * dv2 - dv1 * du2;
	vec3_c tangent(0.0f, 0.0f, 0.0f);
	vec3_c binormal(0.0f, 0.0f, 0.0f);
	if(fabsf(det) > 1e-5f) {
		const float invDet = 1.0f / det;
		tangent.x  = (dx1 * dv2 - dx2 * dv1) * invDet;
		tangent.y  = (dy1 * dv2 - dy2 * dv1) * invDet;
		tangent.z  = (dz1 * dv2 - dz2 * dv1) * invDet;
		binormal.x = (dx2 * du1 - dx1 * du2) * invDet;
		binormal.y = (dy2 * du1 - dy1 * du2) * invDet;
		binormal.z = (dz2 * du1 - dz1 * du2) * invDet;
	}

	tangent.normalizeFast();
	binormal.normalizeFast();

	vec3_c normal;
	normal.crossProduct(tangent, binormal);
	normal.normalizeFast();

	// Gram-Schmidt orthogonalization B = N x T
	outBin.crossProduct(normal, tangent);
	outTan = tangent;
}
