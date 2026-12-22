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
// urc_element_button.cpp
#include "urc_element_button.h"
#include "urc_mgr.h"
#include <shared/parser.h>
#include <api/rAPI.h>
#include <api/guiAPI.h>

bool urcElementButton_c::parseURCProperty(class parser_c &p) {
	return false;
}

void urcElementButton_c::renderURCElement(class urcMgr_c *pMgr) {
	const guiRenderer_i *gr = pMgr->getGUIRenderer();
	const bool isHovered = !bDecoration && isCurrentlyEnabled() &&
		rect.isInside((int)gr->getMouseX(), (int)gr->getMouseY());

	renderBackgroundAndBorder(pMgr, isHovered);
	if (title.size()) {
		renderElementText(pMgr, title.c_str(), isHovered);
	}
}
