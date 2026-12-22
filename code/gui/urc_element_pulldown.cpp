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
// urc_element_pulldown.cpp
#include "urc_element_pulldown.h"
#include "urc_mgr.h"
#include <math.h>
#include <stdlib.h>
#include <shared/parser.h>
#include <api/rAPI.h>
#include <api/guiAPI.h>
#include <api/fontAPI.h>
#include <api/cvarAPI.h>

urcElementPullDown_c::urcElementPullDown_c() {
	bInlineMultiMode = false;
}

void urcElementPullDown_c::onURCElementParsed() {
}

void urcElementPullDown_c::addMultiOption(const char *label, const char *cvarVal) {
	pullDownOption_s opt;
	opt.label = label;
	opt.cvarValue = cvarVal;
	options.push_back(opt);
}

int urcElementPullDown_c::findCurrentMultiIndex() const {
	if (linkCvar.size() == 0 || options.size() == 0) {
		return -1;
	}
	char cur[256];
	cur[0] = 0;
	g_cvars->Cvar_VariableStringBuffer(linkCvar.c_str(), cur, sizeof(cur));
	if (!cur[0]) {
		return 0;
	}
	for (u32 i = 0; i < options.size(); i++) {
		const char *ev = options[i].cvarValue.c_str();
		if (!_stricmp(cur, ev)) {
			return (int)i;
		}
		if (((cur[0] >= '0' && cur[0] <= '9') || cur[0] == '-') &&
			((ev[0] >= '0' && ev[0] <= '9') || ev[0] == '-')) {
			if (fabs(atof(cur) - atof(ev)) < 0.0001) {
				return (int)i;
			}
		}
	}
	return -1;
}

bool urcElementPullDown_c::parseURCProperty(class parser_c &p) {
	if (p.atWord("menushader")) {
		p.getToken(); // "MENU"
		p.getToken(menuMaterial);
		return true;
	}
	if (p.atWord("selmenushader")) {
		p.getToken(); // "MENU"
		p.getToken(selMenuMaterial);
		return true;
	}
	if (p.atWord("addpopup")) {
		pullDownOption_s pd;
		p.getToken(); // "MENU"
		p.getToken(pd.label);
		if (p.atWord("command")) {
			p.getToken(pd.command, 0, true);
			options.push_back(pd);
		} else if (p.atWord("cvar")) {
			str cv = p.getToken();
			str val = p.getToken();
			pd.command = "set ";
			pd.command.append(cv);
			pd.command.append(" \"");
			pd.command.append(val);
			pd.command.append("\"");
			options.push_back(pd);
		} else {
			p.skipLine();
		}
		return true;
	}
	return false;
}

void urcElementPullDown_c::onElementClicked(int mouseX, int mouseY, class urcMgr_c *pMgr) {
	if (bInlineMultiMode) {
		if (options.size() > 0 && linkCvar.size() > 0) {
			int idx = findCurrentMultiIndex();
			int nextIdx = (idx + 1) % (int)options.size();
			g_cvars->Cvar_Set(linkCvar.c_str(), options[nextIdx].cvarValue.c_str());
		}
		return;
	}
	if (pMgr->getActivePullDown() == this) {
		pMgr->setActivePullDown(0);
	} else {
		pMgr->setActivePullDown(this);
	}
}

void urcElementPullDown_c::computePopupBounds(float &outX, float &outY, float &outW, float &outH, float &outRowH) const {
	fontAPI_i *f = rf->registerFont(font.c_str());
	outRowH = 18.f;
	outW = 140.f;
	for (u32 i = 0; i < options.size(); i++) {
		if (f) {
			float lw = f->getStringWidth(options[i].label.c_str()) * textScale + 16.f;
			if (lw > outW) {
				outW = lw;
			}
		}
	}
	outH = float(options.size()) * outRowH + 4.f;
	outX = rect.getX();
	outY = rect.getMaxY() + 1.f;
	if (outX + outW > 636.f) {
		outX = 636.f - outW;
	}
	if (outY + outH > 476.f && rect.getY() - outH >= 4.f) {
		outY = rect.getY() - outH - 1.f;
	}
}

