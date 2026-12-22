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
// urc_element_pulldown.h
#ifndef __URC_ELEMENT_PULLDOWN_H__
#define __URC_ELEMENT_PULLDOWN_H__

#include "urc_element_base.h"

struct pullDownOption_s {
	str label;
	str command;
	str cvarValue;
};

class urcElementPullDown_c : public urcElementBase_c {
	str menuMaterial, selMenuMaterial;
	arraySTD_c<pullDownOption_s> options;
	bool bInlineMultiMode;

	virtual void onURCElementParsed();
	int findCurrentMultiIndex() const;
	void computePopupBounds(float &outX, float &outY, float &outW, float &outH, float &outRowH) const;
public:
	urcElementPullDown_c();

	virtual bool parseURCProperty(class parser_c &p);
	virtual void renderURCElement(class urcMgr_c *pMgr);
	virtual void onElementClicked(int mouseX, int mouseY, class urcMgr_c *pMgr);

	void setInlineMultiMode(bool b) { bInlineMultiMode = b; }
	void addMultiOption(const char *label, const char *cvarVal);

	void drawActivePullDown(class urcMgr_c *pMgr) const;
	bool handleActivePullDownClick(int mouseX, int mouseY, class urcMgr_c *pMgr);

	virtual bool isClickable() const { return true; }
	virtual bool isPullDown() const { return true; }
};

#endif // __URC_ELEMENT_PULLDOWN_H__
