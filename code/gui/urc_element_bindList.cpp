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
// urc_element_bindList.cpp
#include "urc_element_bindList.h"
#include "urc_mgr.h"
#include <shared/parser.h>
#include <client/keyCodes.h>
#include <api/rAPI.h>
#include <api/fontAPI.h>
#include <api/guiAPI.h>
#include <api/clientAPI.h>

extern clAPI_s *g_client;

urcElementBindList_c::urcElementBindList_c() {
	bBindScriptLoaded = false;
	bSingleCommandMode = false;
	headers[0] = "Action";
	headers[1] = "Primary";
	headers[2] = "Alternate";
	colWidths[0] = 164.f;
	colWidths[1] = 72.f;
	colWidths[2] = 72.f;
	rowHeight = 16.f;
	titleFgColor.set(0.45f, 1.f, 0.35f, 1.f);
	titleBgColor.set(0.05f, 0.05f, 0.05f, 0.9f);
	activeFgColor.set(1.f, 0.95f, 0.55f, 1.f);
	activeBgColor.set(0.22f, 0.20f, 0.10f, 0.85f);
	inactiveFgColor.set(0.92f, 0.92f, 0.92f, 1.f);
	inactiveBgColor.set(0.08f, 0.08f, 0.08f, 0.65f);
	selectFgColor.set(1.f, 0.45f, 0.35f, 1.f);
	scrollRow = 0;
	selectedRow = -1;
	capturingRow = -1;
	font = "verdana-12";
}

void urcElementBindList_c::setupSingleBindCommand(const char *actionLabel, const char *cmd) {
	bSingleCommandMode = true;
	bBindScriptLoaded = true;
	title = actionLabel;
	rows.clear();
	bindRowEntry_s entry;
	entry.label = actionLabel;
	entry.command = cmd;
	rows.push_back(entry);
}

bool urcElementBindList_c::parseURCProperty(class parser_c &p) {
	if (p.atWord("filename")) {
		p.getToken(bindScriptFile);
		bBindScriptLoaded = false;
		return true;
	}
	return false;
}

void urcElementBindList_c::ensureBindScriptLoaded() {
	if (bBindScriptLoaded) {
		return;
	}
	bBindScriptLoaded = true;
	rows.clear();
	if (bindScriptFile.size() == 0) {
		bindScriptFile = "ui/bind.scr";
	}
	parser_c p;
	if (p.openFile(bindScriptFile.c_str())) {
		return;
	}
	while (!p.atEOF()) {
		if (p.atWord("header")) {
			int idx = p.getInteger();
			str h = p.getToken();
			if (idx >= 1 && idx <= 3) {
				headers[idx - 1] = h;
			}
		} else if (p.atWord("bind_commandwidth")) {
			colWidths[0] = p.getFloat();
		} else if (p.atWord("bind_commandheight")) {
			rowHeight = p.getFloat();
			if (rowHeight < 12.f) rowHeight = 14.f;
		} else if (p.atWord("bind_primarykeywidth")) {
			colWidths[1] = p.getFloat();
		} else if (p.atWord("bind_alternatekeywidth")) {
			colWidths[2] = p.getFloat();
		} else if (p.atWord("titleforegroundcolor")) {
			titleFgColor.set(p.getFloat(), p.getFloat(), p.getFloat(), p.getFloat());
		} else if (p.atWord("titlebackgroundcolor")) {
			titleBgColor.set(p.getFloat(), p.getFloat(), p.getFloat(), p.getFloat());
		} else if (p.atWord("activeforegroundcolor") || p.atWord("highlightforegroundcolor")) {
			activeFgColor.set(p.getFloat(), p.getFloat(), p.getFloat(), p.getFloat());
		} else if (p.atWord("inactiveforegroundcolor")) {
			inactiveFgColor.set(p.getFloat(), p.getFloat(), p.getFloat(), p.getFloat());
		} else if (p.atWord("selectforegroundcolor")) {
			selectFgColor.set(p.getFloat(), p.getFloat(), p.getFloat(), p.getFloat());
		} else if (p.atWord("binditem")) {
			bindRowEntry_s row;
			p.getToken(row.label);
			p.getToken(row.command);
			if (row.command.size() > 0) {
				rows.push_back(row);
			}
		} else {
			p.skipLine();
		}
	}
}

void urcElementBindList_c::findBoundKeysForCommand(const char *cmd, int &outKey1, int &outKey2) {
	outKey1 = -1;
	outKey2 = -1;
	if (!g_client || !g_client->Key_GetBinding || !cmd || !cmd[0]) {
		return;
	}
	for (int k = 0; k < MAX_KEYS; k++) {
		const char *b = g_client->Key_GetBinding(k);
		if (b && b[0] && !_stricmp(b, cmd)) {
			if (outKey1 == -1) {
				outKey1 = k;
			} else {
				outKey2 = k;
				break;
			}
		}
	}
}

