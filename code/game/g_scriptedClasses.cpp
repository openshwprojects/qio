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
// g_scriptedClasses.cpp
#include "g_local.h"
#include "g_scriptedClasses.h"
#include <api/coreAPI.h>
#include <shared/hashTableTemplate.h>

static hashTableTemplateExt_c<scriptedClass_c> g_scriptedClasses;

const scriptedClass_c *G_FindScriptedClassDef(const char *className) {
	return g_scriptedClasses.getEntry(className);
}
u32 G_GetNumKnownScriptedClassDefs() {
	return g_scriptedClasses.size();
}

// Scripted classes are classes defined by data (key/value lists on top of a C++ base class).
// Quake3 items used to be loaded here from a C-like copy of bg_itemlist
// (srcItemDefs/quake3Items.c); they are C++ classes now (ItemClasses.cpp, WeaponClasses.cpp).
void G_InitScriptedClasses() {

}
void G_ShutdownScriptedClasses() {
	for(u32 i = 0; i < g_scriptedClasses.size(); i++) {
		delete g_scriptedClasses[i];
	}
	g_scriptedClasses.clear();
}
