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
// urc_mgr.cpp - Ultimate ResourCe & idTech3/RTCW .menu manager
#include "urc_mgr.h"
#include "urc_menu_def_parser.h"
#include "urc_element_field.h"
#include "urc_element_pulldown.h"
#include "urc_element_slider.h"
#include <math.h>
#include <stdlib.h>
#include <client/keyCodes.h>
#include <api/vfsAPI.h>
#include <api/rAPI.h>
#include <api/fontAPI.h>
#include <api/guiAPI.h>
#include <api/cvarAPI.h>
#include <api/clientAPI.h>
#include <shared/parser.h>
#include <shared/autoCVar.h>
#include <shared/startupProfile.h>

extern clAPI_s *g_client;

static aCvar_c urc_printVirtualScreenSize("urc_printVirtualScreenSize", "0");

urcMgr_c::urcMgr_c() {
	activeField = 0;
	activePullDown = 0;
	activeSlider = 0;
	activeKeyCapture = 0;
	curGUIRenderer = 0;
	cursorMaterial = "gfx/2d/mouse_cursor.tga";
	gradientBarMaterial = "ui/assets/gradientbar2.tga";
	bLocalizationLoaded = false;
}

void urcMgr_c::registerPreloadedMenu(urc_c *menu) {
	if (!menu || !menu->getName() || !menu->getName()[0]) {
		return;
	}
	const char *mname = menu->getName();
	if (loaded.getEntry(mname) != 0) {
		// Keep first registered menuDef with that internal name
		delete menu;
		return;
	}
	loaded.addObject(menu);

	if (nameCache.getEntry(mname) == 0) {
		urcNameMappingCache_c *c = new urcNameMappingCache_c();
		c->setName(mname);
		c->setFName(menu->getFName());
		nameCache.addObject(c);
	}
}

void urcMgr_c::precacheURCFile(const char *fname) {
	QIO_PROFILE_SCOPE(fname, g_core->Milliseconds);
	parser_c p;
	if (p.openFile(fname))
		return;
	if (!p.atWord("menu"))
		return;
	str name = p.getToken();
	if (!name.size())
		return;
	g_core->Print("URC file %s has menu %s\n", fname, name.c_str());
	urcNameMappingCache_c *c = nameCache.getEntry(name);
	if (c == 0) {
		c = new urcNameMappingCache_c();
		c->setName(name);
		nameCache.addObject(c);
		c->setFName(fname);
	}
}

void urcMgr_c::precacheURCFiles() {
	QIO_PROFILE_SCOPE("GUI.PrecacheURCFiles", g_core->Milliseconds);
	int numFiles = 0;
	char **fnames = 0;
	QIO_PROFILE_CALL("GUI.ListURCFiles", g_core->Milliseconds, fnames = g_vfs->FS_ListFiles("ui/", "urc", &numFiles));
	if (fnames != 0 && numFiles > 0) {
		// Pass 1: top-level ui/<name>.urc menus take precedence over nested backup/mod subtrees.
		for (int i = 0; i < numFiles; i++) {
			const char *fname = fnames[i];
			if (strchr(fname, '/') == 0 && strchr(fname, '\\') == 0) {
				str fullPath = "ui/";
				fullPath.append(fname);
				precacheURCFile(fullPath);
			}
		}
		// Pass 2: nested subdirectories (skipping ui/original/* backup copies).
		for (int i = 0; i < numFiles; i++) {
			const char *fname = fnames[i];
			if (strchr(fname, '/') == 0 && strchr(fname, '\\') == 0) {
				continue;
			}
			if (!_strnicmp(fname, "original/", 9) || !_strnicmp(fname, "original\\", 9)) {
				continue;
			}
			str fullPath = "ui/";
			fullPath.append(fname);
			precacheURCFile(fullPath);
		}
		g_vfs->FS_FreeFileList(fnames);
	}

	// Pass 3: idTech3 Team Arena / RTCW / CoD1 / CoD2 .menu lists (ui/menus.txt, ui/ingame.txt, ui_mp/menus.txt)
	bool loadedMenuList = false;
	if (g_vfs->FS_FileExists("ui/menus.txt")) {
		URC_LoadMenuDefListFile("ui/menus.txt", this);
		loadedMenuList = true;
	}
	if (g_vfs->FS_FileExists("ui/ingame.txt")) {
		URC_LoadMenuDefListFile("ui/ingame.txt", this);
		loadedMenuList = true;
	}
	if (!loadedMenuList && g_vfs->FS_FileExists("ui_mp/menus.txt")) {
		URC_LoadMenuDefListFile("ui_mp/menus.txt", this);
		loadedMenuList = true;
		if (g_vfs->FS_FileExists("ui_mp/ingame.txt")) {
			URC_LoadMenuDefListFile("ui_mp/ingame.txt", this);
		}
	}
	if (loadedMenuList && g_cvars) {
		g_cvars->Cvar_Get("ui_multiplayer", "0", 0);
		g_cvars->Cvar_Get("ui_campaign", "american", 0);
		g_cvars->Cvar_Get("g_gameskill", "1", 0);
		g_cvars->Cvar_Get("com_playerProfile", "default", 0);
		g_cvars->Cvar_Get("ui_playerProfileCount", "1", 0);
		g_cvars->Cvar_Get("shortversion", "1.0", 0);
		g_cvars->Cvar_Get("r_rendererInUse", "dx9", 0);
		g_cvars->Cvar_Get("r_ignorehwgamma", "0", 0);
		g_cvars->Cvar_Get("mis_none", "0", 0);
		char misName[16];
		for (int m = 1; m <= 10; m++) {
			sprintf(misName, "mis_%02d", m);
			g_cvars->Cvar_Get(misName, "9", 0);
		}
	}
}

