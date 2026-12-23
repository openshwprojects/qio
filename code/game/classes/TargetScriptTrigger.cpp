/*
============================================================================
Copyright (C) 2016 V.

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
// TargetScriptTrigger.cpp
#include "TargetScriptTrigger.h"
#include "../g_local.h"
#include <api/coreAPI.h>
#include <shared/autoCvar.h>

static aCvar_c g_printScriptTriggers("g_printScriptTriggers","0");

DEFINE_CLASS(TargetScriptTrigger, "BaseEntity");
DEFINE_CLASS_ALIAS(TargetScriptTrigger, target_script_trigger);
 
TargetScriptTrigger::TargetScriptTrigger() {

}
void TargetScriptTrigger::triggerBy(class BaseEntity *from, class BaseEntity *activator) {
	if(g_printScriptTriggers.getInt()) {
		g_core->Print("TargetScriptTrigger::triggerBy: scriptname '%s' ainame '%s' label '%s'\n",scriptName.c_str(),aiName.c_str(),target.c_str());
	}
	// RTCW: with "ainame" the label belongs to the player's .ai script
	if(aiName.length()) {
		G_WolfScript_StartScript("player",target);
	} else if(scriptName.length()) {
		G_WolfScript_StartScript(scriptName,target);
	}
	// RTCW also uses targets of this entity (entities with targetname == label)
	activateTargets(activator);
}
void TargetScriptTrigger::setKeyValue(const char *key, const char *value) {
	if(!stricmp(key,"target")) {
		target = value;
	} else if(!stricmp(key,"scriptname")) {
		scriptName = value;
	} else if(!stricmp(key,"ainame")) {
		aiName = value;
	}
	BaseEntity::setKeyValue(key,value);
}
void TargetScriptTrigger::postSpawn() {

}


