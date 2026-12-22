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
// urc_element_base.h
#ifndef __URC_ELEMENT_BASE_H__
#define __URC_ELEMENT_BASE_H__

#include <shared/rect.h>
#include <shared/str.h>
#include <shared/array.h>
#include <shared/fcolor4.h>

enum borderStyle_e {
	BS_NOT_SET,
	BS_NONE,
	BS_RAISED,
	BS_3D,
	BS_INDENT,
	BS_FULL,
	BS_HORZ,
	BS_VERT,
	BS_KCGRADIENT,
};

enum windowStyle_e {
	WS_DEFAULT = -1,
	WS_EMPTY = 0,
	WS_FILLED = 1,
	WS_GRADIENT = 2,
	WS_SHADER = 3,
	WS_TEAMCOLOR = 4,
	WS_CINEMATIC = 5,
	WS_CVAR_SHADER = 6,
	WS_LOADBAR = 7,
};

enum textAlign_e {
	TA_LEFT = 0,
	TA_CENTER = 1,
	TA_RIGHT = 2,
};

enum cvarTestMode_e {
	CTM_NONE = 0,
	CTM_SHOW = 1,
	CTM_HIDE = 2,
	CTM_ENABLE = 3,
	CTM_DISABLE = 4,
};

enum elementFadeState_e {
	EFADE_NONE = 0,
	EFADE_IN = 1,
	EFADE_OUT = 2,
};

class guiRenderer_i {
public:
	virtual ~guiRenderer_i() {}
	virtual void drawStretchPic(float x, float y, float w, float h,
		float s1, float t1, float s2, float t2, const char *matName) const = 0;
	virtual void drawStretchPicRGBA(float x, float y, float w, float h,
		float s1, float t1, float s2, float t2, const char *matName, const float *rgba) const = 0;
	virtual void drawString(class fontAPI_i *f, float x, float y, const char *s,
		float textScale = 1.f, const float *rgba = 0, bool shadowed = false) const = 0;
	virtual void fillRectRGBA(float x, float y, float w, float h, const float *rgba) const = 0;
	virtual float getMouseX() const = 0;
	virtual float getMouseY() const = 0;
	virtual float getScaleX() const = 0;
	virtual float getScaleY() const = 0;

	void drawRectRGBA(float x, float y, float w, float h, const float *bgColor, const float *fgColor, float margin) const {
		float x2 = x + margin;
		float y2 = y + margin;
		float w2 = w - margin * 2.f;
		float h2 = h - margin * 2.f;
		fillRectRGBA(x, y, w, h, fgColor);
		if (w2 > 0.f && h2 > 0.f) {
			fillRectRGBA(x2, y2, w2, h2, bgColor);
		}
	}

	void drawBorder(float x, float y, float w, float h, borderStyle_e style, float thickness, const float *borderRgba) const;
};

class urcElementBase_c {
protected:
	str name;
	str group;
	rect_c rect;
	str matName;
	str hoverMaterial;
	bool bTileShader;
	str linkCvar;
	bool linkCvarToMat;
	str font;
	str title;
	str stuffCommand;
	str hoverCommand;
	str clickSound;

	// idTech3 / RTCW .menu action script blocks
	str menuActionScript;
	str menuMouseEnterScript;
	str menuMouseExitScript;

	fcolor4_c bgColor;
	fcolor4_c fgColor;
	fcolor4_c borderColor;
	fcolor4_c focusColor;
	bool bHasFocusColor;

	windowStyle_e windowStyle;
	borderStyle_e borderStyle;
	float borderSize;

	textAlign_e textAlign;
	bool bHasExplicitTextOffset;
	float textAlignX;
	float textAlignY;
	float textScale;
	int textStyle;
	bool bAutoWrapped;

	bool bVisible;
	bool bDecoration;
	str enabledCvar;
	str cvarTest;
	cvarTestMode_e cvarTestMode;
	arraySTD_c<str> cvarTestValues;

	// Fade & rect transition animation state (RTCW fadeout/fadein/transition)
	elementFadeState_e fadeState;
	float fadeAlpha;
	int lastFadeTickMs;

	bool bInTransition;
	rect_c transStartRect;
	rect_c transEndRect;
	int transStartMs;
	int transDurationMs;

	virtual void onURCElementParsed() { }
	bool evaluateCvarTestMatch() const;
public:
	urcElementBase_c();
	virtual ~urcElementBase_c() {}

	bool parseURCElement(class parser_c &p);
	void translate(int dX, int dY);
	virtual bool parseURCProperty(class parser_c &p);

	virtual bool isClickable() const {
		return stuffCommand.size() > 0 || menuActionScript.size() > 0;
	}
	bool isInteractive() const {
		if (bDecoration || !isCurrentlyEnabled()) {
			return false;
		}
		return isClickable() || hoverMaterial.size() > 0 || hoverCommand.size() > 0 ||
			menuMouseEnterScript.size() > 0 || menuMouseExitScript.size() > 0;
	}
	virtual bool isLabel() const { return false; }
	virtual bool isField() const { return false; }
	virtual bool isCheckBox() const { return false; }
	virtual bool isPullDown() const { return false; }
	virtual bool isSlider() const { return false; }
	virtual bool isBindList() const { return false; }
	virtual bool isList() const { return false; }

