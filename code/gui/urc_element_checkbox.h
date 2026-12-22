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
// urc_element_checkbox.h
#ifndef __URC_ELEMENT_CHECKBOX_H__
#define __URC_ELEMENT_CHECKBOX_H__

#include "urc_element_base.h"

class urcElementCheckbox_c : public urcElementBase_c {
	str checkCommand, uncheckCommand;
	str checkedMaterial, uncheckedMaterial;
	bool checkBoxState;
	bool bYesNoTextMode;

	virtual void onURCElementParsed();
	void syncStateFromCvar();
public:
	urcElementCheckbox_c();

	virtual bool parseURCProperty(class parser_c &p);
	virtual void renderURCElement(class urcMgr_c *pMgr);
	virtual void onElementClicked(int mouseX, int mouseY, class urcMgr_c *pMgr);

	void setYesNoTextMode(bool b) { bYesNoTextMode = b; }
	virtual bool isClickable() const { return true; }
	virtual bool isCheckBox() const { return true; }
	void toggleCheckBox();
};

#endif // __URC_ELEMENT_CHECKBOX_H__
