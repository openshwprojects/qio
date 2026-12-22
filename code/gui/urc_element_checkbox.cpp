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
// urc_element_checkbox.cpp
#include "urc_element_checkbox.h"
#include "urc_mgr.h"
#include <stdlib.h>
#include <shared/parser.h>
#include <api/rAPI.h>
#include <api/fontAPI.h>
#include <api/guiAPI.h>
#include <api/cvarAPI.h>

urcElementCheckbox_c::urcElementCheckbox_c() {
	checkBoxState = false;
	bYesNoTextMode = false;
}

void urcElementCheckbox_c::syncStateFromCvar() {
	if (linkCvar.size()) {
		char tmp[128];
		tmp[0] = 0;
		g_cvars->Cvar_VariableStringBuffer(linkCvar.c_str(), tmp, sizeof(tmp));
		checkBoxState = (atof(tmp) != 0.0);
	}
}

void urcElementCheckbox_c::onURCElementParsed() {
	syncStateFromCvar();
}

bool urcElementCheckbox_c::parseURCProperty(class parser_c &p) {
	if (p.atWord("checked_shader")) {
		p.getToken(checkedMaterial);
		return true;
	}
	if (p.atWord("unchecked_shader")) {
		p.getToken(uncheckedMaterial);
		return true;
	}
	if (p.atWord("checked_command")) {
		p.getToken(checkCommand);
		return true;
	}
	if (p.atWord("unchecked_command")) {
		p.getToken(uncheckCommand);
		return true;
	}
	return false;
}

void urcElementCheckbox_c::toggleCheckBox() {
	syncStateFromCvar();
	checkBoxState = !checkBoxState;
	if (linkCvar.size()) {
		g_cvars->Cvar_Set(linkCvar.c_str(), checkBoxState ? "1" : "0");
	}
	if (checkBoxState) {
		if (checkCommand.size()) {
			g_core->Cbuf_AddText(checkCommand.c_str());
			g_core->Cbuf_AddText("\n");
		}
	} else {
		if (uncheckCommand.size()) {
			g_core->Cbuf_AddText(uncheckCommand.c_str());
			g_core->Cbuf_AddText("\n");
		}
	}
}

void urcElementCheckbox_c::onElementClicked(int mouseX, int mouseY, class urcMgr_c *pMgr) {
	toggleCheckBox();
}

void urcElementCheckbox_c::renderURCElement(class urcMgr_c *pMgr) {
	syncStateFromCvar();
	const guiRenderer_i *gr = pMgr->getGUIRenderer();
	const bool isHovered = isCurrentlyEnabled() && rect.isInside((int)gr->getMouseX(), (int)gr->getMouseY());
	renderBackgroundAndBorder(pMgr, isHovered);

	if (bYesNoTextMode) {
		if (title.size()) {
			renderElementText(pMgr, title.c_str(), isHovered);
		}
		fontAPI_i *f = rf->registerFont(font.c_str());
		if (f) {
			const fcolor4_c &srcCol = (isHovered && bHasFocusColor) ? focusColor : fgColor;
			float col[4] = { srcCol[0], srcCol[1], srcCol[2], srcCol[3] * fadeAlpha };
			float vx = rect.getX() + (bHasExplicitTextOffset ? (textAlignX + 8.f) : (rect.getW() * 0.55f));
			float txDummy = 0.f, vy = rect.getY();
			computeTextPosition(f, "Yes", rect, txDummy, vy);
			const bool shadowed = (textStyle == 3 || textStyle == 5 || textStyle == 6);
			gr->drawString(f, vx, vy, checkBoxState ? "Yes" : "No", textScale, col, shadowed);
		}
		return;
	}

	const char *boxMat = checkBoxState ? checkedMaterial.c_str() : uncheckedMaterial.c_str();
	const float boxSize = (rect.getH() > 4.f && rect.getH() < 16.f) ? rect.getH() : 16.f;
	const float boxX = rect.getX() + 4.f;
	const float boxY = rect.getCenterY() - boxSize * 0.5f;

	if (boxMat && boxMat[0] && rf->isMaterialOrImagePresent(boxMat)) {
		gr->drawStretchPic(boxX, boxY, boxSize, boxSize, 0.f, 0.f, 1.f, 1.f, boxMat);
	} else {
		float frameCol[4] = { 0.75f, 0.75f, 0.75f, 0.9f * fadeAlpha };
		float innerCol[4] = { 0.1f, 0.1f, 0.1f, 0.85f * fadeAlpha };
		gr->drawRectRGBA(boxX, boxY, boxSize, boxSize, innerCol, frameCol, 1.f);
		if (checkBoxState) {
			float markCol[4] = { 0.85f, 0.95f, 0.35f, 0.95f * fadeAlpha };
			gr->fillRectRGBA(boxX + 3.f, boxY + 3.f, boxSize - 6.f, boxSize - 6.f, markCol);
		}
	}

	if (title.size()) {
		fontAPI_i *f = rf->registerFont(font.c_str());
		if (f) {
			const char *loc = pMgr->localizeText(title.c_str());
			const fcolor4_c &srcCol = (isHovered && bHasFocusColor) ? focusColor : fgColor;
			float col[4] = { srcCol[0], srcCol[1], srcCol[2], srcCol[3] * fadeAlpha };
			if (col[3] > 0.005f) {
				float strH = f->getStringHeight(loc) * textScale;
				float tx = boxX + boxSize + 6.f;
				float ty = rect.getY() + (rect.getH() - strH) * 0.5f;
				gr->drawString(f, tx, ty, loc, textScale, col, (textStyle == 3 || textStyle == 6));
			}
		}
	}
}
