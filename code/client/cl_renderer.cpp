/*
============================================================================
Copyright (C) 2012-2014 V.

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
// cl_renderer.cpp - renderer module access

#include "client.h"
#include <api/iFaceMgrAPI.h>
#include <api/moduleManagerAPI.h>
#include <api/rAPI.h>
#include <api/coreAPI.h>

#include <shared/str.h>
#include <shared/startupProfile.h>

static moduleAPI_i *cl_rendererDLL = 0;
static moduleAPI_i *cl_rendererBackEndDLL = 0;
rAPI_i *rf;

int CL_ScaledMilliseconds(void) {
	return Sys_Milliseconds()*com_timescale->value;
}

static str CL_ResolveBackEndModuleName(const char *rawName) {
	if (rawName == 0 || rawName[0] == 0) {
		return "backendGL";
	}
	if (!stricmp(rawName, "GL") || !stricmp(rawName, "OpenGL")) {
		return "backendGL";
	}
	if (!stricmp(rawName, "DX9") || !stricmp(rawName, "D3D9")) {
		return "backendDX9";
	}
	if (!stricmp(rawName, "DX10") || !stricmp(rawName, "D3D10")) {
		return "backendDX10";
	}
	if (!stricmp(rawName, "DX11") || !stricmp(rawName, "D3D11")) {
		return "backendDX11";
	}
	if (!stricmp(rawName, "Vulkan") || !stricmp(rawName, "Vulcan") || !stricmp(rawName, "VK")) {
		return "backendVulkan";
	}
	if (!stricmp(rawName, "Metal") || !stricmp(rawName, "MTL")) {
		return "backendMetal";
	}
	if (!stricmp(rawName, "NULL") || !stricmp(rawName, "None")) {
		return "backendNULL";
	}
	str backEndModuleName = "backend";
	backEndModuleName.append(rawName);
	return backEndModuleName;
}

/*
============
CL_InitRef
============
*/
void CL_InitRef() {
	QIO_PROFILE_SCOPE("CL_InitRef", Sys_Milliseconds);
	// new renderer initialization
	Com_Printf( "----- Initializing Renderer BackEnd DLL ----\n" );
	if ( cl_rendererBackEndDLL ) {
		Com_Error (ERR_FATAL, "Renderer BackEnd DLL already loaded!" );
	}
	str backEndModuleName = CL_ResolveBackEndModuleName(cl_r_backEnd ? cl_r_backEnd->string : "GL");
	QIO_PROFILE_CALL("CL_LoadRendererBackEndDLL", Sys_Milliseconds, cl_rendererBackEndDLL = g_moduleMgr->load(backEndModuleName));
	if ( !cl_rendererBackEndDLL ) {
		g_core->RedWarning("Failed to initialize renderer backend \"%s\"\n", cl_r_backEnd ? cl_r_backEnd->string : "GL");
		g_core->Print("Trying to load GL backend instead...\n");
		cl_rendererBackEndDLL = g_moduleMgr->load("backendGL");
		if ( !cl_rendererBackEndDLL ) {
			Com_Error (ERR_FATAL, "Couldn't load renderer backend DLL" );
		}
	}

	Com_Printf( "----- Initializing Renderer DLL ----\n" );
	if ( cl_rendererDLL ) {
		Com_Error (ERR_FATAL, "Renderer DLL already loaded!" );
	}
	QIO_PROFILE_CALL("CL_LoadRendererDLL", Sys_Milliseconds, cl_rendererDLL = g_moduleMgr->load("renderer"));
	if ( !cl_rendererDLL ) {
		Com_Error (ERR_FATAL, "Couldn't load renderer DLL" );
	}
	g_iFaceMan->registerIFaceUser(&rf,RENDERER_API_IDENTSTR);
	Com_Printf( "-------------------------------\n");

	// unpause so the cgame definately gets a snapshot and renders a frame
	Cvar_Set( "cl_paused", "0" );
}

/*
============
CL_ShutdownRef
============
*/
void CL_ShutdownRef() {
	QIO_PROFILE_SCOPE("CL_ShutdownRef", Sys_Milliseconds);
	if ( !cl_rendererDLL ) {
		return;
	}
	rf->shutdown( true );
	// first unload frontend
	g_moduleMgr->unload(&cl_rendererDLL);
	// and then backend
	g_moduleMgr->unload(&cl_rendererBackEndDLL);
}

/*
============
CL_InitRenderer
============
*/
void CL_InitRenderer() {
	QIO_PROFILE_SCOPE("CL_InitRenderer", Sys_Milliseconds);
	QIO_PROFILE_CALL("CL_RendererInit", Sys_Milliseconds, rf->init());

	// load character sets
	QIO_PROFILE_CALL("CL_RegisterBigcharsMaterial", Sys_Milliseconds, cls.charSetShader = rf->registerMaterial("gfx/2d/bigchars"));
	QIO_PROFILE_CALL("CL_RegisterWhiteMaterial", Sys_Milliseconds, cls.whiteShader = rf->registerMaterial("(1 1 1)"));
	// Defer heavy 3-layer console background decode until the drop-down console is actually drawn.
	cls.consoleShader = 0;
}
