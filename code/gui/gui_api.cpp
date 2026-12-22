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
// gui_api.cpp - GUI API implementation (Ritual .urc + idTech3/RTCW .menu)
#include <api/iFaceMgrAPI.h>
#include <api/fontAPI.h>
#include <api/vfsAPI.h>
#include <api/cvarAPI.h>
#include <api/coreAPI.h>
#include <api/clientAPI.h>
#include <api/guiAPI.h>
#include <api/rAPI.h>
#include <api/modelLoaderDLLAPI.h>
#include <api/moduleManagerAPI.h>
#include <client/keyCodes.h>
#include <shared/autoCVar.h>
#include <shared/startupProfile.h>
#include "urc_mgr.h"

void GUI_AddConsoleCommands();
void GUI_RemoveConsoleCommands();

class guiAPIImpl_c : public guiAPI_i {
	urcMgr_c um;
	int mouseX, mouseY;
	bool triedDefaultMainMenu;

	void drawCursor() const {
		const float mx = (float)mouseX;
		const float my = (float)mouseY;
		const char *candidates[] = {
			um.getCursorMaterial(),
			"gfx/2d/mouse_cursor.tga",
			"ui/assets/3_cursor3",
			"menu/art/3_cursor2",
			0
		};
		for (int i = 0; candidates[i]; i++) {
			if (candidates[i][0] && rf->isMaterialOrImagePresent(candidates[i])) {
				rf->drawStretchPic(mx, my, 30.f, 30.f, 0.f, 0.f, 1.f, 1.f, candidates[i]);
				return;
			}
		}
		// Clean procedural pointer cursor fallback (e.g. when running patch-only FAKK2 pak2.pk3)
		float outline[4] = { 0.05f, 0.05f, 0.05f, 0.95f };
		float fill[4]    = { 0.98f, 0.94f, 0.72f, 0.98f };
		for (int row = 0; row < 14; row++) {
			float w = (row < 10) ? float(row + 2) : float(16 - row);
			rf->set2DColor(outline);
			rf->drawStretchPic(mx - 1.f, my + float(row) - 1.f, w + 2.f, 2.f, 0.f, 0.f, 1.f, 1.f, "(1 1 1)");
			rf->set2DColor(fill);
			rf->drawStretchPic(mx, my + float(row), w, 1.2f, 0.f, 0.f, 1.f, 1.f, "(1 1 1)");
		}
		rf->set2DColor(0);
	}
public:
	guiAPIImpl_c() {
		mouseX = 320;
		mouseY = 240;
		triedDefaultMainMenu = false;
	}
	virtual int getMouseX() const { return mouseX; }
	virtual int getMouseY() const { return mouseY; }

	void init() {
		QIO_PROFILE_SCOPE("GUI.Init", g_core->Milliseconds);
		triedDefaultMainMenu = false;
		mouseX = (int)(rf->getWinWidth() / 2);
		mouseY = (int)(rf->getWinHeight() / 2);
		um.precacheURCFiles();
		GUI_AddConsoleCommands();
		AUTOCVAR_RegisterAutoCvars();
	}
	virtual void shutdownGUI() {
		QIO_PROFILE_SCOPE("GUI.Shutdown", g_core->Milliseconds);
		um.popAllMenus();
		GUI_RemoveConsoleCommands();
		AUTOCVAR_UnregisterAutoCvars();
	}
	virtual bool isMenuOpen() const {
		return um.getNumOpenMenus() > 0;
	}
	virtual void onGameActivated() {
		um.popAllMenus();
		triedDefaultMainMenu = false;
	}
	virtual void toggleIngameMenu() {
		if (um.getNumOpenMenus() > 0) {
			um.popAllMenus();
			return;
		}
		const char *target = um.findAnyAvailableMenuName();
		if (target) {
			um.pushMenu(target);
		}
	}
	virtual bool hasActiveMenus() {
		if (!triedDefaultMainMenu && um.getNumOpenMenus() == 0) {
			triedDefaultMainMenu = true;
			if (um.hasPreCachedMenu("main")) {
				um.pushMenu("main");
			}
		}
		return um.getNumOpenMenus() > 0;
	}
	virtual void drawGUI() {
		um.drawURCs();
		drawCursor();
	}
	virtual void onMouseMove(int dX, int dY) {
		mouseX += dX;
		mouseY += dY;
		if (mouseX < 0) mouseX = 0;
		if (mouseY < 0) mouseY = 0;
		if (mouseX > (int)rf->getWinWidth()) mouseX = (int)rf->getWinWidth();
		if (mouseY > (int)rf->getWinHeight()) mouseY = (int)rf->getWinHeight();

		um.onMouseMove(mouseX, mouseY);
	}
	virtual void onKeyUp(int keyCode) {
		if (keyCode == K_MOUSE1) {
			um.onMouseUp(keyCode, mouseX, mouseY);
		}
	}
	virtual void onKeyDown(int keyCode) {
		if (keyCode == K_MOUSE1) {
			um.onMouseDown(keyCode, mouseX, mouseY);
		} else {
			um.onKeyDown(keyCode);
		}
	}
	virtual void onCharEvent(int ch) {
		um.onCharEvent(ch);
	}

