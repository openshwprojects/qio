/*
============================================================================
Copyright (C) 2026 Qio contributors.

This file is part of Qio source code.
============================================================================
*/
// urc_element_list.cpp - scrollable list / feeder listbox for .urc and RTCW .menu
#include "urc_element_list.h"
#include "urc_mgr.h"
#include <shared/parser.h>
#include <api/rAPI.h>
#include <api/vfsAPI.h>
#include <api/fontAPI.h>
#include <api/cvarAPI.h>

// RTCW menudef.h feeder IDs
enum {
	RTCW_FEEDER_MAPS      = 0x01,
	RTCW_FEEDER_SERVERS   = 0x02,
	RTCW_FEEDER_ALLMAPS   = 0x04,
	RTCW_FEEDER_MODS      = 0x09,
	RTCW_FEEDER_DEMOS     = 0x0a,
	RTCW_FEEDER_CINEMATICS = 0x0f,
	RTCW_FEEDER_SAVEGAMES = 0x10,
};

urcElementList_c::urcElementList_c() {
	feederType = 0;
	bFeederPopulated = false;
	rowHeight = 16.f;
	scrollRow = 0;
	selectedIndex = 0;
}

void urcElementList_c::addItem(const char *label, const char *val, const char *cmd) {
	urcListItem_s it;
	it.label = label;
	it.value = (val && val[0]) ? val : label;
	it.command = cmd ? cmd : "";
	items.push_back(it);
}

bool urcElementList_c::parseURCProperty(class parser_c &p) {
	if (p.atWord("additem") || p.atWord("initdata")) {
		str tok = p.getToken();
		if (tok.size()) {
			addItem(tok.c_str(), tok.c_str(), "");
		}
		return true;
	}
	return false;
}

void urcElementList_c::ensureFeederPopulated() {
	if (bFeederPopulated) {
		return;
	}
	bFeederPopulated = true;
	if (feederType == 0 && items.size() > 0) {
		return;
	}

	if (feederType == RTCW_FEEDER_MAPS || feederType == RTCW_FEEDER_ALLMAPS) {
		int numFiles = 0;
		char **bspFiles = g_vfs->FS_ListFiles("maps/", "bsp", &numFiles);
		if (bspFiles) {
			for (int i = 0; i < numFiles; i++) {
				str mapName = bspFiles[i];
				mapName.stripExtension();
				addItem(mapName.c_str(), mapName.c_str(), "");
			}
			g_vfs->FS_FreeFileList(bspFiles);
		}
		if (items.size() > 0) {
			g_cvars->Cvar_Set("ui_currentMap", "0");
			if (linkCvar.size()) {
				g_cvars->Cvar_Set(linkCvar.c_str(), items[0].value.c_str());
			}
		}
	} else if (feederType == RTCW_FEEDER_SAVEGAMES) {
		int numFiles = 0;
		char **savFiles = g_vfs->FS_ListFiles("save/", "svg", &numFiles);
		if (savFiles) {
			for (int i = 0; i < numFiles; i++) {
				str sName = savFiles[i];
				sName.stripExtension();
				addItem(sName.c_str(), sName.c_str(), "");
			}
			g_vfs->FS_FreeFileList(savFiles);
		}
	} else if (feederType == RTCW_FEEDER_DEMOS) {
		int numFiles = 0;
		char **demFiles = g_vfs->FS_ListFiles("demos/", "dm_", &numFiles);
		if (demFiles) {
			for (int i = 0; i < numFiles; i++) {
				addItem(demFiles[i], demFiles[i], "");
			}
			g_vfs->FS_FreeFileList(demFiles);
		}
	}
}

void urcElementList_c::selectRow(int idx, class urcMgr_c *pMgr, bool triggerDoubleClick) {
	if (idx < 0 || idx >= (int)items.size()) {
		return;
	}
	selectedIndex = idx;
	const urcListItem_s &it = items[idx];
	if (linkCvar.size()) {
		g_cvars->Cvar_Set(linkCvar.c_str(), it.value.c_str());
	}
	if (feederType == RTCW_FEEDER_MAPS || feederType == RTCW_FEEDER_ALLMAPS) {
		char idxStr[32];
		sprintf(idxStr, "%d", idx);
		g_cvars->Cvar_Set("ui_currentMap", idxStr);
		g_cvars->Cvar_Set("ui_selectedMapName", it.value.c_str());
	} else if (feederType == RTCW_FEEDER_SAVEGAMES) {
		g_cvars->Cvar_Set("ui_savegame", it.value.c_str());
	}
	if (it.command.size()) {
		g_core->Cbuf_AddText(it.command.c_str());
		g_core->Cbuf_AddText("\n");
	}
	if (triggerDoubleClick && doubleClickScript.size()) {
		pMgr->executeMenuScript(pMgr->getTopMenu(), this, doubleClickScript.c_str());
	}
}