	bool isCurrentlyVisible(const class urcMgr_c *pMgr) const;
	bool isCurrentlyEnabled() const;
	void updateAnimations(int nowMs);

	void renderBackgroundAndBorder(class urcMgr_c *pMgr, bool isHovered) const;
	void computeTextPosition(class fontAPI_i *f, const char *txt, const rect_c &box, float &outX, float &outY) const;
	void renderElementText(class urcMgr_c *pMgr, const char *txt, bool isHovered) const;

	virtual void onElementClicked(int mouseX, int mouseY, class urcMgr_c *pMgr) {}
	virtual void onElementMouseWheel(int delta, int mouseX, int mouseY, class urcMgr_c *pMgr) {}
	virtual bool wantsKeyCapture() const { return false; }
	virtual bool handleCapturedKey(int keyCode, class urcMgr_c *pMgr) { return false; }

	const rect_c &getRect() const { return rect; }
	void setRect(float x, float y, float w, float h) {
		rect.setMinX(x);
		rect.setMinY(y);
		rect.setW(w);
		rect.setH(h);
	}
	const char *getName() const { return name; }
	void setName(const char *s) { name = s; }
	const char *getGroup() const { return group; }
	void setGroup(const char *s) { group = s; }
	bool matchesNameOrGroup(const char *target) const;

	const char *getMatName() const { return matName; }
	void setMatName(const char *s) { matName = s; }
	void setHoverMaterial(const char *s) { hoverMaterial = s; }
	const char *getTitle() const { return title; }
	void setTitle(const char *s) { title = s; }
	const char *getFontName() const { return font; }
	void setFontName(const char *s) { font = s; }
	const char *getLinkCvar() const { return linkCvar; }
	void setLinkCvar(const char *s);
	void setLinkCvarToShader(bool b) { linkCvarToMat = b; }

	void setVisible(bool v) {
		bVisible = v;
		if (v && fadeAlpha <= 0.f && fadeState == EFADE_NONE) {
			fadeAlpha = 1.f;
		}
	}
	bool getVisibleFlag() const { return bVisible; }
	void setDecoration(bool d) { bDecoration = d; }
	bool isDecoration() const { return bDecoration; }

	void setWindowStyle(windowStyle_e ws) { windowStyle = ws; }
	void setBorderStyle(borderStyle_e bs) { borderStyle = bs; }
	void setBorderSize(float s) { borderSize = s; }
	void setBgColor(const fcolor4_c &c) { bgColor = c; }
	void setFgColor(const fcolor4_c &c) { fgColor = c; }
	void setBorderColor(const fcolor4_c &c) { borderColor = c; }
	void setFocusColor(const fcolor4_c &c) { focusColor = c; bHasFocusColor = true; }
	const fcolor4_c &getFgColor() const { return fgColor; }
	const fcolor4_c &getBgColor() const { return bgColor; }

	void setTextAlign(textAlign_e a) { textAlign = a; }
	void setExplicitTextOffset(float ox, float oy) {
		bHasExplicitTextOffset = true;
		textAlignX = ox;
		textAlignY = oy;
	}
	void setTextScale(float s) { textScale = s; }
	float getTextScale() const { return textScale; }
	void setTextStyle(int st) { textStyle = st; }
	void setAutoWrapped(bool w) { bAutoWrapped = w; }

	void setCvarTest(const char *cv) { cvarTest = cv; }
	void setCvarTestMode(cvarTestMode_e m, const arraySTD_c<str> &vals) {
		cvarTestMode = m;
		cvarTestValues = vals;
	}

	void setStuffCommand(const char *s) { stuffCommand = s; }
	void setHoverCommand(const char *s) { hoverCommand = s; }
	void setMenuActionScript(const char *s) { menuActionScript = s; }
	void setMenuMouseEnterScript(const char *s) { menuMouseEnterScript = s; }
	void setMenuMouseExitScript(const char *s) { menuMouseExitScript = s; }

	virtual const char *getStuffCommand() const { return stuffCommand; }
	virtual const char *getHoverCommand() const { return hoverCommand; }
	const char *getMenuActionScript() const { return menuActionScript; }
	const char *getMenuMouseEnterScript() const { return menuMouseEnterScript; }
	const char *getMenuMouseExitScript() const { return menuMouseExitScript; }

	void startFade(elementFadeState_e mode, int nowMs);
	void startTransition(const rect_c &fromR, const rect_c &toR, int durationMs, int nowMs);
	void finalizeElementSetup() { onURCElementParsed(); }

	virtual void renderURCElement(class urcMgr_c *pMgr) = 0;
};

#endif // __URC_ELEMENT_BASE_H__
