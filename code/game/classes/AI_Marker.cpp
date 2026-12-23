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
// AI_Marker.cpp - RTCW ai_marker: point (with angles) used by .ai scripts
// (runtomarker, walktomarker, facetargetangles). Found by targetname.
#include "BaseEntity.h"

class AI_Marker : public BaseEntity {
public:
	DECLARE_CLASS( AI_Marker );
};
// map classname ai_marker (class lookup is case insensitive)
DEFINE_CLASS(AI_Marker, "BaseEntity");