	void cmdPopAllMenus() { um.popAllMenus(); }
	void cmdPopMenu() { um.popMenu(); }
	void cmdPushMenu(const char *name) { um.pushMenu(name); }
	void cmdCloseMenu(const char *name) { um.closeMenuByName(name); }
};

// interface manager (import)
class iFaceMgrAPI_i *g_iFaceMan = 0;
// imports
vfsAPI_s *g_vfs = 0;
cvarsAPI_s *g_cvars = 0;
coreAPI_s *g_core = 0;
clAPI_s *g_client = 0;
rAPI_i *rf = 0;
modelLoaderDLLAPI_i *g_modelLoader = 0;
moduleManagerAPI_i *g_moduleMgr = 0;

// exports
static guiAPIImpl_c g_staticGUIAPI;
guiAPI_i *gui = &g_staticGUIAPI;

static aCvar_c gui_connectIP("ui_connectIP", "");

static void GUI_MenuConnect_f() {
	str cmd = "connect ";
	cmd.append(gui_connectIP.getStr());
	cmd.append("\n");
	g_core->Cbuf_AddText(cmd);
}
static void GUI_PushMenu_f() {
	if (g_core->Argc() < 2) {
		g_core->Print("Usage: pushmenu <menu name>\n");
		return;
	}
	g_staticGUIAPI.cmdPushMenu(g_core->Argv(1));
}
static void GUI_CloseMenu_f() {
	if (g_core->Argc() < 2) {
		g_staticGUIAPI.cmdPopMenu();
		return;
	}
	g_staticGUIAPI.cmdCloseMenu(g_core->Argv(1));
}
static void GUI_PopMenu_f() {
	g_staticGUIAPI.cmdPopMenu();
}
static void GUI_PopAllMenus_f() {
	g_staticGUIAPI.cmdPopAllMenus();
}
static void GUI_ToggleMenu_f() {
	g_staticGUIAPI.toggleIngameMenu();
}
static void GUI_CheckRestart_f() {
	// Stub for MoHAA / FAKK2 "ui_checkrestart" button command
}
static void GUI_ResetCvars_f() {
	g_core->Cbuf_AddText("exec default.cfg\n");
}
static void GUI_PlayerModelSync_f() {
	// Stub for MoHAA "ui_getplayermodel" / "ui_applyplayermodel"
}
static void GUI_StartDMMap_f() {
	char dmMap[128];
	dmMap[0] = 0;
	g_cvars->Cvar_VariableStringBuffer("ui_dmmap", dmMap, sizeof(dmMap));
	if (!dmMap[0]) {
		strcpy(dmMap, "dm/mohdm1");
	}
	str cmd = "devmap ";
	cmd.append(dmMap);
	cmd.append("\n");
	g_core->Cbuf_AddText(cmd.c_str());
}
static void GUI_DMMapSelect_f() {
	static const char *s_mohDmMaps[] = {
		"dm/mohdm1", "dm/mohdm2", "dm/mohdm3", "dm/mohdm4", "dm/mohdm5", "dm/mohdm6", "dm/mohdm7", 0
	};
	char cur[128];
	cur[0] = 0;
	g_cvars->Cvar_VariableStringBuffer("ui_dmmap", cur, sizeof(cur));
	int nextIdx = 0;
	for (int i = 0; s_mohDmMaps[i]; i++) {
		if (!_stricmp(cur, s_mohDmMaps[i])) {
			nextIdx = (s_mohDmMaps[i + 1] != 0) ? (i + 1) : 0;
			break;
		}
	}
	g_cvars->Cvar_Set("ui_dmmap", s_mohDmMaps[nextIdx]);
}

