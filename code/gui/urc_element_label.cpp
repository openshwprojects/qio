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
// urc_element_label.cpp
#include "urc_element_label.h"
#include "urc_mgr.h"
#include <math.h>
#include <shared/parser.h>
#include <api/rAPI.h>
#include <api/vfsAPI.h>
#include <api/guiAPI.h>
#include <api/fontAPI.h>
#include <api/cvarAPI.h>

urcElementLabel_c::urcElementLabel_c() {
	bRenderModelPlaceholder = false;
	bTextFileLoaded = false;
	scrollLine = 0;
}

bool urcElementLabel_c::parseURCProperty(class parser_c &p) {
	if (p.atWord("linkstring")) {
		str cvarValue, displayValue;
		p.getToken(cvarValue);
		p.getToken(displayValue);
		linkStrings.set(cvarValue, displayValue);
		return true;
	}
	if (p.atWord("rendermodel")) {
		bRenderModelPlaceholder = (p.getInteger() != 0);
		return true;
	}
	if (p.atWord("modeloffset") || p.atWord("modelrotateoffset") ||
		p.atWord("modelangles") || p.atWord("modelscale") ||
		p.atWord("modelanim") || p.atWord("invmodelhand")) {
		p.getToken();
		return true;
	}
	return false;
}

void urcElementLabel_c::ensureTextFileLoaded() {
	if (bTextFileLoaded || textFilePath.size() == 0) {
		return;
	}
	bTextFileLoaded = true;
	textLines.clear();

	char *rawBuf = 0;
	int len = g_vfs->FS_ReadFile(textFilePath.c_str(), (void**)&rawBuf);
	if (len <= 0 || !rawBuf) {
		return;
	}

	fontAPI_i *f = rf->registerFont(font.c_str());
	const float maxLineW = fabs(rect.getW()) > 24.f ? (fabs(rect.getW()) - 12.f) : 400.f;

	const char *cur = rawBuf;
	while (*cur) {
		const char *lineEnd = cur;
		while (*lineEnd && *lineEnd != '\n' && *lineEnd != '\r') {
			lineEnd++;
		}
		int rawLen = (int)(lineEnd - cur);
		if (rawLen <= 0) {
			textLines.push_back(str(""));
		} else {
			str paragraph;
			paragraph.setFromTo(cur, lineEnd);
			if (!f || !bAutoWrapped || (f->getStringWidth(paragraph.c_str()) * textScale <= maxLineW)) {
				textLines.push_back(paragraph);
			} else {
				// Word-wrap paragraph to fit rect width
				const char *wp = paragraph.c_str();
				str currentLine;
				while (*wp) {
					while (*wp == ' ' || *wp == '\t') {
						wp++;
					}
					if (!*wp) {
						break;
					}
					const char *wend = wp;
					while (*wend && *wend != ' ' && *wend != '\t') {
						wend++;
					}
					str word;
					word.setFromTo(wp, wend);
					str candidate = currentLine;
					if (candidate.size() > 0) {
						candidate.append(" ");
					}
					candidate.append(word);
					if (currentLine.size() > 0 && (f->getStringWidth(candidate.c_str()) * textScale > maxLineW)) {
						textLines.push_back(currentLine);
						currentLine = word;
					} else {
						currentLine = candidate;
					}
					wp = wend;
				}
				if (currentLine.size() > 0) {
					textLines.push_back(currentLine);
				}
			}
		}
		cur = lineEnd;
		if (*cur == '\r') cur++;
		if (*cur == '\n') cur++;
	}
	g_vfs->FS_FreeFile(rawBuf);
}

void urcElementLabel_c::onElementMouseWheel(int delta, int mouseX, int mouseY, class urcMgr_c *pMgr) {
	if (textLines.size() == 0) {
		return;
	}
	scrollLine -= delta * 2;
	if (scrollLine < 0) {
		scrollLine = 0;
	}
	int maxScroll = (int)textLines.size() - 3;
	if (maxScroll < 0) {
		maxScroll = 0;
	}
	if (scrollLine > maxScroll) {
		scrollLine = maxScroll;
	}
}

void urcElementLabel_c::renderURCElement(class urcMgr_c *pMgr) {
	const guiRenderer_i *gr = pMgr->getGUIRenderer();
	const bool isHovered = isInteractive() && rect.isInside((int)gr->getMouseX(), (int)gr->getMouseY());
	renderBackgroundAndBorder(pMgr, isHovered);

	if (bRenderModelPlaceholder) {
		return;
	}

	if (textFilePath.size() > 0) {
		ensureTextFileLoaded();
		if (textLines.size() > 0) {
			fontAPI_i *f = rf->registerFont(font.c_str());
			if (f) {
				float col[4] = { fgColor[0], fgColor[1], fgColor[2], fgColor[3] * fadeAlpha };
				if (col[3] > 0.005f) {
					float lineH = f->getStringHeight("A") * textScale + 3.f;
					if (lineH < 10.f) lineH = 12.f;
					float curY = rect.getY() + (textAlignY > 0.f ? textAlignY : 4.f);
					float maxY = rect.getY() + fabs(rect.getH()) - lineH;
					const bool shadowed = (textStyle == 3 || textStyle == 5 || textStyle == 6);
					for (u32 i = (u32)scrollLine; i < textLines.size(); i++) {
						if (curY > maxY) {
							break;
						}
						const char *ln = textLines[i].c_str();
						float drawX = rect.getX() + (bHasExplicitTextOffset ? textAlignX : 4.f);
						if (textAlign == TA_CENTER) {
							float lw = f->getStringWidth(ln) * textScale;
							drawX = (bHasExplicitTextOffset ? (rect.getX() + textAlignX) : rect.getCenterX()) - lw * 0.5f;
						} else if (textAlign == TA_RIGHT) {
							float lw = f->getStringWidth(ln) * textScale;
							drawX = (bHasExplicitTextOffset ? (rect.getX() + textAlignX) : (rect.getMaxX() - 4.f)) - lw;
						}
						gr->drawString(f, drawX, curY, ln, textScale, col, shadowed);
						curY += lineH;
					}
				}
			}
		}
		return;
	}

	if (linkCvar.size() && !linkCvarToMat) {
		char tmp[512];
		tmp[0] = 0;
		g_cvars->Cvar_VariableStringBuffer(linkCvar.c_str(), tmp, sizeof(tmp));
		const char *displayValue = linkStrings.findKeyValue(tmp);
		if (displayValue == 0) {
			displayValue = tmp;
		}
		renderElementText(pMgr, displayValue, isHovered);
	} else if (title.size() && !linkCvarToMat) {
		renderElementText(pMgr, title.c_str(), isHovered);
	}
}
