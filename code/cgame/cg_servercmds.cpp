/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.
Copyright (C) 2012-2013 V.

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
// cg_servercmds.c -- reliably sequenced text commands sent by the server
// these are processed at snapshot transition time, so there will definately
// be a valid snapshot this frame

#include "cg_local.h"
#include "cg_entities.h"
#include <api/clientAPI.h>
#include <api/cmAPI.h>
#include <api/rAPI.h>
#include <api/vfsAPI.h>
#include <api/materialSystemAPI.h>
#include <api/declManagerAPI.h>
#include <api/coreAPI.h>
#include <shared/str.h>
#include <shared/infoString.h>


/*
================
CG_ParseServerinfo

This is called explicitly when the gamestate is first received,
and whenever the server updates any serverinfo flagged cvars
================
*/
void CG_ParseServerinfo() {
	const char	*info;
	const char	*mapName;

	info = CG_ConfigString( CS_SERVERINFO );

	mapName = Info_ValueForKey( info, "mapname" );
	// NOTE: the order matters here! .map should always be last, 
	// because .map file is somtimes present for .bsp files and such.
	const char *supportedExtensions[] = { "bsp", "d3dbsp", "proc", "procb", "map" };
	// fix and format the world map name
	for(u32 i = 0; i < sizeof(supportedExtensions)/sizeof(supportedExtensions[0]); i++) {
		str fixed = "maps/";
		fixed.append(mapName);
		fixed.append(".");
		fixed.append(supportedExtensions[i]);

		if(g_vfs->FS_FileExists(fixed)) {
			strcpy(cgs.mapname,fixed);
			return;
		}
	}
	g_core->RedWarning("CG_ParseServerInfo: failed to find world map file for mapname %s\n",mapName);
}


/*
================
CG_ConfigStringModified

================
*/
static void CG_ConfigStringModified() {
	const char	*str;
	int		num;

	num = atoi( CG_Argv( 1 ) );

	// get the gamestate from the client system, which will have the
	// new configstring already integrated
	g_client->GetGameState( &cgs.gameState );

	// look up the individual string that was modified
	str = CG_ConfigString( num );

	// do something with it if necessary
	if ( num == CS_SERVERINFO ) {
		CG_ParseServerinfo();
	} else if(num == CS_WORLD_SKYMATERIAL) {
		rf->setSkyMaterial(str);
	} else if(num == CS_WORLD_WATERLEVEL) {
		rf->setWaterLevel(str);
	} else if(num == CS_WORLD_FARPLANE) {
		cg.farPlane = atof(str);
	} else if(num == CS_MUSIC) {
		CG_SetMusic(str);
	} else if ( num >= CS_MODELS && num < CS_MODELS+MAX_MODELS ) {
		cgs.gameModels[ num-CS_MODELS ] = rf->registerModel( str );
	} else if ( num >= CS_ANIMATIONS && num < CS_ANIMATIONS+MAX_ANIMATIONS ) {
		cgs.gameAnims[ num-CS_ANIMATIONS ] = rf->registerAnimation_getAPI( str );
	} else if ( num >= CS_RAGDOLLDEFSS && num < CS_RAGDOLLDEFSS+MAX_RAGDOLLDEFS ) {
		cgs.gameAFs[ num-CS_RAGDOLLDEFSS ] = g_declMgr->registerAFDecl( str );
	} else if ( num >= CS_COLLMODELS && num < CS_MODELS+MAX_MODELS ) {
		cgs.gameCollModels[ num-CS_COLLMODELS ] = cm->registerModel( str );
	} else if ( num >= CS_SOUNDS && num < CS_SOUNDS+MAX_SOUNDS ) {
		CG_RegisterSound(num-CS_SOUNDS,str);
	} else if ( num >= CS_SKINS && num < CS_SKINS+MAX_SKINS ) {
		//cgs.gameSkins[ num-CS_SKINS] = rf->registerSkin(str);
	} else if ( num >= CS_MATERIALS && num < CS_MATERIALS+MAX_MATERIALS ) {
		cgs.gameMaterials[ num-CS_MATERIALS] = rf->registerMaterial(str);
	}
}

/*
===============
CG_MapRestart

The server has issued a map_restart, so the next snapshot
is completely new and should not be interpolated to.

A tournement restart will clear everything, but doesn't
require a reload of all the media
===============
*/
static void CG_MapRestart() {


//	cg.mapRestart = true;



}

#include <shared/trace.h>
#include <shared/autoCvar.h>
#include <api/rEntityAPI.h>
#include <shared/cgMessage.h>

aCvar_c cg_debugDrawBulletAttack("cg_debugDrawBulletAttack","0");
aCvar_c cg_printCGMessages("cg_printCGMessages","0");
aCvar_c cg_bulletTracerWidth("cg_bulletTracerWidth","1.5");
aCvar_c cg_bulletTracerLife("cg_bulletTracerLife","60");