void urcMgr_c::setLocalizedString(const char *key, const char *val) {
	if (!key || !key[0] || !val) {
		return;
	}
	urcLocalizationEntry_c *existing = localizationTable.getEntry(key);
	if (existing) {
		existing->setValue(val);
		return;
	}
	urcLocalizationEntry_c *en = new urcLocalizationEntry_c(key, val);
	localizationTable.addObject(en);
}

static void URC_ExtractCategoryUpper(const char *relName, char *outCat, int maxOut) {
	const char *base = relName;
	for (const char *s = relName; *s; s++) {
		if (*s == '/' || *s == '\\') {
			base = s + 1;
		}
	}
	int o = 0;
	for (const char *s = base; *s && *s != '.' && o + 1 < maxOut; s++) {
		char c = *s;
		if (c >= 'a' && c <= 'z') {
			c = (char)(c - 'a' + 'A');
		}
		outCat[o++] = c;
	}
	outCat[o] = 0;
}

static void URC_ParseStringEdBuffer(const char *buf, int len, const char *catUpper, urcMgr_c *mgr) {
	if (!buf || len <= 0 || !catUpper || !catUpper[0]) {
		return;
	}
	char curRef[128];
	curRef[0] = 0;
	char fullKey[256];
	str unescapedVal;

	const char *p = buf;
	const char *end = buf + len;
	while (p < end) {
		while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
			p++;
		}
		if (p >= end) {
			break;
		}
		if (p + 1 < end && p[0] == '/' && p[1] == '/') {
			while (p < end && *p != '\n') p++;
			continue;
		}
		const char *tokStart = p;
		while (p < end && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && *p != '"') {
			p++;
		}
		int tokLen = (int)(p - tokStart);
		if (tokLen == 9 && !_strnicmp(tokStart, "REFERENCE", 9)) {
			while (p < end && (*p == ' ' || *p == '\t')) p++;
			if (p < end && *p == '"') {
				p++;
				int r = 0;
				while (p < end && *p != '"' && *p != '\r' && *p != '\n') {
					if (r + 1 < (int)sizeof(curRef)) curRef[r++] = *p;
					p++;
				}
				curRef[r] = 0;
				if (p < end && *p == '"') p++;
			} else {
				int r = 0;
				while (p < end && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
					if (r + 1 < (int)sizeof(curRef)) curRef[r++] = *p;
					p++;
				}
				curRef[r] = 0;
			}
		} else if (tokLen >= 5 && !_strnicmp(tokStart, "LANG_", 5)) {
			const bool isEnglish = (tokLen == 12 && !_strnicmp(tokStart, "LANG_ENGLISH", 12));
			while (p < end && (*p == ' ' || *p == '\t')) p++;
			if (p < end && *p == '"') {
				p++;
				const char *lineEnd = p;
				while (lineEnd < end && *lineEnd != '\r' && *lineEnd != '\n') {
					lineEnd++;
				}
				const char *closeQuote = lineEnd;
				while (closeQuote > p && *(closeQuote - 1) != '"') {
					closeQuote--;
				}
				if (closeQuote > p && *(closeQuote - 1) == '"') {
					closeQuote--;
				}
				unescapedVal.clear();
				while (p < closeQuote) {
					if (*p == '\\' && p + 1 < closeQuote) {
						char esc = p[1];
						if (esc == 'n') unescapedVal.appendChar('\n');
						else if (esc == 't') unescapedVal.appendChar('\t');
						else if (esc == 'r') {}
						else unescapedVal.appendChar(esc);
						p += 2;
					} else {
						unescapedVal.appendChar(*p);
						p++;
					}
				}
				p = lineEnd;
				if (curRef[0] && _stricmp(unescapedVal.c_str(), "#same") != 0) {
					sprintf(fullKey, "@%s_%s", catUpper, curRef);
					if (isEnglish || !mgr->hasLocalizedString(fullKey)) {
						mgr->setLocalizedString(fullKey, unescapedVal.c_str());
					}
				}
			}
		}
		while (p < end && *p != '\n') {
			p++;
		}
	}
}

void urcMgr_c::ensureLocalizationLoaded() {
	if (bLocalizationLoaded) {
		return;
	}
	bLocalizationLoaded = true;
	if (g_vfs->FS_FileExists("global/localization.txt")) {
		parser_c p;
		if (!p.openFile("global/localization.txt")) {
			while (!p.atEOF()) {
				if (p.atChar('{')) {
					str key = p.getToken();
					str val = p.getToken();
					p.atChar('}');
					if (key.size() > 0 && val.size() > 0) {
						setLocalizedString(key.c_str(), val.c_str());
					}
				} else {
					p.getToken();
				}
			}
		}
	}

	int numStrFiles = 0;
	char **strFiles = g_vfs->FS_ListFiles("localizedstrings/", ".str", &numStrFiles);
	if (strFiles && numStrFiles > 0) {
		for (int i = 0; i < numStrFiles; i++) {
			const char *rel = strFiles[i];
			if (!rel || !rel[0]) continue;
			// Skip non-English subdirectories when localizedstrings/<lang>/ layout is used
			const char *slash = strchr(rel, '/');
			if (!slash) slash = strchr(rel, '\\');
			if (slash) {
				int dirLen = (int)(slash - rel);
				if (dirLen != 7 || _strnicmp(rel, "english", 7) != 0) {
					continue;
				}
			}
			char catUpper[128];
			URC_ExtractCategoryUpper(rel, catUpper, sizeof(catUpper));
			if (!catUpper[0]) continue;
			str fullPath = "localizedstrings/";
			fullPath.append(rel);
			char *rawBuf = 0;
			int len = g_vfs->FS_ReadFile(fullPath.c_str(), (void**)&rawBuf);
			if (len > 0 && rawBuf) {
				URC_ParseStringEdBuffer(rawBuf, len, catUpper, this);
				g_vfs->FS_FreeFile(rawBuf);
			}
		}
		g_vfs->FS_FreeFileList(strFiles);
	}
}

