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
// urc_element_label.h
#ifndef __URC_ELEMENT_LABEL_H__
#define __URC_ELEMENT_LABEL_H__

#include "urc_element_base.h"
#include <shared/ePairsList.h>

class urcElementLabel_c : public urcElementBase_c {
	ePairList_c linkStrings;
	bool bRenderModelPlaceholder;
	str textFilePath;
	bool bTextFileLoaded;
	arraySTD_c<str> textLines;
	int scrollLine;

	void ensureTextFileLoaded();
public:
	urcElementLabel_c();

	virtual bool parseURCProperty(class parser_c &p);
	virtual void renderURCElement(class urcMgr_c *pMgr);
	virtual void onElementMouseWheel(int delta, int mouseX, int mouseY, class urcMgr_c *pMgr);

	void setRenderModelPlaceholder(bool b) { bRenderModelPlaceholder = b; }
	void setTextFilePath(const char *path) { textFilePath = path; bTextFileLoaded = false; }

	virtual bool isLabel() const {
		return true;
	}
};

#endif // __URC_ELEMENT_LABEL_H__
