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
// urc_element_bindList.h
#ifndef __URC_ELEMENT_BINDLIST_H__
#define __URC_ELEMENT_BINDLIST_H__

#include "urc_element_base.h"

struct bindRowEntry_s {
	str label;
	str command;
};

class urcElementBindList_c : public urcElementBase_c {
	str bindScriptFile;
	bool bBindScriptLoaded;
	bool bSingleCommandMode;
	str headers[3];
	float colWidths[3];
	float rowHeight;
	fcolor4_c titleFgColor, titleBgColor;
	fcolor4_c activeFgColor, activeBgColor;
	fcolor4_c inactiveFgColor, inactiveBgColor;
	fcolor4_c selectFgColor;

	arraySTD_c<bindRowEntry_s> rows;
	int scrollRow;
	int selectedRow;
	int capturingRow;

	void ensureBindScriptLoaded();
	static void findBoundKeysForCommand(const char *cmd, int &outKey1, int &outKey2);
	static void assignKeyToCommand(int keyCode, const char *cmd);
	static void clearKeysForCommand(const char *cmd);
public:
	urcElementBindList_c();

	void setupSingleBindCommand(const char *actionLabel, const char *cmd);

	virtual bool parseURCProperty(class parser_c &p);
	virtual void renderURCElement(class urcMgr_c *pMgr);
	virtual void onElementClicked(int mouseX, int mouseY, class urcMgr_c *pMgr);
	virtual void onElementMouseWheel(int delta, int mouseX, int mouseY, class urcMgr_c *pMgr);

	virtual bool wantsKeyCapture() const { return capturingRow >= 0; }
	virtual bool handleCapturedKey(int keyCode, class urcMgr_c *pMgr);

	virtual bool isClickable() const { return true; }
	virtual bool isBindList() const { return true; }
};

#endif // __URC_ELEMENT_BINDLIST_H__