const char *urcMgr_c::localizeText(const char *raw) {
	if (!raw || !raw[0]) {
		return "";
	}
	ensureLocalizationLoaded();
	static char strippedBuf[512];
	const char *lookup = raw;
	int len = (int)strlen(raw);
	if (len > 4 && raw[0] == '$' && raw[1] == '$' && raw[len - 1] == '$' && raw[len - 2] == '$') {
		int innerLen = len - 4;
		if (innerLen >= (int)sizeof(strippedBuf)) {
			innerLen = (int)sizeof(strippedBuf) - 1;
		}
		memcpy(strippedBuf, raw + 2, innerLen);
		strippedBuf[innerLen] = 0;
		lookup = strippedBuf;
	}
	const urcLocalizationEntry_c *found = localizationTable.getEntry(lookup);
	if (found) {
		return found->getValue();
	}
	return lookup;
}

const char *urcMgr_c::findAnyAvailableMenuName() const {
	if (hasPreCachedMenu("ingame")) return "ingame";
	if (hasPreCachedMenu("main")) return "main";
	if (hasPreCachedMenu("advancedoptions")) return "advancedoptions";
	if (nameCache.size() > 0) return nameCache[0]->getName();
	return 0;
}

const char *urcMgr_c::findURCInternalNameForURCFileName(const char *fname) const {
	for (u32 i = 0; i < nameCache.size(); i++) {
		const urcNameMappingCache_c *c = nameCache[i];
		if (!_stricmp(c->getFName(), fname))
			return c->getName();
	}
	return 0;
}

const char *urcMgr_c::getURCFileNameForURCInternalName(const char *internalName) const {
	const urcNameMappingCache_c *c = nameCache.getEntry(internalName);
	if (c == 0) {
		static str tmp;
		tmp = "ui/";
		tmp.append(internalName);
		tmp.append(".urc");
		return tmp;
	}
	return c->getFName();
}

static void URC_NormalizeFlipDrawRect(float &x, float &y, float &w, float &h, float &s1, float &t1, float &s2, float &t2) {
	if (w < 0.f) {
		w = -w;
		float ts = s1; s1 = s2; s2 = ts;
	}
	if (h < 0.f) {
		h = -h;
		float tt = t1; t1 = t2; t2 = tt;
	}
}

class guiRendererDefault_c : public guiRenderer_i {
	float mX, mY;
public:
	guiRendererDefault_c() : mX(0.f), mY(0.f) {}
	void setMousePosReal(float x, float y) {
		mX = x;
		mY = y;
	}
	virtual void drawStretchPic(float x, float y, float w, float h,
		float s1, float t1, float s2, float t2, const char *matName) const {
		URC_NormalizeFlipDrawRect(x, y, w, h, s1, t1, s2, t2);
		rf->drawStretchPic(x, y, w, h, s1, t1, s2, t2, matName);
	}
	virtual void drawStretchPicRGBA(float x, float y, float w, float h,
		float s1, float t1, float s2, float t2, const char *matName, const float *rgba) const {
		URC_NormalizeFlipDrawRect(x, y, w, h, s1, t1, s2, t2);
		rf->set2DColor(rgba);
		rf->drawStretchPic(x, y, w, h, s1, t1, s2, t2, matName);
		rf->set2DColor(0);
	}
	virtual void drawString(class fontAPI_i *f, float x, float y, const char *s,
		float textScale, const float *rgba, bool shadowed) const {
		if (!f || !s || !s[0]) return;
		if (shadowed) {
			float sh[4] = { 0.f, 0.f, 0.f, rgba ? (rgba[3] * 0.75f) : 0.75f };
			rf->set2DColor(sh);
			f->drawString(x + 1.f, y + 1.f, s, textScale, textScale, false);
		}
		if (rgba) {
			rf->set2DColor(rgba);
		}
		f->drawString(x, y, s, textScale, textScale);
		if (rgba || shadowed) {
			rf->set2DColor(0);
		}
	}
	virtual void fillRectRGBA(float x, float y, float w, float h, const float *rgba) const {
		if (w <= 0.f || h <= 0.f) return;
		rf->set2DColor(rgba);
		rf->drawStretchPic(x, y, w, h, 0.f, 0.f, 1.f, 1.f, "(1 1 1)");
		rf->set2DColor(0);
	}
	virtual float getMouseX() const { return mX; }
	virtual float getMouseY() const { return mY; }
	virtual float getScaleX() const { return 1.f; }
	virtual float getScaleY() const { return 1.f; }
};