void urcElementPullDown_c::drawActivePullDown(class urcMgr_c *pMgr) const {
	if (options.size() == 0) {
		return;
	}
	const guiRenderer_i *gr = pMgr->getGUIRenderer();
	fontAPI_i *f = rf->registerFont(font.c_str());
	if (!f) {
		return;
	}
	float px, py, pw, ph, rowH;
	computePopupBounds(px, py, pw, ph, rowH);

	float borderCol[4] = { 0.72f, 0.68f, 0.52f, 0.96f };
	float bgCol[4]     = { 0.08f, 0.09f, 0.10f, 0.96f };
	float hoverCol[4]  = { 0.32f, 0.28f, 0.14f, 0.96f };
	float txtCol[4]    = { 0.95f, 0.95f, 0.92f, 1.f };
	float hovTxtCol[4] = { 1.f, 0.92f, 0.45f, 1.f };

	gr->drawRectRGBA(px, py, pw, ph, bgCol, borderCol, 1.f);
	float mx = gr->getMouseX();
	float my = gr->getMouseY();

	float curY = py + 2.f;
	for (u32 i = 0; i < options.size(); i++) {
		bool rowHover = (mx >= px && mx <= px + pw && my >= curY && my < curY + rowH);
		if (rowHover) {
			gr->fillRectRGBA(px + 2.f, curY, pw - 4.f, rowH, hoverCol);
		}
		const char *lbl = pMgr->localizeText(options[i].label.c_str());
		float strH = f->getStringHeight(lbl) * textScale;
		gr->drawString(f, px + 7.f, curY + (rowH - strH) * 0.5f, lbl, textScale, rowHover ? hovTxtCol : txtCol, false);
		curY += rowH;
	}
}

bool urcElementPullDown_c::handleActivePullDownClick(int mouseX, int mouseY, class urcMgr_c *pMgr) {
	if (options.size() == 0) {
		pMgr->setActivePullDown(0);
		return false;
	}
	float px, py, pw, ph, rowH;
	computePopupBounds(px, py, pw, ph, rowH);
	if (mouseX >= px && mouseX <= px + pw && mouseY >= py && mouseY <= py + ph) {
		int idx = (int)((float(mouseY) - (py + 2.f)) / rowH);
		if (idx >= 0 && idx < (int)options.size()) {
			const pullDownOption_s &opt = options[idx];
			if (opt.command.size()) {
				g_core->Cbuf_AddText(opt.command.c_str());
				g_core->Cbuf_AddText("\n");
			} else if (linkCvar.size() && opt.cvarValue.size()) {
				g_cvars->Cvar_Set(linkCvar.c_str(), opt.cvarValue.c_str());
			}
		}
		pMgr->setActivePullDown(0);
		return true;
	}
	// Clicking outside closes the dropdown
	if (!rect.isInside(mouseX, mouseY)) {
		pMgr->setActivePullDown(0);
	}
	return false;
}

void urcElementPullDown_c::renderURCElement(class urcMgr_c *pMgr) {
	const guiRenderer_i *gr = pMgr->getGUIRenderer();
	const bool isHovered = isCurrentlyEnabled() && rect.isInside((int)gr->getMouseX(), (int)gr->getMouseY());

	if (bInlineMultiMode) {
		renderBackgroundAndBorder(pMgr, isHovered);
		if (title.size()) {
			renderElementText(pMgr, title.c_str(), isHovered);
		}
		fontAPI_i *f = rf->registerFont(font.c_str());
		if (f) {
			int idx = findCurrentMultiIndex();
			char rawBuf[128];
			const char *valLabel = "";
			if (idx >= 0) {
				valLabel = options[idx].label.c_str();
			} else if (linkCvar.size()) {
				rawBuf[0] = 0;
				g_cvars->Cvar_VariableStringBuffer(linkCvar.c_str(), rawBuf, sizeof(rawBuf));
				valLabel = rawBuf;
			}
			const fcolor4_c &srcCol = (isHovered && bHasFocusColor) ? focusColor : fgColor;
			float col[4] = { srcCol[0], srcCol[1], srcCol[2], srcCol[3] * fadeAlpha };
			float vx = rect.getX() + (bHasExplicitTextOffset ? (textAlignX + 8.f) : (rect.getW() * 0.55f));
			float dummyX = 0.f, vy = rect.getY();
			computeTextPosition(f, "A", rect, dummyX, vy);
			gr->drawString(f, vx, vy, pMgr->localizeText(valLabel), textScale, col, (textStyle == 3 || textStyle == 6));
		}
		return;
	}

	bool bIsActive = (this == pMgr->getActivePullDown());
	const char *btnMat = (bIsActive || isHovered) && selMenuMaterial.size() ? selMenuMaterial.c_str() : menuMaterial.c_str();
	if (btnMat && btnMat[0] && rf->isMaterialOrImagePresent(btnMat)) {
		gr->drawStretchPic(rect.getX(), rect.getY(), rect.getW(), rect.getH(), 0.f, 0.f, 1.f, 1.f, btnMat);
	} else {
		float frameCol[4] = { 0.7f, 0.7f, 0.7f, 0.9f };
		float innerCol[4] = { isHovered ? 0.3f : 0.16f, isHovered ? 0.28f : 0.16f, 0.16f, 0.9f };
		gr->drawRectRGBA(rect.getX(), rect.getY(), rect.getW(), rect.getH(), innerCol, frameCol, 1.f);
		fontAPI_i *f = rf->registerFont(font.c_str());
		if (f) {
			float arrowCol[4] = { 1.f, 1.f, 1.f, 1.f };
			gr->drawString(f, rect.getX() + 4.f, rect.getY() + 1.f, "v", 0.85f, arrowCol, false);
		}
	}
}