void urcElementBindList_c::clearKeysForCommand(const char *cmd) {
	if (!g_client || !g_client->Key_GetBinding || !g_client->Key_SetBinding || !cmd || !cmd[0]) {
		return;
	}
	for (int k = 0; k < MAX_KEYS; k++) {
		const char *b = g_client->Key_GetBinding(k);
		if (b && b[0] && !_stricmp(b, cmd)) {
			g_client->Key_SetBinding(k, "");
		}
	}
}

void urcElementBindList_c::assignKeyToCommand(int keyCode, const char *cmd) {
	if (!g_client || !g_client->Key_SetBinding || !cmd || !cmd[0]) {
		return;
	}
	int k1 = -1, k2 = -1;
	findBoundKeysForCommand(cmd, k1, k2);
	if (k1 == keyCode || k2 == keyCode) {
		return;
	}
	if (k1 != -1 && k2 != -1) {
		// Replace the older primary slot and shift k2 -> primary
		g_client->Key_SetBinding(k1, "");
	}
	g_client->Key_SetBinding(keyCode, cmd);
}

bool urcElementBindList_c::handleCapturedKey(int keyCode, class urcMgr_c *pMgr) {
	if (capturingRow < 0 || capturingRow >= (int)rows.size()) {
		capturingRow = -1;
		pMgr->setActiveKeyCapture(0);
		return false;
	}
	if (keyCode == K_ESCAPE) {
		capturingRow = -1;
		pMgr->setActiveKeyCapture(0);
		return true;
	}
	const char *cmd = rows[capturingRow].command.c_str();
	if (keyCode == K_BACKSPACE || keyCode == K_DEL) {
		clearKeysForCommand(cmd);
		capturingRow = -1;
		pMgr->setActiveKeyCapture(0);
		return true;
	}
	if (keyCode == K_CONSOLE || keyCode == '`') {
		return true;
	}
	assignKeyToCommand(keyCode, cmd);
	capturingRow = -1;
	pMgr->setActiveKeyCapture(0);
	return true;
}

void urcElementBindList_c::onElementMouseWheel(int delta, int mouseX, int mouseY, class urcMgr_c *pMgr) {
	if (bSingleCommandMode) {
		return;
	}
	ensureBindScriptLoaded();
	scrollRow -= delta * 2;
	int visibleRows = (int)((rect.getH() - rowHeight - 4.f) / rowHeight);
	if (visibleRows < 1) visibleRows = 1;
	int maxScroll = (int)rows.size() - visibleRows;
	if (maxScroll < 0) maxScroll = 0;
	if (scrollRow < 0) scrollRow = 0;
	if (scrollRow > maxScroll) scrollRow = maxScroll;
}

void urcElementBindList_c::onElementClicked(int mouseX, int mouseY, class urcMgr_c *pMgr) {
	if (bSingleCommandMode) {
		capturingRow = 0;
		pMgr->setActiveKeyCapture(this);
		return;
	}
	ensureBindScriptLoaded();
	if (rows.size() == 0) {
		return;
	}
	const float scrollBarW = 12.f;
	const float listTop = rect.getY() + rowHeight + 2.f;
	const float listH = rect.getMaxY() - listTop;
	int visibleRows = (int)(listH / rowHeight);
	if (visibleRows < 1) visibleRows = 1;

	// Scrollbar click
	if (mouseX >= rect.getMaxX() - scrollBarW && (int)rows.size() > visibleRows) {
		float frac = (float(mouseY) - listTop) / (listH > 1.f ? listH : 1.f);
		if (frac < 0.f) frac = 0.f;
		if (frac > 1.f) frac = 1.f;
		scrollRow = (int)(frac * float((int)rows.size() - visibleRows) + 0.5f);
		return;
	}

	if (mouseY >= listTop) {
		int relRow = (int)((float(mouseY) - listTop) / rowHeight);
		int hitRow = scrollRow + relRow;
		if (hitRow >= 0 && hitRow < (int)rows.size()) {
			selectedRow = hitRow;
			capturingRow = hitRow;
			pMgr->setActiveKeyCapture(this);
		}
	}
}