class guiRendererVirtualScreen_c : public guiRenderer_i {
	float mX, mY;
	float virtualWidth;
	float virtualHeight;
	float fracX;
	float fracY;
public:
	guiRendererVirtualScreen_c() : mX(0.f), mY(0.f), virtualWidth(640.f), virtualHeight(480.f), fracX(1.f), fracY(1.f) {}
	void configure(float vw, float vh) {
		virtualWidth = (vw > 1.f) ? vw : 640.f;
		virtualHeight = (vh > 1.f) ? vh : 480.f;
		float rw = (float)rf->getWinWidth();
		float rh = (float)rf->getWinHeight();
		fracX = (rw > 1.f) ? (rw / virtualWidth) : 1.f;
		fracY = (rh > 1.f) ? (rh / virtualHeight) : 1.f;
	}
	void setMousePosReal(float x, float y) {
		mX = x / fracX;
		mY = y / fracY;
	}
	virtual void drawStretchPic(float x, float y, float w, float h,
		float s1, float t1, float s2, float t2, const char *matName) const {
		URC_NormalizeFlipDrawRect(x, y, w, h, s1, t1, s2, t2);
		rf->drawStretchPic(x * fracX, y * fracY, w * fracX, h * fracY, s1, t1, s2, t2, matName);
	}
	virtual void drawStretchPicRGBA(float x, float y, float w, float h,
		float s1, float t1, float s2, float t2, const char *matName, const float *rgba) const {
		URC_NormalizeFlipDrawRect(x, y, w, h, s1, t1, s2, t2);
		rf->set2DColor(rgba);
		rf->drawStretchPic(x * fracX, y * fracY, w * fracX, h * fracY, s1, t1, s2, t2, matName);
		rf->set2DColor(0);
	}
	virtual void fillRectRGBA(float x, float y, float w, float h, const float *rgba) const {
		if (w <= 0.f || h <= 0.f) return;
		rf->set2DColor(rgba);
		rf->drawStretchPic(x * fracX, y * fracY, w * fracX, h * fracY, 0.f, 0.f, 1.f, 1.f, "(1 1 1)");
		rf->set2DColor(0);
	}
	virtual void drawString(class fontAPI_i *f, float x, float y, const char *s,
		float textScale, const float *rgba, bool shadowed) const {
		if (!f || !s || !s[0]) return;
		const float sx = fracX * textScale;
		const float sy = fracY * textScale;
		const float px = x * fracX;
		const float py = y * fracY;
		if (shadowed) {
			float sh[4] = { 0.f, 0.f, 0.f, rgba ? (rgba[3] * 0.75f) : 0.75f };
			rf->set2DColor(sh);
			f->drawString(px + fracX, py + fracY, s, sx, sy, false);
		}
		if (rgba) {
			rf->set2DColor(rgba);
		}
		f->drawString(px, py, s, sx, sy);
		if (rgba || shadowed) {
			rf->set2DColor(0);
		}
	}
	virtual float getMouseX() const { return mX; }
	virtual float getMouseY() const { return mY; }
	virtual float getScaleX() const { return fracX; }
	virtual float getScaleY() const { return fracY; }
};

void urcMgr_c::setupGUIRendererFor(const class urc_c *urc) {
	if (urc && urc->isUsingVirtualScreen()) {
		static guiRendererVirtualScreen_c rv;
		rv.configure((float)urc->getVirtualScreenW(), (float)urc->getVirtualScreenH());
		if (urc_printVirtualScreenSize.getInt()) {
			g_core->Print("urcMgr_c::setupGUIRendererFor: urc %s (%s) virtual screen %i %i\n",
				urc->getName(), urc->getFName(), urc->getVirtualScreenW(), urc->getVirtualScreenH());
		}
		rv.setMousePosReal((float)gui->getMouseX(), (float)gui->getMouseY());
		curGUIRenderer = &rv;
	} else {
		static guiRendererDefault_c rd;
		rd.setMousePosReal((float)gui->getMouseX(), (float)gui->getMouseY());
		curGUIRenderer = &rd;
	}
}

int urcMgr_c::findFirstVisibleStackIndex() const {
	if (stack.size() == 0) {
		return 0;
	}
	for (int i = (int)stack.size() - 1; i >= 0; i--) {
		if (stack[i]->isFullScreen()) {
			return i;
		}
	}
	return 0;
}

void urcMgr_c::drawURCs() {
	if (stack.size() == 0) {
		return;
	}
	int startIdx = findFirstVisibleStackIndex();
	for (u32 i = (u32)startIdx; i < stack.size(); i++) {
		setupGUIRendererFor(stack[i]);
		stack[i]->drawURC(this);
	}
	if (activePullDown) {
		setupGUIRendererFor(stack[stack.size() - 1]);
		activePullDown->drawActivePullDown(this);
	}
}

bool urcMgr_c::isMenuOnStack(const char *internalName) const {
	if (!internalName || !internalName[0]) {
		return false;
	}
	for (u32 i = 0; i < stack.size(); i++) {
		if (!_stricmp(stack[i]->getName(), internalName)) {
			return true;
		}
	}
	return false;
}

void urcMgr_c::popAllMenus() {
	for (int i = (int)stack.size() - 1; i >= 0; i--) {
		stack[i]->clearHoverState();
	}
	stack.clear();
	setActiveField(0);
	setActiveSlider(0);
	setActiveKeyCapture(0);
}

void urcMgr_c::popMenu() {
	if (stack.size() == 0) {
		return;
	}
	urc_c *top = stack[stack.size() - 1];
	top->clearHoverState();
	const char *closeScr = top->getOnCloseScript();
	stack.pop_back();
	setActiveField(0);
	setActiveSlider(0);
	setActiveKeyCapture(0);
	if (closeScr && closeScr[0]) {
		executeMenuScript(top, 0, closeScr);
	}
}

void urcMgr_c::closeMenuByName(const char *name) {
	if (!name || !name[0]) {
		return;
	}
	if (!_stricmp(name, "_all_")) {
		popAllMenus();
		return;
	}
	for (int i = (int)stack.size() - 1; i >= 0; i--) {
		if (!_stricmp(stack[i]->getName(), name)) {
			urc_c *closing = stack[i];
			closing->clearHoverState();
			stack.erase(i);
			setActiveField(0);
			setActiveSlider(0);
			setActiveKeyCapture(0);
			const char *closeScr = closing->getOnCloseScript();
			if (closeScr && closeScr[0]) {
				executeMenuScript(closing, 0, closeScr);
			}
			return;
		}
	}
}

static bool URC_IsOpenableMenu(const urc_c *urc) {
	if (urc == 0) {
		return false;
	}
	if (urc->getNumElements() > 0) {
		return true;
	}
	const char *openScr = urc->getOnOpenScript();
	return (openScr != 0 && openScr[0] != 0);
}

