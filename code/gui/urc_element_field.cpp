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
// urc_element_field.cpp
#include "urc_element_field.h"
#include "urc_mgr.h"
#include <shared/parser.h>
#include <client/keyCodes.h>
#include <api/rAPI.h>
#include <api/guiAPI.h>
#include <api/fontAPI.h>
#include <api/cvarAPI.h>

urcElementField_c::urcElementField_c() {
	currentCursor = 0;
	maxChars = 64;
	bNumericOnly = false;
	bShowInlineLabel = false;
}

void urcElementField_c::syncFromCvar() {
	if (linkCvar.size()) {
		char tmp[512];
		tmp[0] = 0;
		g_cvars->Cvar_VariableStringBuffer(linkCvar.c_str(), tmp, sizeof(tmp));
		currentText = tmp;
		if (currentCursor > (int)currentText.size()) {
			currentCursor = (int)currentText.size();
		}
	}
}

void urcElementField_c::onURCElementParsed() {
	syncFromCvar();
	currentCursor = (int)currentText.size();
}

bool urcElementField_c::parseURCProperty(class parser_c &p) {
	if (p.atWord("maxchars")) {
		maxChars = p.getInteger();
		if (maxChars <= 0) maxChars = 64;
		return true;
	}
	return false;
}

void urcElementField_c::onElementClicked(int mouseX, int mouseY, class urcMgr_c *pMgr) {
	syncFromCvar();
	currentCursor = (int)currentText.size();
	pMgr->setActiveField(this);
}

void urcElementField_c::onCharEvent(int ch) {
	if (ch < 32 || ch > 126) {
		return;
	}
	if (bNumericOnly) {
		if (!((ch >= '0' && ch <= '9') || ch == '.' || ch == '-')) {
			return;
		}
	}
	if (maxChars > 0 && (int)currentText.size() >= maxChars) {
		return;
	}
	if (currentCursor < 0) {
		currentCursor = 0;
	}
	if (currentCursor > (int)currentText.size()) {
		currentCursor = (int)currentText.size();
	}
	currentText.insertAt(currentCursor, (char)ch);
	currentCursor++;
	if (linkCvar.size()) {
		g_cvars->Cvar_Set(linkCvar.c_str(), currentText.c_str());
	}
}

void urcElementField_c::onKeyDown(int keyCode, class urcMgr_c *pMgr) {
	if (keyCode == K_BACKSPACE || keyCode == 8) {
		if (currentCursor > 0 && currentText.size() > 0) {
			currentText.removeCharBefore(currentCursor);
			currentCursor--;
		}
	} else if (keyCode == K_DEL) {
		if (currentCursor >= 0 && currentCursor < (int)currentText.size()) {
			currentText.removeCharBefore(currentCursor + 1);
		}
	} else if (keyCode == K_RIGHTARROW) {
		if (currentCursor < (int)currentText.size()) {
			currentCursor++;
		}
	} else if (keyCode == K_LEFTARROW) {
		if (currentCursor > 0) {
			currentCursor--;
		}
	} else if (keyCode == K_HOME) {
		currentCursor = 0;
	} else if (keyCode == K_END) {
		currentCursor = (int)currentText.size();
	} else if (keyCode == K_ENTER || keyCode == K_KP_ENTER) {
		pMgr->setActiveField(0);
		if (stuffCommand.size()) {
			g_core->Cbuf_AddText(stuffCommand.c_str());
			g_core->Cbuf_AddText("\n");
		}
		return;
	}
	if (linkCvar.size()) {
		g_cvars->Cvar_Set(linkCvar.c_str(), currentText.c_str());
	}
}

void urcElementField_c::renderURCElement(class urcMgr_c *pMgr) {
	const bool isActive = (pMgr->getActiveField() == this);
	if (!isActive) {
		syncFromCvar();
	}
	const guiRenderer_i *gr = pMgr->getGUIRenderer();
	const bool isHovered = isCurrentlyEnabled() && rect.isInside((int)gr->getMouseX(), (int)gr->getMouseY());
	renderBackgroundAndBorder(pMgr, isHovered || isActive);

	if (bShowInlineLabel && title.size()) {
		renderElementText(pMgr, title.c_str(), isHovered || isActive);
	}

	fontAPI_i *f = rf->registerFont(font.c_str());
	if (!f) {
		return;
	}
	str disp = currentText;
	if (isActive && ((g_core->Milliseconds() / 350) & 1) == 0) {
		int curPos = currentCursor;
		if (curPos < 0) curPos = 0;
		if (curPos > (int)disp.size()) curPos = (int)disp.size();
		disp.insertAt(curPos, '|');
	}
	const fcolor4_c &srcCol = ((isHovered || isActive) && bHasFocusColor) ? focusColor : fgColor;
	float col[4] = { srcCol[0], srcCol[1], srcCol[2], srcCol[3] * fadeAlpha };
	if (col[3] <= 0.005f) {
		return;
	}
	float fx = rect.getX() + 4.f;
	float fy = rect.getY();
	if (bShowInlineLabel && bHasExplicitTextOffset) {
		fx = rect.getX() + textAlignX + 8.f;
		float dummyX = 0.f;
		computeTextPosition(f, "A", rect, dummyX, fy);
	} else {
		float strH = f->getStringHeight("A") * textScale;
		if (rect.getH() > strH) {
			fy = rect.getY() + (rect.getH() - strH) * 0.5f;
		}
	}
	gr->drawString(f, fx, fy, disp.c_str(), textScale, col, (textStyle == 3 || textStyle == 6));
}