void urcElementBindList_c::renderURCElement(class urcMgr_c *pMgr) {
	const guiRenderer_i *gr = pMgr->getGUIRenderer();
	const int mx = (int)gr->getMouseX();
	const int my = (int)gr->getMouseY();
	const bool isHovered = isCurrentlyEnabled() && rect.isInside(mx, my);

	if (bSingleCommandMode) {
		const bool isCapturing = (capturingRow == 0);
		renderBackgroundAndBorder(pMgr, isHovered || isCapturing);
		if (title.size()) {
			renderElementText(pMgr, title.c_str(), isHovered || isCapturing);
		}
		fontAPI_i *f = rf->registerFont(font.c_str());
		if (f && rows.size() > 0) {
			str keyDesc;
			if (isCapturing) {
				keyDesc = "??? (press key)";
			} else {
				int k1 = -1, k2 = -1;
				findBoundKeysForCommand(rows[0].command.c_str(), k1, k2);
				if (k1 != -1 && g_client && g_client->Key_KeynumToString) {
					keyDesc = g_client->Key_KeynumToString(k1);
					if (k2 != -1) {
						keyDesc.append(" or ");
						keyDesc.append(g_client->Key_KeynumToString(k2));
					}
				} else {
					keyDesc = "???";
				}
			}
			const fcolor4_c &srcCol = isCapturing ? selectFgColor : ((isHovered && bHasFocusColor) ? focusColor : fgColor);
			float col[4] = { srcCol[0], srcCol[1], srcCol[2], srcCol[3] * fadeAlpha };
			float vx = rect.getX() + (bHasExplicitTextOffset ? (textAlignX + 8.f) : (rect.getW() * 0.55f));
			float dummyX = 0.f, vy = rect.getY();
			computeTextPosition(f, "A", rect, dummyX, vy);
			gr->drawString(f, vx, vy, keyDesc.c_str(), textScale, col, (textStyle == 3 || textStyle == 6));
		}
		return;
	}

	ensureBindScriptLoaded();
	renderBackgroundAndBorder(pMgr, false);

	fontAPI_i *f = rf->registerFont(font.c_str());
	if (!f) {
		return;
	}

	const float x0 = rect.getX();
	const float y0 = rect.getY();
	const float totalW = rect.getW();
	const float scrollW = 10.f;
	const float contentW = totalW - scrollW - 2.f;
	const float col0W = contentW * 0.52f;
	const float col1W = contentW * 0.24f;

	// Header row
	gr->fillRectRGBA(x0, y0, totalW, rowHeight, titleBgColor.toPointer());
	gr->drawString(f, x0 + 4.f, y0 + 2.f, pMgr->localizeText(headers[0].c_str()), 0.9f, titleFgColor.toPointer(), false);
	gr->drawString(f, x0 + col0W + 4.f, y0 + 2.f, pMgr->localizeText(headers[1].c_str()), 0.9f, titleFgColor.toPointer(), false);
	gr->drawString(f, x0 + col0W + col1W + 4.f, y0 + 2.f, pMgr->localizeText(headers[2].c_str()), 0.9f, titleFgColor.toPointer(), false);

	const float listTop = y0 + rowHeight + 2.f;
	const float listH = rect.getMaxY() - listTop;
	int visibleRows = (int)(listH / rowHeight);
	if (visibleRows < 1) visibleRows = 1;

	for (int v = 0; v < visibleRows; v++) {
		int idx = scrollRow + v;
		if (idx >= (int)rows.size()) {
			break;
		}
		float ry = listTop + float(v) * rowHeight;
		bool rowHover = (isHovered && mx < rect.getMaxX() - scrollW && my >= ry && my < ry + rowHeight);
		bool isCap = (capturingRow == idx);

		const float *rowBg = (rowHover || isCap || selectedRow == idx) ? activeBgColor.toPointer() : inactiveBgColor.toPointer();
		const float *rowFg = isCap ? selectFgColor.toPointer() : (rowHover ? activeFgColor.toPointer() : inactiveFgColor.toPointer());
		gr->fillRectRGBA(x0, ry, contentW, rowHeight - 1.f, rowBg);

		const bindRowEntry_s &row = rows[idx];
		gr->drawString(f, x0 + 4.f, ry + 1.f, pMgr->localizeText(row.label.c_str()), 0.88f, rowFg, false);

		int k1 = -1, k2 = -1;
		findBoundKeysForCommand(row.command.c_str(), k1, k2);
		const char *k1Str = (k1 != -1 && g_client && g_client->Key_KeynumToString) ? g_client->Key_KeynumToString(k1) : "---";
		const char *k2Str = (k2 != -1 && g_client && g_client->Key_KeynumToString) ? g_client->Key_KeynumToString(k2) : "---";
		if (isCap) {
			k1Str = "<PRESS KEY>";
		}
		gr->drawString(f, x0 + col0W + 4.f, ry + 1.f, k1Str, 0.88f, rowFg, false);
		gr->drawString(f, x0 + col0W + col1W + 4.f, ry + 1.f, k2Str, 0.88f, rowFg, false);
	}

	// Scrollbar track & thumb
	if ((int)rows.size() > visibleRows) {
		float sx = rect.getMaxX() - scrollW;
		float trackCol[4] = { 0.14f, 0.14f, 0.14f, 0.9f };
		float thumbCol[4] = { 0.55f, 0.52f, 0.38f, 0.95f };
		gr->fillRectRGBA(sx, listTop, scrollW, listH, trackCol);
		int maxScroll = (int)rows.size() - visibleRows;
		float thumbH = listH * (float(visibleRows) / float(rows.size()));
		if (thumbH < 14.f) thumbH = 14.f;
		float thumbY = listTop + (listH - thumbH) * (float(scrollRow) / float(maxScroll));
		gr->fillRectRGBA(sx + 1.f, thumbY, scrollW - 2.f, thumbH, thumbCol);
	}
}