void urcMgr_c::pushMenu(const char *name) {
	if (!name || !name[0]) {
		return;
	}
	// RTCW credit.menu uses "open menu" to return to "main"
	if (!_stricmp(name, "menu") && !hasPreCachedMenu("menu") && hasPreCachedMenu("main")) {
		name = "main";
	}
	urc_c *urc = registerURC(name);
	if (!URC_IsOpenableMenu(urc)) {
		const char *fixedName = findURCInternalNameForURCFileName(name);
		if (fixedName == 0) {
			str tmp = "ui/";
			tmp.append(name);
			fixedName = findURCInternalNameForURCFileName(tmp);
		}
		if (fixedName) {
			urc = registerURC(fixedName);
		}
		if (!URC_IsOpenableMenu(urc)) {
			g_core->RedWarning("Pushmenu: %s is not a valid menu\n", name);
			return;
		}
		name = fixedName;
	}
	// If already open on stack, move to top instead of duplicating
	for (u32 i = 0; i < stack.size(); i++) {
		if (stack[i] == urc) {
			stack.erase(i);
			break;
		}
	}
	urc->clearHoverState();
	g_core->Print("Pushmenu: pushing %s\n", name);
	stack.push_back(urc);
	setActiveField(0);
	setActiveSlider(0);
	setActiveKeyCapture(0);

	const char *openScr = urc->getOnOpenScript();
	if (openScr && openScr[0]) {
		executeMenuScript(urc, 0, openScr);
	}
}

static void URC_ReplaceSubstr(str &s, const char *from, const char *to) {
	const char *src = s.c_str();
	const char *hit = strstr(src, from);
	if (!hit) {
		return;
	}
	str out;
	if (hit > src) {
		out.setFromTo(src, hit);
	}
	out.append(to);
	out.append(hit + strlen(from));
	s = out;
}

static void URC_RemapCoD2CutsceneStubMap(str &cmd) {
	struct stubMapRemap_s {
		const char *stubCmd;
		const char *targetBsp;
		const char *playCmd;
	};
	static const stubMapRemap_s s_remaps[] = {
		{ "map movie_eastern",       "maps/moscow.d3dbsp",           "spdevmap moscow" },
		{ "map movie_africa",        "maps/decoytrenches.d3dbsp",    "spdevmap decoytrenches" },
		{ "map slideshow_earlygrad", "maps/tankhunt.d3dbsp",         "spdevmap tankhunt" },
		{ "map slideshow_lategrad",  "maps/downtown_assault.d3dbsp", "spdevmap downtown_assault" },
		{ "map slideshow_libya",     "maps/libya.d3dbsp",            "spdevmap libya" },
		{ "map slideshow_tunisia",   "maps/toujane_ride.d3dbsp",     "spdevmap toujane_ride" },
		{ "map movie_europe",        "maps/duhoc_assault.d3dbsp",    "spdevmap duhoc_assault" },
		{ "map slideshow_caen",      "maps/beltot.d3dbsp",           "spdevmap beltot" },
		{ "map slideshow_bergstein", "maps/bergstein.d3dbsp",        "spdevmap bergstein" },
		{ "map slideshow_rhine",     "maps/rhine.d3dbsp",            "spdevmap rhine" }
	};
	const int numRemaps = (int)(sizeof(s_remaps) / sizeof(s_remaps[0]));
	for (int i = 0; i < numRemaps; i++) {
		if (strstr(cmd.c_str(), s_remaps[i].stubCmd) &&
			g_vfs->FS_FileExists(s_remaps[i].targetBsp)) {
			URC_ReplaceSubstr(cmd, s_remaps[i].stubCmd, s_remaps[i].playCmd);
		}
	}
}

static void URC_ApplyColorToTarget(urcElementBase_c *el, const char *channel, const fcolor4_c &col) {
	if (!_stricmp(channel, "backcolor")) {
		el->setBgColor(col);
	} else if (!_stricmp(channel, "forecolor")) {
		el->setFgColor(col);
	} else if (!_stricmp(channel, "bordercolor")) {
		el->setBorderColor(col);
	}
}

