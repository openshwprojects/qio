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
// urc.cpp
#include "urc.h"
#include "urc_mgr.h"
#include "urc_element_label.h"
#include "urc_element_button.h"
#include "urc_element_field.h"
#include "urc_element_checkbox.h"
#include "urc_element_pulldown.h"
#include "urc_element_slider.h"
#include "urc_element_bindList.h"
#include "urc_element_list.h"
#include <shared/parser.h>
#include <api/coreAPI.h>
#include <api/rAPI.h>
#include <api/clientAPI.h>
#include <shared/autoCVar.h>

extern clAPI_s *g_client;

static aCvar_c urc_skipLabels("urc_skipLabels", "0");

urc_c::urc_c() {
	hashNext = 0;
	bVirtualScreen = false;
	bFullScreen = false;
	bPopup = false;
	bLoaded = false;
	verticalAlign = VA_DEFAULT;
	horizontalAlign = HA_DEFAULT;
	sizeX = 640;
	sizeY = 480;
	virtualScreenW = 640;
	virtualScreenH = 480;
	menuRect.setMinX(0.f);
	menuRect.setMinY(0.f);
	menuRect.setW(640.f);
	menuRect.setH(480.f);
	bgFillColor.set(0.f, 0.f, 0.f, 0.f);
	bgColor.set(0.f, 0.f, 0.f, 0.f);
	fgColor.set(1.f, 1.f, 1.f, 1.f);
	focusColor.set(1.f, 0.85f, 0.35f, 1.f);
	borderColor.set(0.5f, 0.5f, 0.5f, 0.5f);
	borderStyle = BS_NOT_SET;
	borderSize = 1.f;
	windowStyle = WS_DEFAULT;
	hoveredElement = 0;
}

urc_c::~urc_c() {
	for (u32 i = 0; i < elements.size(); i++) {
		delete elements[i];
	}
	elements.clear();
}

bool urc_c::filterURCElement(const class urcElementBase_c *el, const class urcMgr_c *pMgr) const {
	if (!el->isCurrentlyVisible(pMgr)) {
		return true;
	}
	const bool inGame = (g_client && g_client->IsInGame && g_client->IsInGame());
	if (!inGame) {
		if (!_stricmp(el->getName(), "disconnect") || !_stricmp(el->getName(), "backtogame")) {
			return true;
		}
	}
	if (urc_skipLabels.getInt()) {
		if (el->isLabel()) {
			return true;
		}
	}
	return false;
}

void urc_c::drawURC(class urcMgr_c *pMgr) {
	const guiRenderer_i *gr = pMgr->getGUIRenderer();
	const int nowMs = g_core->Milliseconds();

	// Menu-level fill / background shader / border
	if (bFullScreen && bgFillColor[3] > 0.005f) {
		gr->fillRectRGBA(0.f, 0.f, (float)virtualScreenW, (float)virtualScreenH, bgFillColor.toPointer());
	} else if (windowStyle == WS_FILLED && bgColor[3] > 0.005f) {
		gr->fillRectRGBA(menuRect.getX(), menuRect.getY(), menuRect.getW(), menuRect.getH(), bgColor.toPointer());
	}
	if (backgroundMaterial.size() > 0 && rf->isMaterialOrImagePresent(backgroundMaterial.c_str())) {
		if (bFullScreen) {
			gr->drawStretchPic(0.f, 0.f, (float)virtualScreenW, (float)virtualScreenH, 0.f, 0.f, 1.f, 1.f, backgroundMaterial.c_str());
		} else {
			gr->drawStretchPic(menuRect.getX(), menuRect.getY(), menuRect.getW(), menuRect.getH(), 0.f, 0.f, 1.f, 1.f, backgroundMaterial.c_str());
		}
	}
	if (!bFullScreen && borderStyle != BS_NOT_SET && borderStyle != BS_NONE) {
		gr->drawBorder(menuRect.getX(), menuRect.getY(), menuRect.getW(), menuRect.getH(), borderStyle, borderSize, borderColor.toPointer());
	}

	for (u32 i = 0; i < elements.size(); i++) {
		urcElementBase_c *el = elements[i];
		el->updateAnimations(nowMs);
		if (filterURCElement(el, pMgr)) {
			continue;
		}
		el->renderURCElement(pMgr);
	}
}

void urc_c::onKeyDown(int keyCode, class urcMgr_c *mgr) {
}

