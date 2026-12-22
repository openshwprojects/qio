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
// urc_mgr.h - Ultimate ResourCe & idTech3/RTCW .menu manager
#ifndef __URC_MGR_H__
#define __URC_MGR_H__

#include <shared/hashTableTemplate.h>
#include <shared/ePairsList.h>
#include <shared/str.h>
#include "urc.h"

class urcNameMappingCache_c : public urcNameMapping_c {
	urcNameMappingCache_c *hashNext;
public:
	urcNameMappingCache_c() : hashNext(0) {}
	void setHashNext(urcNameMappingCache_c *h) { hashNext = h; }
	urcNameMappingCache_c *getHashNext() { return hashNext; }
};

class urcLocalizationEntry_c {
	str key;
	str val;
	urcLocalizationEntry_c *hashNext;
public:
	urcLocalizationEntry_c(const char *k, const char *v) : key(k), val(v), hashNext(0) {}
	const char *getName() const { return key.c_str(); }
	const char *getValue() const { return val.c_str(); }
	void setValue(const char *v) { val = v; }
	void setHashNext(urcLocalizationEntry_c *h) { hashNext = h; }
	urcLocalizationEntry_c *getHashNext() { return hashNext; }
};

class urcMgr_c {
	hashTableTemplateExt_c<urcNameMappingCache_c> nameCache;
	hashTableTemplateExt_c<urc_c> loaded;
	arraySTD_c<urc_c*> stack;

	class urcElementField_c *activeField;
	class urcElementPullDown_c *activePullDown;
	class urcElementSlider_c *activeSlider;
	class urcElementBase_c *activeKeyCapture;

	const class guiRenderer_i *curGUIRenderer;
	str cursorMaterial;
	str gradientBarMaterial;

	bool bLocalizationLoaded;
	hashTableTemplateExt_c<urcLocalizationEntry_c> localizationTable;

	void precacheURCFile(const char *fname);
	void ensureLocalizationLoaded();
	void setupGUIRendererFor(const class urc_c *urc);
	int findFirstVisibleStackIndex() const;
public:
	urcMgr_c();

	void precacheURCFiles();
	void registerPreloadedMenu(urc_c *menu);

	void setActiveField(class urcElementField_c *f) {
		activeField = f;
		activePullDown = 0;
	}
	class urcElementField_c *getActiveField() const { return activeField; }

	void setActivePullDown(class urcElementPullDown_c *pd) {
		activeField = 0;
		activePullDown = pd;
	}
	class urcElementPullDown_c *getActivePullDown() const { return activePullDown; }

	void setActiveSlider(class urcElementSlider_c *sl) { activeSlider = sl; }
	class urcElementSlider_c *getActiveSlider() const { return activeSlider; }

	void setActiveKeyCapture(class urcElementBase_c *el) {
		activeKeyCapture = el;
		if (el) {
			activeField = 0;
			activePullDown = 0;
		}
	}
	class urcElementBase_c *getActiveKeyCapture() const { return activeKeyCapture; }

	void setCursorMaterial(const char *mat) { if (mat && mat[0]) cursorMaterial = mat; }
	const char *getCursorMaterial() const { return cursorMaterial; }
	void setGradientBarMaterial(const char *mat) { if (mat && mat[0]) gradientBarMaterial = mat; }
	const char *getGradientBarMaterial() const { return gradientBarMaterial; }

	const char *localizeText(const char *raw);
	bool hasLocalizedString(const char *key) const { return localizationTable.getEntry(key) != 0; }
	void setLocalizedString(const char *key, const char *val);

	const char *getURCFileNameForURCInternalName(const char *internalName) const;
	const char *findURCInternalNameForURCFileName(const char *fname) const;

	urc_c *registerURC(const char *internalName);
	urc_c *findURCForFileName(const char *fname);
	urc_c *getTopMenu() const { return stack.size() ? stack[stack.size() - 1] : 0; }
	const char *findAnyAvailableMenuName() const;

	void drawURCs();
	bool hasPreCachedMenu(const char *internalName) const {
		return nameCache.getEntry(internalName) != 0 || loaded.getEntry(internalName) != 0;
	}
	u32 getNumOpenMenus() const { return stack.size(); }
	bool isMenuOnStack(const char *internalName) const;

	void popAllMenus();
	void popMenu();
	void pushMenu(const char *name);
	void closeMenuByName(const char *name);

	void executeMenuScript(urc_c *contextMenu, class urcElementBase_c *contextItem, const char *script);

	void onKeyDown(int keyCode);
	void onCharEvent(int ch);
	void onMouseDown(int keyCode, int mouseX, int mouseY);
	void onMouseUp(int keyCode, int mouseX, int mouseY);
	void onMouseMove(int mouseX, int mouseY);
	void onMouseWheel(int delta, int mouseX, int mouseY);

	const guiRenderer_i *getGUIRenderer() const { return curGUIRenderer; }
};

#endif // __URC_MGR_H__
