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
#include "g_local.h"
#include "classes/BaseEntity.h"
#include "classes/AI_RTCW_Base.h"
#include "classes/Player.h"
#include <shared/wolfScript.h>
#include <api/coreAPI.h>
#include <api/vfsAPI.h>
#include <shared/autoCmd.h>
#include <shared/autoCvar.h>

static aCvar_c g_printScriptEvents("g_printScriptEvents","0");

// maps/<map>.script (entities by scriptname) and maps/<map>.ai (characters by ainame)
static wsScript_c *g_script = 0;
static wsScript_c *g_aiScript = 0;
static int g_globalAccums[8];
struct wsPendingEvent_s {
	int time;
	int entNum;
	str aiName;
	str eventName;
};
static arraySTD_c<wsPendingEvent_s> g_pendingEvents;

int *G_WolfScript_GetGlobalAccums() {
	return g_globalAccums;
}
void G_InitWolfScripts(const char *mapName) {
	delete g_script;
	delete g_aiScript;
	g_script = new wsScript_c;
	g_aiScript = new wsScript_c;
	g_pendingEvents.clear();
	for(u32 i = 0; i < 8; i++)
		g_globalAccums[i] = 0;
	str fixed = "maps/";
	fixed.append(mapName);
	fixed.setExtension("script");
	if(g_vfs->FS_FileExists(fixed) && g_script->loadScriptFile(fixed) == false) {
		g_core->Print("G_InitWolfScripts: loaded Wolf script file %s\n",fixed.c_str());
	}
	fixed.setExtension("ai");
	if(g_vfs->FS_FileExists(fixed) && g_aiScript->loadScriptFile(fixed) == false) {
		g_core->Print("G_InitWolfScripts: loaded Wolf AI script file %s\n",fixed.c_str());
	}
}
// RTCW characters (by ainame) and players ("player")
void G_GetEntitiesWithAIName(const char *aiName, arraySTD_c<BaseEntity*> &out) {
	for(u32 i = 0; i < g_numEdicts; i++) {
		edict_s *ed = &g_entities[i];
		if(ed->s == 0 || ed->ent == 0)
			continue;
		if(i < MAX_CLIENTS) {
			if(!_stricmp(aiName,"player"))
				out.push_back(ed->ent);
			continue;
		}
		AI_RTCW_Base *ai = dynamic_cast<AI_RTCW_Base*>(ed->ent);
		if(ai && !_stricmp(ai->getAIName(),aiName))
			out.push_back(ai);
	}
}
bool G_WolfScript_StartAIEvent(BaseEntity *ent, const char *aiName, const char *eventName, const char *param, bool bRunNow) {
	if(g_aiScript == 0 || ent == 0 || aiName == 0 || aiName[0] == 0)
		return false;
	const wsEntity_c *e = g_aiScript->findEntity(aiName);
	if(e == 0)
		return false;
	const wsScriptBlock_c *b = 0;
	if(!_stricmp(eventName,"spawn")) {
		b = e->getSpawnScript();
	} else {
		if(param && param[0]) {
			// "enemysight player", "statechange relaxed alert"
			str full = eventName;
			full.append(" ");
			full.append(param);
			b = e->findEvent(full);
		}
		if(b == 0) {
			b = e->findEvent(eventName);
		}
	}
	if(b == 0)
		return false;
	if(g_printScriptEvents.getInt()) {
		g_core->Print("G_WolfScript_StartAIEvent: %s: %s %s at %i\n",aiName,eventName,param ? param : "",g_time);
	}
	ent->startWolfScript(b,bRunNow);
	return bRunNow && ent->wasWolfScriptActionDenied();
}
void G_WolfScript_ApplyAIAttributes(BaseEntity *ent, const char *aiName) {
	if(g_aiScript == 0 || ent == 0 || aiName == 0 || aiName[0] == 0)
		return;
	const wsEntity_c *e = g_aiScript->findEntity(aiName);
	if(e == 0)
		return;
	const wsScriptBlock_c *b = e->findEvent("attributes");
	if(b == 0)
		return;
	for(u32 i = 0; i < b->getNumStatements(); i++) {
		str txt = b->getStatement(i)->getText();
		str key;
		const char *p = txt.getToken(key);
		str args = p ? p : "";
		args.stripTrailing(" \n\r\t");
		ent->executeWolfScriptCommand(key,args);
	}
}
void G_WolfScript_OnPlayerSpawn(BaseEntity *player) {
	G_WolfScript_StartAIEvent(player,"player","spawn",0,false);
	// "playerstart" runs after the spawn block (which usually has no waits)
	wsPendingEvent_s ev;
	ev.time = g_time + 100;
	ev.entNum = player->getEntNum();
	ev.aiName = "player";
	ev.eventName = "playerstart";
	g_pendingEvents.push_back(ev);
}
void G_WolfScript_RunFrame() {
	for(int i = 0; i < g_pendingEvents.size(); i++) {
		wsPendingEvent_s &ev = g_pendingEvents[i];
		if(ev.time > g_time)
			continue;
		BaseEntity *e = (ev.entNum >= 0 && ev.entNum < MAX_GENTITIES) ? g_entities[ev.entNum].ent : 0;
		if(e) {
			G_WolfScript_StartAIEvent(e,ev.aiName,ev.eventName);
		}
		g_pendingEvents.erase(i);
		i--;
	}
}
void G_WolfScript_AlertEntity(const char *targetName, BaseEntity *activator) {
	arraySTD_c<BaseEntity*> ents;
	G_GetEntitiesWithTargetName(targetName,ents);
	if(ents.size() == 0) {
		g_core->RedWarning("alertentity: no entity with targetname %s\n",targetName);
		return;
	}
	for(u32 i = 0; i < ents.size(); i++) {
		ents[i]->triggerBy(activator,activator);
	}
}
/*
This will start a scriptblock with specified label on all entities with the scriptName.
Example:

my_mover
{
	trigger myLabel
	{
		print "Hello world"
		wait 100	
		gotomarker my_marker 10 wait
		print "I have arrived!"
		wait 100	
		gotomarker other_marker 10 wait
		print "Move finished!"
	}
}

This script can be started from within a code by using:

G_WolfScript_StartScript("my_mover","myLabel");

It will be started on every entity which has scriptName set to "my_mover".

*/
void G_WolfScript_StartScript(const char *scriptName, const char *labelName) {
	bool bFound = false;
	// .script entities (scriptname key)
	const wsEntity_c *e = g_script ? g_script->findEntity(scriptName) : 0;
	if(e) {
		const wsScriptBlock_c *b = e->findLabel(labelName);
		if(b) {
			bFound = true;
			arraySTD_c<BaseEntity *> ents;
			G_GetEntitiesWithScriptName(scriptName,ents);
			for(u32 i = 0; i < ents.size(); i++) {
				ents[i]->startWolfScript(b);
			}
		}
	}
	// .ai characters (ainame) and "player"
	e = g_aiScript ? g_aiScript->findEntity(scriptName) : 0;
	if(e) {
		const wsScriptBlock_c *b = e->findLabel(labelName);
		if(b) {
			bFound = true;
			arraySTD_c<BaseEntity *> ents;
			G_GetEntitiesWithAIName(scriptName,ents);
			for(u32 i = 0; i < ents.size(); i++) {
				ents[i]->startWolfScript(b);
			}
		}
	}
	if(bFound == false) {
		g_core->RedWarning("G_WolfScript_StartScript: no trigger %s in script %s\n",labelName,scriptName);
	}
}
void G_WolfScript_StartScript_Spawn(const char *scriptName) {
	arraySTD_c<BaseEntity *> ents;
	G_GetEntitiesWithScriptName(scriptName,ents);
	for(u32 i = 0; i < ents.size(); i++) {
		G_WolfScript_StartSpawnScript(ents[i]);
	}
}
void G_WolfScript_StartSpawnScript(BaseEntity *ent) {
	const char *scriptName = ent->getScriptName();
	if(g_script == 0 || scriptName == 0 || scriptName[0] == 0)
		return;
	const wsEntity_c *e = g_script->findEntity(scriptName);
	if(e == 0)
		return;
	const wsScriptBlock_c *b = e->getSpawnScript();
	if(b == 0)
		return;
	// wait for the next frame, other entities might be not spawned yet
	ent->startWolfScript(b,false);
}

// debug commands
// wolfscript_trigger <scriptname|ainame|player> <label>
static void G_WolfScript_Trigger_f() {
	if(g_core->Argc() < 3) {
		g_core->Print("usage: wolfscript_trigger <scriptname|ainame|player> <label>\n");
		return;
	}
	G_WolfScript_StartScript(g_core->Argv(1),g_core->Argv(2));
}
static aCmd_c wolfscript_trigger("wolfscript_trigger",G_WolfScript_Trigger_f);
// wolfscript_alertentity <targetname>
static void G_WolfScript_AlertEntity_f() {
	if(g_core->Argc() < 2) {
		g_core->Print("usage: wolfscript_alertentity <targetname>\n");
		return;
	}
	G_WolfScript_AlertEntity(g_core->Argv(1),G_GetPlayer(0));
}
static aCmd_c wolfscript_alertentity("wolfscript_alertentity",G_WolfScript_AlertEntity_f);