void urcMgr_c::executeMenuScript(urc_c *contextMenu, class urcElementBase_c *contextItem, const char *script) {
	if (!script || !script[0]) {
		return;
	}
	parser_c p(script);
	const int nowMs = g_core->Milliseconds();

	while (!p.atEOF()) {
		if (p.atChar(';')) {
			continue;
		}
		str cmd = p.getToken(";");
		if (!cmd.size()) {
			continue;
		}

		if (!_stricmp(cmd.c_str(), "open")) {
			str target = p.getToken(";");
			if (target.size()) {
				pushMenu(target.c_str());
			}
		} else if (!_stricmp(cmd.c_str(), "close")) {
			str target = p.getToken(";");
			if (target.size()) {
				closeMenuByName(target.c_str());
			}
		} else if (!_stricmp(cmd.c_str(), "show") || !_stricmp(cmd.c_str(), "hide")) {
			const bool makeVis = !_stricmp(cmd.c_str(), "show");
			str target = p.getToken(";");
			if (contextMenu && target.size()) {
				for (u32 i = 0; i < contextMenu->getNumElements(); i++) {
					urcElementBase_c *el = contextMenu->getElement(i);
					if (el->matchesNameOrGroup(target.c_str())) {
						el->setVisible(makeVis);
					}
				}
			}
		} else if (!_stricmp(cmd.c_str(), "fadein") || !_stricmp(cmd.c_str(), "fadeout")) {
			const elementFadeState_e mode = !_stricmp(cmd.c_str(), "fadein") ? EFADE_IN : EFADE_OUT;
			str target = p.getToken(";");
			if (contextMenu && target.size()) {
				for (u32 i = 0; i < contextMenu->getNumElements(); i++) {
					urcElementBase_c *el = contextMenu->getElement(i);
					if (el->matchesNameOrGroup(target.c_str())) {
						el->startFade(mode, nowMs);
					}
				}
			}
		} else if (!_stricmp(cmd.c_str(), "setitemcolor")) {
			str target = p.getToken(";");
			str chan = p.getToken(";");
			fcolor4_c col;
			col.set(p.getFloat(), p.getFloat(), p.getFloat(), p.getFloat());
			if (contextMenu && target.size()) {
				for (u32 i = 0; i < contextMenu->getNumElements(); i++) {
					urcElementBase_c *el = contextMenu->getElement(i);
					if (el->matchesNameOrGroup(target.c_str())) {
						URC_ApplyColorToTarget(el, chan.c_str(), col);
					}
				}
			}
		} else if (!_stricmp(cmd.c_str(), "setcolor")) {
			str chan = p.getToken(";");
			fcolor4_c col;
			col.set(p.getFloat(), p.getFloat(), p.getFloat(), p.getFloat());
			if (contextItem) {
				URC_ApplyColorToTarget(contextItem, chan.c_str(), col);
			}
		} else if (!_stricmp(cmd.c_str(), "setcvar") || !_stricmp(cmd.c_str(), "setdvar")) {
			str cv = p.getToken(";");
			str val = p.getToken(";");
			if (cv.size()) {
				if (!_stricmp(cv.c_str(), "ui_selected_map")) {
					URC_RemapCoD2CutsceneStubMap(val);
				}
				g_cvars->Cvar_Set(cv.c_str(), val.c_str());
			}
		} else if (!_stricmp(cmd.c_str(), "execOnDvarFloatValue") || !_stricmp(cmd.c_str(), "execOnCvarFloatValue")) {
			str dv = p.getToken(";");
			float testVal = p.getFloat();
			str execCmd = p.getToken(";");
			if (dv.size() && execCmd.size()) {
				char cur[128];
				cur[0] = 0;
				g_cvars->Cvar_VariableStringBuffer(dv.c_str(), cur, sizeof(cur));
				if (fabs(atof(cur) - (double)testVal) < 0.0001) {
					g_core->Cbuf_AddText(execCmd.c_str());
					g_core->Cbuf_AddText("\n");
				}
			}
		} else if (!_stricmp(cmd.c_str(), "execOnDvarIntValue") || !_stricmp(cmd.c_str(), "execOnCvarIntValue")) {
			str dv = p.getToken(";");
			int testVal = p.getInteger();
			str execCmd = p.getToken(";");
			if (dv.size() && execCmd.size()) {
				if (g_cvars->Cvar_VariableIntegerValue(dv.c_str()) == testVal) {
					g_core->Cbuf_AddText(execCmd.c_str());
					g_core->Cbuf_AddText("\n");
				}
			}
		} else if (!_stricmp(cmd.c_str(), "execOnDvarStringValue") || !_stricmp(cmd.c_str(), "execOnCvarStringValue")) {
			str dv = p.getToken(";");
			str testVal = p.getToken(";");
			str execCmd = p.getToken(";");
			if (dv.size() && execCmd.size()) {
				char cur[256];
				cur[0] = 0;
				g_cvars->Cvar_VariableStringBuffer(dv.c_str(), cur, sizeof(cur));
				if (!_stricmp(cur, testVal.c_str())) {
					g_core->Cbuf_AddText(execCmd.c_str());
					g_core->Cbuf_AddText("\n");
				}
			}
		} else if (!_stricmp(cmd.c_str(), "ingameclose")) {
			str target = p.getToken(";");
			const bool inGame = (g_client && g_client->IsInGame && g_client->IsInGame());
			if (inGame && target.size()) {
				if (!_stricmp(target.c_str(), "main")) {
					popAllMenus();
				} else {
					closeMenuByName(target.c_str());
				}
			}
		} else if (!_stricmp(cmd.c_str(), "savegameshow")) {
			str target = p.getToken(";");
			if (contextMenu && target.size()) {
				for (u32 i = 0; i < contextMenu->getNumElements(); i++) {
					urcElementBase_c *el = contextMenu->getElement(i);
					if (el->matchesNameOrGroup(target.c_str())) {
						el->setVisible(false);
					}
				}
			}
		} else if (!_stricmp(cmd.c_str(), "savegamehide")) {
			str target = p.getToken(";");
			if (contextMenu && target.size()) {
				// CoD2 uses savegameshow resume + savegamehide newgame at the same y=180 slot;
				// CoD1 uses savegamehide resume to hide Resume Game when no savegame exists.
				const bool isCoD2 = (g_vfs->FS_FileExists("ui/menudefinition.h") != 0);
				const bool makeVis = (isCoD2 || !_stricmp(target.c_str(), "newgame"));
				for (u32 i = 0; i < contextMenu->getNumElements(); i++) {
					urcElementBase_c *el = contextMenu->getElement(i);
					if (el->matchesNameOrGroup(target.c_str())) {
						el->setVisible(makeVis);
					}
				}
			}
		} else if (!_stricmp(cmd.c_str(), "restarthide")) {
			str target = p.getToken(";");
			const bool inGame = (g_client && g_client->IsInGame && g_client->IsInGame());
			if (!inGame && contextMenu && target.size()) {
				for (u32 i = 0; i < contextMenu->getNumElements(); i++) {
					urcElementBase_c *el = contextMenu->getElement(i);
					if (el->matchesNameOrGroup(target.c_str())) {
						el->setVisible(false);
					}
				}
			}
		} else if (!_stricmp(cmd.c_str(), "setfocus") || !_stricmp(cmd.c_str(), "setfocusbydvar")) {
			p.getToken(";");
		} else if (!_stricmp(cmd.c_str(), "transition")) {
			str target = p.getToken(";");
			rect_c rFrom, rTo;
			rFrom.setMinX(p.getFloat()); rFrom.setMinY(p.getFloat());
			rFrom.setW(p.getFloat());    rFrom.setH(p.getFloat());
			rTo.setMinX(p.getFloat());   rTo.setMinY(p.getFloat());
			rTo.setW(p.getFloat());      rTo.setH(p.getFloat());
			int step = p.getInteger();
			float amt = p.getFloat();
			int durMs = (amt > 0.01f) ? (int)(float(step) * (20.f / amt)) : 250;
			if (durMs < 50) durMs = 150;
			if (durMs > 2000) durMs = 2000;
			if (contextMenu && target.size()) {
				const float ox = contextMenu->isFullScreen() ? 0.f : contextMenu->getMenuRect().getX();
				const float oy = contextMenu->isFullScreen() ? 0.f : contextMenu->getMenuRect().getY();
				rFrom.translate((int)ox, (int)oy);
				rTo.translate((int)ox, (int)oy);
				for (u32 i = 0; i < contextMenu->getNumElements(); i++) {
					urcElementBase_c *el = contextMenu->getElement(i);
					if (el->matchesNameOrGroup(target.c_str())) {
						el->startTransition(rFrom, rTo, durMs, nowMs);
					}
				}
			}
		} else if (!_stricmp(cmd.c_str(), "exec") || !_stricmp(cmd.c_str(), "execnow")) {
			str execCmd = p.getToken(";");
			if (execCmd.size()) {
				URC_RemapCoD2CutsceneStubMap(execCmd);
				if (!_strnicmp(execCmd.c_str(), "map ", 4) || !_strnicmp(execCmd.c_str(), "spmap ", 6) ||
					!_strnicmp(execCmd.c_str(), "devmap ", 7) || !_strnicmp(execCmd.c_str(), "spdevmap ", 9)) {
					popAllMenus();
				}
				g_core->Cbuf_AddText(execCmd.c_str());
				g_core->Cbuf_AddText("\n");
			}
		} else if (!_stricmp(cmd.c_str(), "play") || !_stricmp(cmd.c_str(), "playlooped")) {
			p.getToken(";"); // optional audio asset
		} else if (!_stricmp(cmd.c_str(), "uiScript")) {
			str op = p.getToken(";");
			if (!_stricmp(op.c_str(), "Quit")) {
				g_core->Cbuf_AddText("quit\n");
			} else if (!_stricmp(op.c_str(), "Leave")) {
				popAllMenus();
				g_core->Cbuf_AddText("disconnect\n");
			} else if (!_stricmp(op.c_str(), "closeingame")) {
				popAllMenus();
			} else if (!_stricmp(op.c_str(), "vidReset")) {
				g_core->Cbuf_AddText("vid_restart\n");
			} else if (!_stricmp(op.c_str(), "sndReset")) {
				g_core->Cbuf_AddText("snd_restart\n");
			} else if (!_stricmp(op.c_str(), "setDefault")) {
				g_core->Cbuf_AddText("exec default.cfg\n");
			} else if (!_stricmp(op.c_str(), "addPlayerProfiles")) {
				char prof[128];
				prof[0] = 0;
				g_cvars->Cvar_VariableStringBuffer("com_playerProfile", prof, sizeof(prof));
				if (!prof[0]) {
					g_cvars->Cvar_Set("com_playerProfile", "default");
				}
				g_cvars->Cvar_Set("ui_playerProfileCount", "1");
			} else if (!_stricmp(op.c_str(), "openMenuOnDvar") || !_stricmp(op.c_str(), "openMenuOnDvarNot") ||
				!_stricmp(op.c_str(), "openMenuOnCvar") || !_stricmp(op.c_str(), "openMenuOnCvarNot")) {
				const bool invert = (_stricmp(op.c_str(), "openMenuOnDvarNot") == 0 ||
					_stricmp(op.c_str(), "openMenuOnCvarNot") == 0);
				str dv = p.getToken(";");
				str expected = p.getToken(";");
				str targetMenu = p.getToken(";");
				if (dv.size() && targetMenu.size()) {
					char cur[256];
					cur[0] = 0;
					g_cvars->Cvar_VariableStringBuffer(dv.c_str(), cur, sizeof(cur));
					bool eq = (_stricmp(cur, expected.c_str()) == 0);
					if (invert ? !eq : eq) {
						pushMenu(targetMenu.c_str());
					}
				}
			} else if (!_stricmp(op.c_str(), "closeMenuOnDvar") || !_stricmp(op.c_str(), "closeMenuOnDvarNot") ||
				!_stricmp(op.c_str(), "closeMenuOnCvar") || !_stricmp(op.c_str(), "closeMenuOnCvarNot")) {
				const bool invert = (_stricmp(op.c_str(), "closeMenuOnDvarNot") == 0 ||
					_stricmp(op.c_str(), "closeMenuOnCvarNot") == 0);
				str dv = p.getToken(";");
				str expected = p.getToken(";");
				str targetMenu = p.getToken(";");
				if (dv.size() && targetMenu.size()) {
					char cur[256];
					cur[0] = 0;
					g_cvars->Cvar_VariableStringBuffer(dv.c_str(), cur, sizeof(cur));
					bool eq = (_stricmp(cur, expected.c_str()) == 0);
					if (invert ? !eq : eq) {
						closeMenuByName(targetMenu.c_str());
					}
				}
			} else if (!_stricmp(op.c_str(), "StartServer") || !_stricmp(op.c_str(), "SkirmishStart")) {
				char mapBuf[128];
				mapBuf[0] = 0;
				g_cvars->Cvar_VariableStringBuffer("ui_selectedMapName", mapBuf, sizeof(mapBuf));
				if (mapBuf[0]) {
					g_core->Cbuf_AddText("devmap ");
					g_core->Cbuf_AddText(mapBuf);
					g_core->Cbuf_AddText("\n");
				}
			} else if (!_stricmp(op.c_str(), "update")) {
				// Optional cvar argument before ';'
				if (!p.atEOF() && !p.atChar(';')) {
					p.getToken(";");
				}
			} else {
				// Consume any trailing token before ';'
				while (!p.atEOF()) {
					if (p.atChar(';')) break;
					p.getToken(";");
				}
			}
		} else {
			// Skip until next ';'
			while (!p.atEOF() && !p.atChar(';')) {
				p.getToken(";");
			}
		}
	}
}