// adds decal on world or entity surface hit by trace
static void CG_AddDecalForTrace(const trace_c &tr, float radius, mtrAPI_i *decalMaterial, const char *debugName) {
	cgEntity_c *hit = tr.getHitCGEntity();
	if(hit == 0 || hit == &cg_entities[ENTITYNUM_WORLD]) {
		if(cg_printCGMessages.getInt()) {
			CG_Printf("%s: hit world at %f %f %f\n",debugName,tr.getHitPos().x,tr.getHitPos().y,tr.getHitPos().z);
		}
		if(cg_debugDrawBulletAttack.getInt()) {
			rf->addDebugLine(tr.getHitPos(),tr.getHitPos() + radius * tr.getHitPlaneNormal(),vec3_c(1,0,0),5.f);
		}
		rf->addWorldMapDecal(tr.getHitPos(),tr.getHitPlaneNormal(),radius,decalMaterial);
		return;
	}
	if(cg_printCGMessages.getInt()) {
		CG_Printf("%s: hit entity %i\n",debugName,int(hit - cg_entities));
	}
	if(hit->getRenderEntity()) {
		hit->getRenderEntity()->addDecalWorldSpace(tr.getHitPos(),tr.getHitPlaneNormal(),radius,decalMaterial);
	}
}
// tracers of the local player start below the view, so they are visible
static vec3_c CG_GetTracerStart(const vec3_c &muzzle, int skipEntityNum) {
	if(skipEntityNum == cg.clientNum) {
		return muzzle - vec3_c(0,0,12);
	}
	return muzzle;
}
static void CG_ParseCGM_Bullet(cgMessageReader_c &m) {
	vec3_c muzzle, dir;
	m.readVec3(muzzle);
	m.readVec3(dir);
	int skipEntityNum = m.readShort();
	u32 numBullets = m.readByte();
	float spread = m.readFloat();
	float spreadDist = m.readFloat();
	float range = m.readFloat();
	unsigned int seed = m.readLong();
	char markMaterialName[256];
	char tracerMaterialName[256];
	m.readString(markMaterialName,sizeof(markMaterialName));
	m.readString(tracerMaterialName,sizeof(tracerMaterialName));
	if(m.hasError())
		return;
	mtrAPI_i *decalMaterial = markMaterialName[0] ? g_ms->registerMaterial(markMaterialName) : 0;
	mtrAPI_i *tracerMaterial = tracerMaterialName[0] ? g_ms->registerMaterial(tracerMaterialName) : 0;
	if(cg_printCGMessages.getInt()) {
		CG_Printf("CGM_BULLET: from %f %f %f, dir %f %f %f, %i bullets\n",muzzle.x,muzzle.y,muzzle.z,dir.x,dir.y,dir.z,numBullets);
	}
	for(u32 i = 0; i < numBullets; i++) {
		// same directions as on server
		vec3_c bulletDir = CGM_BulletSpreadDir(dir,spread,spreadDist,seed);
		trace_c tr;
		tr.setupRay(muzzle,muzzle + bulletDir * range);
		bool bHit = CG_RayTrace(tr,skipEntityNum);
		if(tracerMaterial) {
			vec3_c end = bHit ? tr.getHitPos() : (muzzle + bulletDir * range);
			CG_AddBulletTracer(CG_GetTracerStart(muzzle,skipEntityNum),end,cg_bulletTracerWidth.getFloat(),tracerMaterial,cg_bulletTracerLife.getInt());
		}
		if(bHit && decalMaterial) {
			CG_AddDecalForTrace(tr,8.f,decalMaterial,"CGM_BULLET");
		}
	}
}
static void CG_ParseCGM_Railgun(cgMessageReader_c &m) {
	vec3_c p, d;
	m.readVec3(p);
	m.readVec3(d);
	int skipEntityNum = m.readShort();
	char coreMaterialName[256];
	char discMaterialName[256];
	char explosionMaterialName[256];
	char decalMaterialName[256];
	m.readString(coreMaterialName,sizeof(coreMaterialName));
	m.readString(discMaterialName,sizeof(discMaterialName));
	m.readString(explosionMaterialName,sizeof(explosionMaterialName));
	m.readString(decalMaterialName,sizeof(decalMaterialName));
	if(m.hasError())
		return;
	if(cg_printCGMessages.getInt()) {
		CG_Printf("CGM_RAILGUN: from %f %f %f, dir %f %f %f\n",p.x,p.y,p.z,d.x,d.y,d.z);
	}
	trace_c tr;
	tr.setupRay(p,p + d*100000.f);
	if(CG_RayTrace(tr,skipEntityNum) == false) {
		return; // no hit
	}
	mtrAPI_i *coreMaterial = g_ms->registerMaterial(coreMaterialName);
	CG_AddBulletTracer(CG_GetTracerStart(tr.getStartPos(),skipEntityNum),tr.getHitPos(),32.f,coreMaterial,1000);
	mtrAPI_i *decalMaterial = g_ms->registerMaterial(decalMaterialName);
	CG_AddDecalForTrace(tr,32.f,decalMaterial,"CGM_RAILGUN");
}
static void CG_ParseCGM_Explosion(cgMessageReader_c &m) {
	vec3_c p;
	m.readVec3(p);
	float radius = m.readFloat();
	char matName[256];
	m.readString(matName,sizeof(matName));
	if(m.hasError())
		return;
	if(cg_printCGMessages.getInt()) {
		CG_Printf("CGM_EXPLOSION: at %f %f %f, radius %f, material %s\n",p.x,p.y,p.z,radius,matName);
	}
	rf->addExplosion(p,radius,matName);
}
void CG_CreateDecal(const vec3_c &p, const vec3_c &dir, float radius, const char *matName) {
	// project from a bit in front of the hit point along the direction
	trace_c tr;
	tr.setupRay(p - dir * 16.f,p + dir * 64.f);
	if(CG_RayTrace(tr,-1) == false) {
		if(cg_printCGMessages.getInt()) {
			CG_Printf("CG_CreateDecal: no hit\n");
		}
		return; // no hit
	}
	mtrAPI_i *decalMaterial = g_ms->registerMaterial(matName);
	CG_AddDecalForTrace(tr,radius,decalMaterial,"CG_CreateDecal");
}
static void CG_ParseCGM_Decal(cgMessageReader_c &m) {
	vec3_c p, d;
	m.readVec3(p);
	m.readVec3(d);
	float radius = m.readFloat();
	char matName[256];
	m.readString(matName,sizeof(matName));
	if(m.hasError())
		return;
	CG_CreateDecal(p,d,radius,matName);
}
static void CG_ParseCGM_MuzzleFlash(cgMessageReader_c &m) {
	float radius = m.readFloat();
	if(m.hasError())
		return;
	vec3_c p;
	// weapon_xreal_machinegun has "flash" bone
	if(CG_GetViewModelBonePos("flash",p) == false) {
		p = cg.refdefViewOrigin;
	}
	CG_CreateTempLight(p,radius,100);
}
// "cgm <hex>" server command - binary effect message (shared/cgMessage.h)
static void CG_ParseCGMessage() {
	cgMessageReader_c m;
	if(m.fromHex(CG_Argv(1)) == false) {
		CG_Printf("CG_ParseCGMessage: bad message\n");
		return;
	}
	int type = m.readByte();
	switch(type) {
		case CGM_BULLET:
			CG_ParseCGM_Bullet(m);
			break;
		case CGM_RAILGUN:
			CG_ParseCGM_Railgun(m);
			break;
		case CGM_EXPLOSION:
			CG_ParseCGM_Explosion(m);
			break;
		case CGM_DECAL:
			CG_ParseCGM_Decal(m);
			break;
		case CGM_MUZZLEFLASH:
			CG_ParseCGM_MuzzleFlash(m);
			break;
		case CGM_SOUND:
			CG_ParseCGM_Sound(m);
			break;
		default:
			CG_Printf("CG_ParseCGMessage: unknown message type %i\n",type);
			return;
	}
	if(m.hasError()) {
		CG_Printf("CG_ParseCGMessage: message type %i was too short\n",type);
	}
}


