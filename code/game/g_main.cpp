/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Qio source code.

Qio source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Qio source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Qio source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/
//

#include "g_local.h"
#include <protocol/configStrings.h>
#include <api/serverAPI.h>
#include <api/cvarAPI.h>
#include <api/coreAPI.h>
#include <api/vfsAPI.h>
#include <api/declManagerAPI.h>
#include <api/cmAPI.h>
#include "classes/BaseEntity.h"
#include "classes/World.h"
#include <shared/autoCvar.h>
#include <shared/autoCmd.h>
#include <shared/startupProfile.h>
#include "g_pathNodes.h"
#include "g_aas.h"
#include "mohScript.h"

static aCvar_c g_printEntityPositions("g_printEntityPositions","0");
static aCvar_c g_printModelEntityRenderModelNames("g_printModelEntityRenderModelNames","0");
static aCvar_c g_printEntityClasses("g_printModelEntityRenderModelNames","0");

u32 g_startTime = 0;
u32 g_time; // in msec
float g_frameTime; // in sec
int	g_frameTimeMs;
int g_previousTime;

edict_s	g_entities[MAX_GENTITIES];
u32 g_numEdicts = 0;

void G_InitGame( int levelTime, int randomSeed, int restart ) {
	QIO_PROFILE_SCOPE("G_InitGame", g_core->Milliseconds);
	char mapName[128];

	g_core->Print ("------- Game Initialization -------\n");
	g_core->Print ("gamename: %s\n", GAME_VERSION);
	g_core->Print ("gamedate: %s\n", __DATE__);

	srand( randomSeed );

	// init autoCvars
	AUTOCVAR_RegisterAutoCvars();
	// init autoCmds
	AUTOCMD_RegisterAutoConsoleCommands();

	// set some level globals
	g_time = levelTime;
	g_startTime = levelTime;

	// initialize all entities for this game
	memset( g_entities, 0, MAX_GENTITIES * sizeof(g_entities[0]) );

	// always leave room for the max number of clients,
	// even if they aren't all used, so numbers inside that
	// range are NEVER anything but clients
	g_numEdicts = MAX_CLIENTS;

//	for ( i=0 ; i<MAX_CLIENTS ; i++ ) {
////		g_entities[i].classname = "clientslot";
//	}

	//G_AnimationIndex("noanim");

	// make some data visible to connecting client
	g_server->SetConfigstring( CS_GAME_VERSION, GAME_VERSION );

	g_server->SetConfigstring( CS_LEVEL_START_TIME, va("%i", g_startTime ) );

	g_cvars->Cvar_Set( "g_gravity", "800" );

	g_cvars->Cvar_VariableStringBuffer("mapname",mapName,sizeof(mapName));

	QIO_PROFILE_CALL("G_InitScriptedClasses", g_core->Milliseconds, G_InitScriptedClasses());

	// init bullet physics library
	QIO_PROFILE_CALL("G_InitPhysicsEngine", g_core->Milliseconds, G_InitPhysicsEngine());
	// load ammoTypes list from .def files	
	QIO_PROFILE_CALL("G_InitAmmoTypes", g_core->Milliseconds, G_InitAmmoTypes());
	// init .st files manager (must be done before spawning entities)
	QIO_PROFILE_CALL("G_InitStateMachines", g_core->Milliseconds, G_InitStateMachines());
	// load map for Bullet
	QIO_PROFILE_CALL("G_LoadMap", g_core->Milliseconds, G_LoadMap(mapName));
	// init RTCW / ET scripts (must be done before spawning entities,
	// so spawn events can be called later)
	QIO_PROFILE_CALL("G_InitWolfScripts", g_core->Milliseconds, G_InitWolfScripts(mapName));
	// load map entities and spawn them
	QIO_PROFILE_CALL("G_SpawnMapEntities", g_core->Milliseconds, G_SpawnMapEntities(mapName));
	// init pathnodes
	QIO_PROFILE_CALL("G_InitPathnodesSystem", g_core->Milliseconds, G_InitPathnodesSystem());
	// load Quake3 / RTCW .aas navigation (if present)
	QIO_PROFILE_CALL("G_LoadAAS", g_core->Milliseconds, G_LoadAAS(mapName));
	// MoHAA level script (maps/<mapname>.scr); entities are spawned now, so it continues after "level waittill prespawn"
	QIO_PROFILE_CALL("G_MohScript_Init", g_core->Milliseconds, G_MohScript_Init(mapName));
	
#ifdef G_ENABLE_LUA_SCRIPTING
	QIO_PROFILE_CALL("G_InitLua", g_core->Milliseconds, G_InitLua());
#endif

	// Precache default player & FPS viewmodel in CS_MODELS so CG_Init loads their meshes/textures/shaders during the loading screen
	if(g_vfs) {
		if(g_vfs->FS_FileExists("models/julie_swamp.tik")) {
			G_RenderModelIndex("models/julie_swamp.tik");
		} else if(g_vfs->FS_FileExists("models/player/police1.tik")) {
			G_RenderModelIndex("models/player/police1.tik");
			if(g_vfs->FS_FileExists("models/player/police1_fps.tik")) {
				G_RenderModelIndex("models/player/police1_fps.tik");
			}
		} else if(g_vfs->FS_FileExists("models/player/shina/body.md5mesh")) {
			G_RenderModelIndex("models/player/shina/body.md5mesh");
		}
	}

	//wsScript_c test;
	//test.loadScriptFile("maps/escape1.script");
	g_core->Print ("-----------------------------------\n");
}