void urcMgr_c::onMouseDown(int keyCode, int mouseX, int mouseY) {
	if (stack.size() == 0) {
		return;
	}
	if (activeKeyCapture && activeKeyCapture->wantsKeyCapture()) {
		activeKeyCapture->handleCapturedKey(keyCode, this);
		return;
	}
	// Active pulldown popup gets first crack at clicks
	if (activePullDown) {
		setupGUIRendererFor(stack[stack.size() - 1]);
		int vx = (int)curGUIRenderer->getMouseX();
		int vy = (int)curGUIRenderer->getMouseY();
		if (activePullDown->handleActivePullDownClick(vx, vy, this)) {
			return;
		}
	}

	// Dispatch from topmost menu down to topmost fullscreen menu (supporting RTCW setup_menu + control_menu overlays)
	int minIdx = findFirstVisibleStackIndex();
	for (int i = (int)stack.size() - 1; i >= minIdx; i--) {
		urc_c *m = stack[i];
		setupGUIRendererFor(m);
		int vx = (int)curGUIRenderer->getMouseX();
		int vy = (int)curGUIRenderer->getMouseY();
		if (m->onMouseDown(keyCode, vx, vy, this)) {
			return;
		}
		if (m->isPopup()) {
			// Modal popup consumes input
			return;
		}
	}
}