bool urc_c::onMouseDown(int keyCode, int mouseX, int mouseY, class urcMgr_c *mgr) {
	// Iterate reverse draw order so topmost overlapping element receives the click
	for (int i = (int)elements.size() - 1; i >= 0; i--) {
		urcElementBase_c *el = elements[i];
		if (filterURCElement(el, mgr)) {
			continue;
		}
		if (!el->isInteractive() || !el->isClickable()) {
			continue;
		}
		const rect_c &r = el->getRect();
		if (r.isInside(mouseX, mouseY)) {
			// Clear active field focus when clicking another element
			if (!el->isField()) {
				mgr->setActiveField(0);
			}

			el->onElementClicked(mouseX, mouseY, mgr);

			const char *scmd = el->getStuffCommand();
			if (scmd && scmd[0]) {
				g_core->Cbuf_AddText(scmd);
				g_core->Cbuf_AddText("\n");
			}
			const char *mscript = el->getMenuActionScript();
			if (mscript && mscript[0]) {
				mgr->executeMenuScript(this, el, mscript);
			}
			return true;
		}
	}
	return false;
}

bool urc_c::onMouseMove(int mouseX, int mouseY, class urcMgr_c *mgr) {
	urcElementBase_c *hit = 0;
	for (int i = (int)elements.size() - 1; i >= 0; i--) {
		urcElementBase_c *el = elements[i];
		if (filterURCElement(el, mgr)) {
			continue;
		}
		if (!el->isInteractive()) {
			continue;
		}
		if (el->getRect().isInside(mouseX, mouseY)) {
			hit = el;
			break;
		}
	}

	if (hit != hoveredElement) {
		if (hoveredElement) {
			const char *exitScript = hoveredElement->getMenuMouseExitScript();
			if (exitScript && exitScript[0]) {
				mgr->executeMenuScript(this, hoveredElement, exitScript);
			}
		}
		hoveredElement = hit;
		if (hoveredElement) {
			const char *hcmd = hoveredElement->getHoverCommand();
			if (hcmd && hcmd[0]) {
				g_core->Cbuf_AddText(hcmd);
				g_core->Cbuf_AddText("\n");
			}
			const char *enterScript = hoveredElement->getMenuMouseEnterScript();
			if (enterScript && enterScript[0]) {
				mgr->executeMenuScript(this, hoveredElement, enterScript);
			}
		}
	}
	return hit != 0;
}

bool urc_c::onMouseWheel(int delta, int mouseX, int mouseY, class urcMgr_c *mgr) {
	for (int i = (int)elements.size() - 1; i >= 0; i--) {
		urcElementBase_c *el = elements[i];
		if (filterURCElement(el, mgr)) {
			continue;
		}
		if (el->getRect().isInside(mouseX, mouseY)) {
			if (el->isBindList() || el->isList() || el->isLabel()) {
				el->onElementMouseWheel(delta, mouseX, mouseY, mgr);
				return true;
			}
		}
	}
	return false;
}