void G_ShutdownGame( int restart ) {
	g_core->Print ("==== ShutdownGame ====\n");
	// before entities are freed (prints the unsupported script command summary)
	G_MohScript_Shutdown();
	for(u32 i = 0; i < g_numEdicts; i++) {
		edict_s *e = &g_entities[i];
		if(e->s == 0)
			continue;
		//g_core->Print("G_ShutdownGame: freeing entity %i (phys %i)\n",i,e->ent->getRigidBody());
		delete e->ent;
		e->ent = 0;
	}
#ifdef G_ENABLE_LUA_SCRIPTING
	G_ShutdownLua();
#endif
	G_ShutdownPhysicsEngine();
	G_ShutdownScriptedClasses();
	G_ShutdownPathnodesSystem();
	G_ShutdownAAS();
	if(cm) {
		cm->freeAllModels();
	}
	if(g_declMgr) {
		g_declMgr->onGameShutdown();
	}
	AUTOCVAR_UnregisterAutoCvars();
	AUTOCMD_UnregisterAutoConsoleCommands();
}

void G_TestSafePtrs() {
	BaseEntity *ne = new BaseEntity;
	safePtr_c<BaseEntity> np = ne;
	delete ne;
	if(np.getPtr()) {
		g_core->DropError("G_TestSafePtrs: ERROR\n");
	}
	np = new BaseEntity;
	safePtr_c<BaseEntity> others[8];
	safePtr_c<BaseEntity> others2[8];
	for(u32 i = 0; i < 8; i++) {
		others[i] = np;
	}
	delete np;
	for(u32 i = 0; i < 8; i++) {
		if(others[i].getPtr()) {
			g_core->DropError("G_TestSafePtrs: ERROR\n");
		}
		if(others2[i].getPtr()) {
			g_core->DropError("G_TestSafePtrs: ERROR\n");
		}
	}
	for(u32 i = 0; i < 8; i++) {
		others[i] = new BaseEntity;
		np = others[i];
		others2[i] = np;
	}
	delete np;
	for(u32 i = 0; i < 8; i++) {
		if(others[i]) {
			delete others[i];
		}
	}
	for(u32 i = 0; i < 8; i++) {
		if(others[i].getPtr()) {
			g_core->DropError("G_TestSafePtrs: ERROR\n");
		}
		if(others2[i].getPtr()) {
			g_core->DropError("G_TestSafePtrs: ERROR\n");
		}
	}
}