void urcElementList_c::onElementMouseWheel(int delta, int mouseX, int mouseY, class urcMgr_c *pMgr) {
	ensureFeederPopulated();
	scrollRow -= delta * 2;
	int vis = (int)(rect.getH() / rowHeight);
	if (vis < 1) vis = 1;
	int maxScroll = (int)items.size() - vis;
	if (maxScroll < 0) maxScroll = 0;
	if (scrollRow < 0) scrollRow = 0;
	if (scrollRow > maxScroll) scrollRow = maxScroll;
}

void urcElementList_c::onElementClicked(int mouseX, int mouseY, class urcMgr_c *pMgr) {
	ensureFeederPopulated();
	if (items.size() == 0) {
		return;
	}
	const float scrollW = 10.f;
	int vis = (int)(rect.getH() / rowHeight);
	if (vis < 1) vis = 1;
	if (mouseX >= rect.getMaxX() - scrollW && (int)items.size() > vis) {
		float frac = (float(mouseY) - rect.getY()) / (rect.getH() > 1.f ? rect.getH() : 1.f);
		if (frac < 0.f) frac = 0.f;
		if (frac > 1.f) frac = 1.f;
		scrollRow = (int)(frac * float((int)items.size() - vis) + 0.5f);
		return;
	}
	int rel = (int)((float(mouseY) - rect.getY()) / rowHeight);
	int hit = scrollRow + rel;
	if (hit >= 0 && hit < (int)items.size()) {
		bool sameRow = (hit == selectedIndex);
		selectRow(hit, pMgr, sameRow);
	}
}

void urcElementList_c::renderURCElement(class urcMgr_c *pMgr) {
	ensureFeederPopulated();
	const guiRenderer_i *gr = pMgr->getGUIRenderer();
	const int mx = (int)gr->getMouseX();
	const int my = (int)gr->getMouseY();
	const bool isHovered = isCurrentlyEnabled() && rect.isInside(mx, my);

	renderBackgroundAndBorder(pMgr, isHovered);

	fontAPI_i *f = rf->registerFont(font.c_str());
	if (!f) {
		return;
	}
	const float scrollW = 10.f;
	const float contentW = rect.getW() - scrollW - 2.f;
	int vis = (int)(rect.getH() / rowHeight);
	if (vis < 1) vis = 1;

	float selBg[4] = { 0.35f, 0.30f, 0.14f, 0.85f * fadeAlpha };
	float hovBg[4] = { 0.22f, 0.22f, 0.22f, 0.65f * fadeAlpha };

	for (int v = 0; v < vis; v++) {
		int idx = scrollRow + v;
		if (idx >= (int)items.size()) {
			break;
		}
		float ry = rect.getY() + float(v) * rowHeight;
		bool rowHov = (isHovered && mx < rect.getMaxX() - scrollW && my >= ry && my < ry + rowHeight);
		bool isSel = (idx == selectedIndex);
		if (isSel) {
			gr->fillRectRGBA(rect.getX() + 1.f, ry, contentW, rowHeight - 1.f, selBg);
		} else if (rowHov) {
			gr->fillRectRGBA(rect.getX() + 1.f, ry, contentW, rowHeight - 1.f, hovBg);
		}
		const fcolor4_c &srcCol = (isSel || rowHov) && bHasFocusColor ? focusColor : fgColor;
		float col[4] = { srcCol[0], srcCol[1], srcCol[2], srcCol[3] * fadeAlpha };
		const char *lbl = pMgr->localizeText(items[idx].label.c_str());
		float strH = f->getStringHeight(lbl) * textScale;
		gr->drawString(f, rect.getX() + 5.f, ry + (rowHeight - strH) * 0.5f, lbl, textScale, col, (textStyle == 3 || textStyle == 6));
	}

	if ((int)items.size() > vis) {
		float sx = rect.getMaxX() - scrollW;
		float trackCol[4] = { 0.12f, 0.12f, 0.12f, 0.85f * fadeAlpha };
		float thumbCol[4] = { 0.55f, 0.52f, 0.38f, 0.95f * fadeAlpha };
		gr->fillRectRGBA(sx, rect.getY(), scrollW, rect.getH(), trackCol);
		int maxScroll = (int)items.size() - vis;
		float thumbH = rect.getH() * (float(vis) / float(items.size()));
		if (thumbH < 12.f) thumbH = 12.f;
		float thumbY = rect.getY() + (rect.getH() - thumbH) * (float(scrollRow) / float(maxScroll));
		gr->fillRectRGBA(sx + 1.f, thumbY, scrollW - 2.f, thumbH, thumbCol);
	}
}