void GUI_AddConsoleCommands() {
	g_core->Cmd_AddCommand("pushmenu", GUI_PushMenu_f);
	g_core->Cmd_AddCommand("pushmenu_sp", GUI_PushMenu_f);
	g_core->Cmd_AddCommand("pushmenu_dm", GUI_PushMenu_f);
	g_core->Cmd_AddCommand("openmenu", GUI_PushMenu_f);
	g_core->Cmd_AddCommand("closemenu", GUI_CloseMenu_f);
	g_core->Cmd_AddCommand("popmenu", GUI_PopMenu_f);
	g_core->Cmd_AddCommand("popallmenus", GUI_PopAllMenus_f);
	g_core->Cmd_AddCommand("gui_popAllMenus", GUI_PopAllMenus_f);
	g_core->Cmd_AddCommand("togglemenu", GUI_ToggleMenu_f);
	g_core->Cmd_AddCommand("menuconnect", GUI_MenuConnect_f);
	g_core->Cmd_AddCommand("ui_checkrestart", GUI_CheckRestart_f);
	g_core->Cmd_AddCommand("ui_resetcvars", GUI_ResetCvars_f);
	g_core->Cmd_AddCommand("ui_getplayermodel", GUI_PlayerModelSync_f);
	g_core->Cmd_AddCommand("ui_applyplayermodel", GUI_PlayerModelSync_f);
	g_core->Cmd_AddCommand("ui_startdmmap", GUI_StartDMMap_f);
	g_core->Cmd_AddCommand("dmmapselect", GUI_DMMapSelect_f);
}

void GUI_RemoveConsoleCommands() {
	g_core->Cmd_RemoveCommand("pushmenu");
	g_core->Cmd_RemoveCommand("pushmenu_sp");
	g_core->Cmd_RemoveCommand("pushmenu_dm");
	g_core->Cmd_RemoveCommand("openmenu");
	g_core->Cmd_RemoveCommand("closemenu");
	g_core->Cmd_RemoveCommand("popmenu");
	g_core->Cmd_RemoveCommand("popallmenus");
	g_core->Cmd_RemoveCommand("gui_popAllMenus");
	g_core->Cmd_RemoveCommand("togglemenu");
	g_core->Cmd_RemoveCommand("menuconnect");
	g_core->Cmd_RemoveCommand("ui_checkrestart");
	g_core->Cmd_RemoveCommand("ui_resetcvars");
	g_core->Cmd_RemoveCommand("ui_getplayermodel");
	g_core->Cmd_RemoveCommand("ui_applyplayermodel");
	g_core->Cmd_RemoveCommand("ui_startdmmap");
	g_core->Cmd_RemoveCommand("dmmapselect");
}

void ShareAPIs(iFaceMgrAPI_i *iFMA) {
	g_iFaceMan = iFMA;

	// exports
	g_iFaceMan->registerInterface((iFaceBase_i *)(void*)gui, GUI_API_IDENTSTR);

	// imports
	g_iFaceMan->registerIFaceUser(&g_vfs, VFS_API_IDENTSTR);
	g_iFaceMan->registerIFaceUser(&g_cvars, CVARS_API_IDENTSTR);
	g_iFaceMan->registerIFaceUser(&g_core, CORE_API_IDENTSTR);
	g_iFaceMan->registerIFaceUser(&g_client, CLIENT_API_IDENTSTR);
	g_iFaceMan->registerIFaceUser(&g_moduleMgr, MODULEMANAGER_API_IDENTSTR);
	g_iFaceMan->registerIFaceUser(&g_modelLoader, MODELLOADERDLL_API_IDENTSTR);
	g_iFaceMan->registerIFaceUser(&rf, RENDERER_API_IDENTSTR);

	g_staticGUIAPI.init();
}

qioModule_e IFM_GetCurModule() {
	return QMD_GUI;
}