void G_ProcessEntityEvents() {
	u32 c_numProcessedEvents = 0;
	edict_s	*ed = &g_entities[0];
	for(u32 i = 0; i < g_numEdicts; i++, ed++) {
		if(ed->s == 0) {
			// edict is not active
			continue;
		}
		if(ed->ent == 0) {
			continue;
		}
		c_numProcessedEvents += ed->ent->processPendingEvents();
	}
}

// print times of game frames slower than this (in msec), 0 = never
static aCvar_c g_printSlowFrames("g_printSlowFrames","0");

void G_RunFrame(int levelTime) {
	g_previousTime = g_time;
	g_time = levelTime;
	g_frameTimeMs = (g_time-g_previousTime);
	g_frameTime = (g_time-g_previousTime)*0.001f;

	//G_TestSafePtrs();

	int timeStart = g_core->Milliseconds();
	G_RunPhysics();
	int timePhysics = g_core->Milliseconds();
	G_ProcessEntityEvents();
	// RTCW scripts: delayed events ("playerstart")
	G_WolfScript_RunFrame();
	// aas_walkTo debug walker
	G_AAS_RunWalk();
	// MoHAA .scr threads
	G_MohScript_RunFrame();

	g_world.runWorldFrame();

	int timeScripts = g_core->Milliseconds();
	//
	// go through all allocated objects
	//
	edict_s	*ed = &g_entities[0];
	for (u32 i = 0; i < g_numEdicts; i++, ed++) {
		if (ed->s == 0) {
			// edict is not active
			continue;
		}
		// see if the entity number is correctly set (it should always be)
		if(ed->s->number != i) {
			g_core->RedWarning("G_RunFrame: fixing entity %i number\n",i);
			ed->s->number = i;
		}
		if (i < MAX_CLIENTS) {
			G_RunClient( ed );
			// RTCW .ai "player" script blocks
			if(ed->ent) {
				ed->ent->runWolfScript();
			}
			continue;
		}
		BaseEntity *e = ed->ent;

		if(g_printEntityPositions.getInt()) {
			g_core->Print("Entity %i (%s - %s) is at %f %f %f\n",e->getEntNum(),e->getClassName(),e->getRenderModelName(),e->getOrigin().x,e->getOrigin().y,e->getOrigin().z);
		}
		if(g_printModelEntityRenderModelNames.getInt()) {
			const char *modelName = e->getRenderModelName();
			if(modelName != 0 && modelName[0] != 0) {
				g_core->Print("Entity with model: %i (%s - %s) is at %f %f %f\n",e->getEntNum(),e->getClassName(),e->getRenderModelName(),e->getOrigin().x,e->getOrigin().y,e->getOrigin().z);
			}
		}
		if(g_printEntityClasses.getInt()) {
			g_core->Print("Entity: %i (%s - %s) is at %f %f %f\n",e->getEntNum(),e->getClassName(),e->getRenderModelName(),e->getOrigin().x,e->getOrigin().y,e->getOrigin().z);
		}
		e->runFrame();
		if(ed->ent == 0)
			continue; // fried during runFrame
		e->runWolfScript();
		if(ed->ent == 0)
			continue; // fried during runWolfScript
		e->runLuaFrameHandlers();
	}

	int timeEntities = g_core->Milliseconds();
	u32 numSearches, searchMsec;
	G_AAS_GetSearchStats(numSearches,searchMsec);
	if(g_printSlowFrames.getInt() > 0 && timeEntities - timeStart >= g_printSlowFrames.getInt()) {
		g_core->Print("G_RunFrame: %i ms at %i: physics %i, scripts %i, entities %i (%i path searches %i)\n",timeEntities-timeStart,g_time,
			timePhysics-timeStart,timeScripts-timePhysics,timeEntities-timeScripts,numSearches,searchMsec);
	}

	// perform final fixups on the players
	ed = &g_entities[0];
	for (u32 i = 0; i < MAX_CLIENTS; i++, ed++ ) {
		if (ed->s == 0) {
			// edict is not active
			continue;
		}
		ClientEndFrame( ed );
	}

}