/*
=================
CG_ServerCommand

The string has been tokenized and can be retrieved with
Cmd_Argc() / Cmd_Argv()
=================
*/
static void CG_ServerCommand() {
	const char	*cmd;

	cmd = CG_Argv(0);

	if ( !cmd[0] ) {
		// server claimed the command
		return;
	}

	if ( !strcmp( cmd, "cs" ) ) {
		CG_ConfigStringModified();
		return;
	} else if ( !strcmp( cmd, "print" ) ) {
		CG_Printf( "%s", CG_Argv(1) );
		return;
	} else if ( !strcmp( cmd, "map_restart" ) ) {
		CG_MapRestart();
		return;
	} else if ( !strcmp( cmd, "cgm" ) ) {
		CG_ParseCGMessage();
		return;
	} else if( !strcmp( cmd, "chat" ) ) {
		char buff[8192];
		g_core->Args(buff,sizeof(buff));
		CG_AddChatMessage(buff);
		return;
	} else if( !strcmp( cmd, "stufftext" ) ) {
		char buff[8192];
		g_core->Args(buff,sizeof(buff));
		// MoHAA-style "stufftext" command - passes command text to console
		g_core->Cbuf_ExecuteText(EXEC_APPEND,buff);
		return;
	}

	CG_Printf( "Unknown client game command: %s\n", cmd );
}


/*
====================
CG_ExecuteNewServerCommands

Execute all of the server commands that were received along
with this this snapshot.
====================
*/
void CG_ExecuteNewServerCommands( int latestSequence ) {
	while ( cgs.serverCommandSequence < latestSequence ) {
		if ( g_client->GetServerCommand( ++cgs.serverCommandSequence ) ) {
			CG_ServerCommand();
		}
	}
}