bool urc_c::parseURCBody(class parser_c &p, bool parseHeader) {
	if (parseHeader) {
		if (p.atWord("menu")) {
			p.getToken(); // internal menu name
			sizeX = p.getInteger();
			sizeY = p.getInteger();
			if (sizeX <= 0) sizeX = 640;
			if (sizeY <= 0) sizeY = 480;
			// Optional borderStyle and fadeIn tokens on the menu header line
			if (!p.isAtEOL()) {
				p.getToken();
			}
			if (!p.isAtEOL()) {
				p.getToken();
			}
		}
	}

	while (p.atEOF() == false) {
		if (p.atWord("end.") || p.atWord("end")) {
			break;
		}
		if (p.atWord("align")) {
			for (u32 i = 0; i < 2; i++) {
				if (p.atWord("right")) {
					horizontalAlign = HA_RIGHT;
				} else if (p.atWord("left")) {
					horizontalAlign = HA_LEFT;
				} else if (p.atWord("top")) {
					verticalAlign = VA_TOP;
				} else if (p.atWord("bottom")) {
					verticalAlign = VA_BOTTOM;
				} else if (p.atWord("center") || p.atWord("centerx") || p.atWord("centery")) {
					// centered default
				} else {
					p.getToken();
				}
				if (p.isAtEOL()) {
					break;
				}
			}
		} else if (p.atWord("virtualScreenSize")) {
			virtualScreenW = p.getInteger();
			virtualScreenH = p.getInteger();
		} else if (p.atWord("virtualscreen") || p.atWord("virtualres")) {
			bVirtualScreen = (p.getInteger() != 0);
		} else if (p.atWord("fullscreen")) {
			bool fs = (p.getInteger() != 0);
			bFullScreen = fs;
			if (fs) {
				bVirtualScreen = true;
			}
		} else if (p.atWord("bgfill")) {
			bgFillColor.set(p.getFloat(), p.getFloat(), p.getFloat(), p.getFloat());
		} else if (p.atWord("bgcolor")) {
			bgColor.set(p.getFloat(), p.getFloat(), p.getFloat(), p.getFloat());
		} else if (p.atWord("fgcolor")) {
			fgColor.set(p.getFloat(), p.getFloat(), p.getFloat(), p.getFloat());
		} else if (p.atWord("borderstyle")) {
			p.getToken();
		} else if (p.atWord("fadein") || p.atWord("vidmode")) {
			p.getToken();
		} else if (p.atWord("showcommand")) {
			p.getToken(onOpenScript);
		} else if (p.atWord("hidecommand")) {
			p.getToken(onCloseScript);
		} else if (p.atWord("resource")) {
			urcElementBase_c *el = 0;
			if (p.atWord("Label")) {
				el = new urcElementLabel_c();
			} else if (p.atWord("Button")) {
				el = new urcElementButton_c();
			} else if (p.atWord("Field")) {
				el = new urcElementField_c();
			} else if (p.atWord("CheckBox")) {
				el = new urcElementCheckbox_c();
			} else if (p.atWord("PulldownMenuContainer")) {
				el = new urcElementPullDown_c();
			} else if (p.atWord("Slider")) {
				el = new urcElementSlider_c();
			} else if (p.atWord("FAKKBindList")) {
				el = new urcElementBindList_c();
			} else if (p.atWord("List") || p.atWord("ListBox") || p.atWord("FAKKLoadGameClass")) {
				el = new urcElementList_c();
			} else {
				p.getToken();
				el = new urcElementLabel_c();
			}
			if (el->parseURCElement(p)) {
				delete el;
				return true;
			}
			elements.push_back(el);
		} else if (p.atWord("include")) {
			str incName = p.getToken();
			parser_c inc;
			if (inc.openFile(incName.c_str())) {
				g_core->RedWarning("urc_c::parseURCBody: failed to open include file %s (in %s)\n", incName.c_str(), p.getDebugFileName());
			} else {
				if (parseURCBody(inc, false)) {
					return true;
				}
			}
		} else if (p.atWord("postinclude")) {
			str postName = p.getToken();
			if (postName.size()) {
				postIncludes.push_back(postName);
			}
		} else {
			p.getToken();
		}
	}
	return false;
}

void urc_c::translate(int dX, int dY) {
	for (u32 i = 0; i < elements.size(); i++) {
		elements[i]->translate(dX, dY);
	}
	bounds.translate(dX, dY);
}

bool urc_c::loadURCFile() {
	if (bLoaded) {
		return false;
	}
	parser_c p;
	if (p.openFile(fname)) {
		return true;
	}
	postIncludes.clear();
	if (parseURCBody(p, true)) {
		return true;
	}
	for (u32 i = 0; i < postIncludes.size(); i++) {
		parser_c postP;
		if (!postP.openFile(postIncludes[i].c_str())) {
			parseURCBody(postP, false);
		}
	}

	// MoHAA specifies 639 479 on 640x480 virtual screens
	if (bVirtualScreen) {
		virtualScreenW = (sizeX >= 638 && sizeX <= 640) ? 640 : (sizeX > 0 ? sizeX : 640);
		virtualScreenH = (sizeY >= 478 && sizeY <= 480) ? 480 : (sizeY > 0 ? sizeY : 480);
	}
	menuRect.setMinX(0.f);
	menuRect.setMinY(0.f);
	menuRect.setW((float)(bVirtualScreen ? virtualScreenW : sizeX));
	menuRect.setH((float)(bVirtualScreen ? virtualScreenH : sizeY));

	bounds.clear();
	for (u32 i = 0; i < elements.size(); i++) {
		bounds.add(elements[i]->getRect());
	}

	const int refW = bVirtualScreen ? virtualScreenW : (int)rf->getWinWidth();
	const int refH = bVirtualScreen ? virtualScreenH : (int)rf->getWinHeight();
	if (verticalAlign == VA_BOTTOM) {
		translate(0, refH - sizeY);
	}
	if (horizontalAlign == HA_RIGHT) {
		translate(refW - sizeX, 0);
	}

	bLoaded = true;
	return false;
}