void urcMgr_c::onMouseUp(int keyCode, int mouseX, int mouseY) {
	activeSlider = 0;
}

void urcMgr_c::onMouseMove(int mouseX, int mouseY) {
	if (stack.size() == 0) {
		return;
	}
	if (activeSlider) {
		setupGUIRendererFor(stack[stack.size() - 1]);
		activeSlider->updateFromMouseX(curGUIRenderer->getMouseX());
		return;
	}
	int minIdx = findFirstVisibleStackIndex();
	bool hitAny = false;
	for (int i = (int)stack.size() - 1; i >= minIdx; i--) {
		urc_c *m = stack[i];
		setupGUIRendererFor(m);
		int vx = (int)curGUIRenderer->getMouseX();
		int vy = (int)curGUIRenderer->getMouseY();
		if (!hitAny) {
			if (m->onMouseMove(vx, vy, this)) {
				hitAny = true;
			}
		} else {
			m->clearHoverState();
		}
		if (m->isPopup()) {
			break;
		}
	}
}

void urcMgr_c::onMouseWheel(int delta, int mouseX, int mouseY) {
	if (stack.size() == 0 || delta == 0) {
		return;
	}
	int minIdx = findFirstVisibleStackIndex();
	for (int i = (int)stack.size() - 1; i >= minIdx; i--) {
		urc_c *m = stack[i];
		setupGUIRendererFor(m);
		int vx = (int)curGUIRenderer->getMouseX();
		int vy = (int)curGUIRenderer->getMouseY();
		if (m->onMouseWheel(delta, vx, vy, this)) {
			return;
		}
		if (m->isPopup()) {
			break;
		}
	}
}

void urcMgr_c::onCharEvent(int ch) {
	if (activeKeyCapture && activeKeyCapture->wantsKeyCapture()) {
		return;
	}
	if (activeField) {
		activeField->onCharEvent(ch);
	}
}

void urcMgr_c::onKeyDown(int keyCode) {
	if (stack.size() == 0) {
		return;
	}
	if (activeKeyCapture && activeKeyCapture->wantsKeyCapture()) {
		activeKeyCapture->handleCapturedKey(keyCode, this);
		return;
	}
	if (keyCode == K_MWHEELUP) {
		onMouseWheel(1, gui->getMouseX(), gui->getMouseY());
		return;
	}
	if (keyCode == K_MWHEELDOWN) {
		onMouseWheel(-1, gui->getMouseX(), gui->getMouseY());
		return;
	}
	if (keyCode == K_ESCAPE) {
		if (activePullDown) {
			setActivePullDown(0);
			return;
		}
		if (activeField) {
			setActiveField(0);
			return;
		}
		urc_c *top = stack[stack.size() - 1];
		const char *escScr = top->getOnEscScript();
		if (escScr && escScr[0]) {
			executeMenuScript(top, 0, escScr);
			return;
		}
		const bool inGame = (g_client && g_client->IsInGame && g_client->IsInGame());
		if (inGame || stack.size() > 1) {
			popMenu();
		}
		return;
	}
	stack[stack.size() - 1]->onKeyDown(keyCode, this);
	if (activeField) {
		activeField->onKeyDown(keyCode, this);
	}
}

urc_c *urcMgr_c::findURCForFileName(const char *fname) {
	for (u32 i = 0; i < loaded.size(); i++) {
		urc_c *urc = loaded[i];
		if (!_stricmp(urc->getFName(), fname))
			return urc;
	}
	return 0;
}

urc_c *urcMgr_c::registerURC(const char *internalName) {
	if (internalName == 0 || !internalName[0])
		return 0;
	urc_c *urc = loaded.getEntry(internalName);
	if (urc) {
		return urc;
	}
	const char *fname = getURCFileNameForURCInternalName(internalName);
	if (!g_vfs->FS_FileExists(fname)) {
		return 0;
	}
	urc = new urc_c();
	urc->setName(internalName);
	urc->setFName(fname);
	if (urc->loadURCFile()) {
		delete urc;
		return 0;
	}
	loaded.addObject(urc);
	return urc;
}
