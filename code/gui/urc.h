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
// urc.h
#ifndef __URC_H__
#define __URC_H__

#include <shared/str.h>
#include <shared/rect.h>
#include <shared/array.h>
#include <shared/fcolor4.h>
#include "urc_element_base.h"

class urcNameMapping_c {
protected:
	str fname;
	str name;

public:
	void setFName(const char *s) { fname = s; }
	void setName(const char *s) { name = s; }
	const char *getName() const { return name; }
	const char *getFName() const { return fname; }
};

enum verticalAlign_e {
	VA_DEFAULT,
	VA_TOP,
	VA_BOTTOM,
};

enum horizontalAlign_e {
	HA_DEFAULT,
	HA_RIGHT,
	HA_LEFT,
};

class urc_c : public urcNameMapping_c {
	urc_c *hashNext;
	arraySTD_c<class urcElementBase_c*> elements;
	verticalAlign_e verticalAlign;
	horizontalAlign_e horizontalAlign;
	rect_c bounds;
	rect_c menuRect;
	int sizeX, sizeY;
	bool bVirtualScreen;
	bool bFullScreen;
	bool bPopup;
	bool bLoaded;
	int virtualScreenW, virtualScreenH;

	fcolor4_c bgFillColor;
	fcolor4_c bgColor;
	fcolor4_c fgColor;
	fcolor4_c focusColor;
	fcolor4_c borderColor;
	borderStyle_e borderStyle;
	float borderSize;
	windowStyle_e windowStyle;
	str backgroundMaterial;

	str onOpenScript;
	str onCloseScript;
	str onEscScript;
	arraySTD_c<str> postIncludes;

	class urcElementBase_c *hoveredElement;

	bool parseURCBody(class parser_c &p, bool parseHeader);
	bool filterURCElement(const class urcElementBase_c *el, const class urcMgr_c *pMgr) const;
public:
	urc_c();
	~urc_c();

	void setHashNext(urc_c *h) { hashNext = h; }
	urc_c *getHashNext() { return hashNext; }

	u32 getNumElements() const { return elements.size(); }
	class urcElementBase_c *getElement(u32 idx) { return elements[idx]; }
	const class urcElementBase_c *getElement(u32 idx) const { return elements[idx]; }
	void addElement(class urcElementBase_c *el) { elements.push_back(el); }

	bool isUsingVirtualScreen() const { return bVirtualScreen; }
	void setVirtualScreen(bool b, int vw = 640, int vh = 480) {
		bVirtualScreen = b;
		virtualScreenW = vw;
		virtualScreenH = vh;
	}
	bool isFullScreen() const { return bFullScreen; }
	void setFullScreen(bool b) { bFullScreen = b; }
	bool isPopup() const { return bPopup; }
	void setPopup(bool b) { bPopup = b; }
	void setLoaded(bool b) { bLoaded = b; }
	bool isLoaded() const { return bLoaded; }

	void setMenuRect(float x, float y, float w, float h) {
		menuRect.setMinX(x);
		menuRect.setMinY(y);
		menuRect.setW(w);
		menuRect.setH(h);
		sizeX = (int)w;
		sizeY = (int)h;
	}
	const rect_c &getMenuRect() const { return menuRect; }

	void setBgFillColor(const fcolor4_c &c) { bgFillColor = c; }
	void setBgColor(const fcolor4_c &c) { bgColor = c; }
	void setFgColor(const fcolor4_c &c) { fgColor = c; }
	void setFocusColor(const fcolor4_c &c) { focusColor = c; }
	const fcolor4_c &getFocusColor() const { return focusColor; }
	void setBorderColor(const fcolor4_c &c) { borderColor = c; }
	void setBorderStyle(borderStyle_e bs) { borderStyle = bs; }
	void setBorderSize(float s) { borderSize = s; }
	void setWindowStyle(windowStyle_e ws) { windowStyle = ws; }
	void setBackgroundMaterial(const char *s) { backgroundMaterial = s; }

	void setOnOpenScript(const char *s) { onOpenScript = s; }
	void setOnCloseScript(const char *s) { onCloseScript = s; }
	void setOnEscScript(const char *s) { onEscScript = s; }
	const char *getOnOpenScript() const { return onOpenScript; }
	const char *getOnCloseScript() const { return onCloseScript; }
	const char *getOnEscScript() const { return onEscScript; }

	void clearHoverState() { hoveredElement = 0; }

	void translate(int dX, int dY);

	void drawURC(class urcMgr_c *pMgr);
	bool loadURCFile();
	void onKeyDown(int keyCode, class urcMgr_c *mgr);
	bool onMouseDown(int keyCode, int mouseX, int mouseY, class urcMgr_c *mgr);
	bool onMouseMove(int mouseX, int mouseY, class urcMgr_c *mgr);
	bool onMouseWheel(int delta, int mouseX, int mouseY, class urcMgr_c *mgr);

	int getVirtualScreenW() const { return virtualScreenW; }
	int getVirtualScreenH() const { return virtualScreenH; }
};

#endif // __URC_H__
