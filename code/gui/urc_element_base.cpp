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
// urc_element_base.cpp
#include "urc_element_base.h"
#include "urc_mgr.h"
#include <math.h>
#include <shared/parser.h>
#include <shared/cvarFlags.h>
#include <api/rAPI.h>
#include <api/fontAPI.h>
#include <api/guiAPI.h>
#include <api/cvarAPI.h>

void guiRenderer_i::drawBorder(float x, float y, float w, float h, borderStyle_e style, float thickness, const float *borderRgba) const {
	if (style == BS_NOT_SET || style == BS_NONE || w <= 0.f || h <= 0.f) {
		return;
	}
	if (thickness <= 0.f) {
		thickness = 1.f;
	}
	float lightEdge[4] = { 0.65f, 0.65f, 0.65f, 0.75f };
	float darkEdge[4]  = { 0.12f, 0.12f, 0.12f, 0.85f };
	if (style == BS_RAISED || style == BS_3D) {
		fillRectRGBA(x, y, w, thickness, lightEdge);
		fillRectRGBA(x, y, thickness, h, lightEdge);
		fillRectRGBA(x, y + h - thickness, w, thickness, darkEdge);
		fillRectRGBA(x + w - thickness, y, thickness, h, darkEdge);
		return;
	}
	if (style == BS_INDENT) {
		fillRectRGBA(x, y, w, thickness, darkEdge);
		fillRectRGBA(x, y, thickness, h, darkEdge);
		fillRectRGBA(x, y + h - thickness, w, thickness, lightEdge);
		fillRectRGBA(x + w - thickness, y, thickness, h, lightEdge);
		return;
	}
	const float *col = borderRgba ? borderRgba : lightEdge;
	if (col[3] <= 0.001f) {
		return;
	}
	if (style == BS_HORZ || style == BS_KCGRADIENT) {
		fillRectRGBA(x, y, w, thickness, col);
		fillRectRGBA(x, y + h - thickness, w, thickness, col);
	} else if (style == BS_VERT) {
		fillRectRGBA(x, y, thickness, h, col);
		fillRectRGBA(x + w - thickness, y, thickness, h, col);
	} else {
		// BS_FULL
		fillRectRGBA(x, y, w, thickness, col);
		fillRectRGBA(x, y + h - thickness, w, thickness, col);
		fillRectRGBA(x, y, thickness, h, col);
		fillRectRGBA(x + w - thickness, y, thickness, h, col);
	}
}

urcElementBase_c::urcElementBase_c() {
	bTileShader = false;
	linkCvarToMat = false;
	font = "facfont-20";
	bgColor.set(0.f, 0.f, 0.f, 0.f);
	fgColor.set(1.f, 1.f, 1.f, 1.f);
	borderColor.set(0.5f, 0.5f, 0.5f, 0.6f);
	focusColor.set(1.f, 0.85f, 0.35f, 1.f);
	bHasFocusColor = false;
	windowStyle = WS_DEFAULT;
	borderStyle = BS_NOT_SET;
	borderSize = 1.f;
	textAlign = TA_LEFT;
	bHasExplicitTextOffset = false;
	textAlignX = 0.f;
	textAlignY = 0.f;
	textScale = 1.f;
	textStyle = 0;
	bAutoWrapped = false;
	bVisible = true;
	bDecoration = false;
	cvarTestMode = CTM_NONE;
	fadeState = EFADE_NONE;
	fadeAlpha = 1.f;
	lastFadeTickMs = 0;
	bInTransition = false;
	transStartMs = 0;
	transDurationMs = 0;
	rect.setMinX(0.f);
	rect.setMinY(0.f);
	rect.setW(0.f);
	rect.setH(0.f);
}

void urcElementBase_c::setLinkCvar(const char *s) {
	linkCvar = s;
	if (linkCvar.size()) {
		g_cvars->Cvar_Get(linkCvar, "", CVAR_ARCHIVE);
	}
}

void urcElementBase_c::translate(int dX, int dY) {
	rect.translate(dX, dY);
}

bool urcElementBase_c::matchesNameOrGroup(const char *target) const {
	if (!target || !target[0]) {
		return false;
	}
	if (name.size() && !_stricmp(name.c_str(), target)) {
		return true;
	}
	if (group.size() && !_stricmp(group.c_str(), target)) {
		return true;
	}
	return false;
}

bool urcElementBase_c::evaluateCvarTestMatch() const {
	if (cvarTest.size() == 0 || cvarTestValues.size() == 0) {
		return false;
	}
	char curVal[256];
	curVal[0] = 0;
	g_cvars->Cvar_VariableStringBuffer(cvarTest.c_str(), curVal, sizeof(curVal));
	for (u32 i = 0; i < cvarTestValues.size(); i++) {
		const char *expected = cvarTestValues[i].c_str();
		if (!_stricmp(curVal, expected)) {
			return true;
		}
		// Numeric comparison fallback (e.g. "0" vs "0.0")
		if ((curVal[0] >= '0' && curVal[0] <= '9') || curVal[0] == '-') {
			if ((expected[0] >= '0' && expected[0] <= '9') || expected[0] == '-') {
				if (fabs(atof(curVal) - atof(expected)) < 0.0001) {
					return true;
				}
			}
		}
	}
	return false;
}

bool urcElementBase_c::isCurrentlyVisible(const class urcMgr_c *pMgr) const {
	if (!bVisible) {
		return false;
	}
	if (fadeAlpha <= 0.005f && fadeState == EFADE_NONE) {
		return false;
	}
	if (enabledCvar.size()) {
		const char *cv = enabledCvar.c_str();
		bool negate = false;
		if (cv[0] == '!') {
			negate = true;
			cv++;
		}
		int v = g_cvars->Cvar_VariableIntegerValue(cv);
		bool active = negate ? (v == 0) : (v != 0);
		if (!active) {
			return false;
		}
	}
	if (cvarTestMode == CTM_SHOW) {
		if (!evaluateCvarTestMatch()) {
			return false;
		}
	} else if (cvarTestMode == CTM_HIDE) {
		if (evaluateCvarTestMatch()) {
			return false;
		}
	}
	return true;
}

bool urcElementBase_c::isCurrentlyEnabled() const {
	if (cvarTestMode == CTM_ENABLE) {
		return evaluateCvarTestMatch();
	}
	if (cvarTestMode == CTM_DISABLE) {
		return !evaluateCvarTestMatch();
	}
	return true;
}

void urcElementBase_c::startFade(elementFadeState_e mode, int nowMs) {
	fadeState = mode;
	lastFadeTickMs = nowMs;
	if (mode == EFADE_IN) {
		bVisible = true;
		if (fadeAlpha >= 1.f) {
			fadeAlpha = 0.05f;
		}
	} else if (mode == EFADE_OUT) {
		if (fadeAlpha <= 0.f) {
			fadeAlpha = 1.f;
		}
	}
}

void urcElementBase_c::startTransition(const rect_c &fromR, const rect_c &toR, int durationMs, int nowMs) {
	if (durationMs <= 0) {
		rect = toR;
		bInTransition = false;
		return;
	}
	transStartRect = fromR;
	transEndRect = toR;
	rect = fromR;
	transStartMs = nowMs;
	transDurationMs = durationMs;
	bInTransition = true;
}

void urcElementBase_c::updateAnimations(int nowMs) {
	if (fadeState != EFADE_NONE) {
		int dt = (lastFadeTickMs > 0 && nowMs > lastFadeTickMs) ? (nowMs - lastFadeTickMs) : 16;
		if (dt > 100) {
			dt = 100;
		}
		lastFadeTickMs = nowMs;
		const float rate = float(dt) / 220.f;
		if (fadeState == EFADE_IN) {
			fadeAlpha += rate;
			if (fadeAlpha >= 1.f) {
				fadeAlpha = 1.f;
				fadeState = EFADE_NONE;
			}
		} else if (fadeState == EFADE_OUT) {
			fadeAlpha -= rate;
			if (fadeAlpha <= 0.f) {
				fadeAlpha = 0.f;
				fadeState = EFADE_NONE;
				bVisible = false;
			}
		}
	}
	if (bInTransition) {
		int elapsed = nowMs - transStartMs;
		if (elapsed >= transDurationMs || transDurationMs <= 0) {
			rect = transEndRect;
			bInTransition = false;
		} else if (elapsed > 0) {
			float t = float(elapsed) / float(transDurationMs);
			float x = transStartRect.getX() + (transEndRect.getX() - transStartRect.getX()) * t;
			float y = transStartRect.getY() + (transEndRect.getY() - transStartRect.getY()) * t;
			float w = transStartRect.getW() + (transEndRect.getW() - transStartRect.getW()) * t;
			float h = transStartRect.getH() + (transEndRect.getH() - transStartRect.getH()) * t;
			setRect(x, y, w, h);
		}
	}
}

void urcElementBase_c::renderBackgroundAndBorder(class urcMgr_c *pMgr, bool isHovered) const {
	const guiRenderer_i *gr = pMgr->getGUIRenderer();
	const float x = rect.getX();
	const float y = rect.getY();
	const float w = rect.getW();
	const float h = rect.getH();
	if (fabs(w) < 0.5f || fabs(h) < 0.5f) {
		return;
	}

	char linkedMatBuf[256];
	const char *drawMat = matName.c_str();
	if (linkCvarToMat && linkCvar.size()) {
		linkedMatBuf[0] = 0;
		g_cvars->Cvar_VariableStringBuffer(linkCvar.c_str(), linkedMatBuf, sizeof(linkedMatBuf));
		drawMat = linkedMatBuf;
	}
	if (isHovered && hoverMaterial.size()) {
		drawMat = hoverMaterial.c_str();
	}

	if (windowStyle == WS_DEFAULT) {
		// Ritual .urc rendering rules
		if ((!drawMat || !drawMat[0]) && bgColor[3] > 0.001f) {
			float col[4] = { bgColor[0], bgColor[1], bgColor[2], bgColor[3] * fadeAlpha };
			gr->fillRectRGBA(x, y, fabs(w), fabs(h), col);
		}
		if (drawMat && drawMat[0]) {
			float s2 = 1.f;
			float t2 = 1.f;
			if (bTileShader) {
				s2 = fabs(w) / 16.f;
				t2 = fabs(h) / 16.f;
				if (s2 < 1.f) s2 = 1.f;
				if (t2 < 1.f) t2 = 1.f;
			}
			if (fadeAlpha < 0.999f) {
				float tint[4] = { 1.f, 1.f, 1.f, fadeAlpha };
				gr->drawStretchPicRGBA(x, y, w, h, 0.f, 0.f, s2, t2, drawMat, tint);
			} else {
				gr->drawStretchPic(x, y, w, h, 0.f, 0.f, s2, t2, drawMat);
			}
		}
		if (borderStyle != BS_NOT_SET && borderStyle != BS_NONE && bgColor[3] > 0.001f) {
			float bcol[4] = { borderColor[0], borderColor[1], borderColor[2], borderColor[3] * fadeAlpha };
			gr->drawBorder(x, y, fabs(w), fabs(h), borderStyle, borderSize, bcol);
		}
	} else {
		// idTech3 / RTCW .menu Window_Paint rules
		if (windowStyle == WS_FILLED) {
			float col[4] = { bgColor[0], bgColor[1], bgColor[2], bgColor[3] * fadeAlpha };
			if (col[3] > 0.001f) {
				gr->fillRectRGBA(x, y, fabs(w), fabs(h), col);
			}
		} else if (windowStyle == WS_GRADIENT) {
			float col[4] = { bgColor[0], bgColor[1], bgColor[2], bgColor[3] * fadeAlpha };
			if (col[3] > 0.001f) {
				const char *gradMat = pMgr->getGradientBarMaterial();
				if (gradMat && gradMat[0] && rf->isMaterialOrImagePresent(gradMat)) {
					gr->drawStretchPicRGBA(x, y, w, h, 0.f, 0.f, 1.f, 1.f, gradMat, col);
				} else {
					gr->fillRectRGBA(x, y, fabs(w), fabs(h), col);
				}
			}
		} else if ((windowStyle == WS_SHADER || windowStyle == WS_CVAR_SHADER) && drawMat && drawMat[0]) {
			float tint[4] = { fgColor[0], fgColor[1], fgColor[2], fgColor[3] * fadeAlpha };
			if (tint[3] > 0.001f) {
				if (tint[0] < 0.999f || tint[1] < 0.999f || tint[2] < 0.999f || tint[3] < 0.999f) {
					gr->drawStretchPicRGBA(x, y, w, h, 0.f, 0.f, 1.f, 1.f, drawMat, tint);
				} else {
					gr->drawStretchPic(x, y, w, h, 0.f, 0.f, 1.f, 1.f, drawMat);
				}
			}
		}
		if (borderStyle != BS_NOT_SET && borderStyle != BS_NONE) {
			float bcol[4] = { borderColor[0], borderColor[1], borderColor[2], borderColor[3] * fadeAlpha };
			gr->drawBorder(x, y, fabs(w), fabs(h), borderStyle, borderSize, bcol);
		}
	}
}

void urcElementBase_c::computeTextPosition(class fontAPI_i *f, const char *txt, const rect_c &box, float &outX, float &outY) const {
	const float strW = f ? (f->getStringWidth(txt) * textScale) : 0.f;
	const float strH = f ? (f->getStringHeight(txt) * textScale) : (14.f * textScale);

	if (bHasExplicitTextOffset) {
		// idTech3 / RTCW .menu convention: textAlignX is offset from rect.x, textAlignY is baseline offset from rect.y
		float anchorX = box.getX() + textAlignX;
		if (textAlign == TA_CENTER) {
			outX = anchorX - strW * 0.5f;
		} else if (textAlign == TA_RIGHT) {
			outX = anchorX - strW;
		} else {
			outX = anchorX;
		}
		if (textAlignY > 0.f) {
			outY = box.getY() + textAlignY - strH * 0.85f;
		} else if (fabs(box.getH()) > 1.f) {
			outY = box.getY() + (fabs(box.getH()) - strH) * 0.5f;
		} else {
			outY = box.getY() - strH * 0.85f;
		}
	} else {
		// Ritual .urc convention: align inside rect
		if (textAlign == TA_CENTER) {
			outX = box.getX() + (box.getW() - strW) * 0.5f;
		} else if (textAlign == TA_RIGHT) {
			outX = box.getMaxX() - strW - 3.f;
		} else {
			outX = box.getX() + 3.f;
		}
		if (box.getH() > strH) {
			outY = box.getY() + (box.getH() - strH) * 0.5f;
		} else {
			outY = box.getY();
		}
	}
}

void urcElementBase_c::renderElementText(class urcMgr_c *pMgr, const char *txt, bool isHovered) const {
	if (!txt || !txt[0]) {
		return;
	}
	const char *loc = pMgr->localizeText(txt);
	if (!loc || !loc[0]) {
		return;
	}
	const fcolor4_c &srcCol = (isHovered && bHasFocusColor && !bDecoration) ? focusColor : fgColor;
	float col[4] = { srcCol[0], srcCol[1], srcCol[2], srcCol[3] * fadeAlpha };
	if (col[3] <= 0.005f) {
		return;
	}
	fontAPI_i *f = rf->registerFont(font.c_str());
	if (!f) {
		return;
	}
	const bool shadowed = (textStyle == 3 || textStyle == 5 || textStyle == 6);
	const float boxW = fabs(rect.getW());
	const bool hasNewline = (strchr(loc, '\n') != 0);
	const bool shouldWrap = (bAutoWrapped && boxW > 24.f && (f->getStringWidth(loc) * textScale > boxW - 6.f));

	if (hasNewline || shouldWrap) {
		const float maxLineW = (bAutoWrapped && boxW > 24.f) ? (boxW - 6.f) : 99999.f;
		const float lineStep = f->getStringHeight("A") * textScale * 1.18f;
		float lineOffsetY = 0.f;

		const char *cur = loc;
		while (*cur) {
			const char *lineEnd = cur;
			while (*lineEnd && *lineEnd != '\n' && *lineEnd != '\r') {
				lineEnd++;
			}
			if (lineEnd == cur) {
				lineOffsetY += lineStep;
			} else {
				str paragraph;
				paragraph.setFromTo(cur, lineEnd);
				if (!bAutoWrapped || (f->getStringWidth(paragraph.c_str()) * textScale <= maxLineW)) {
					float tx = rect.getX(), ty = rect.getY();
					computeTextPosition(f, paragraph.c_str(), rect, tx, ty);
					pMgr->getGUIRenderer()->drawString(f, tx, ty + lineOffsetY, paragraph.c_str(), textScale, col, shadowed);
					lineOffsetY += lineStep;
				} else {
					const char *wp = paragraph.c_str();
					str currentLine;
					while (*wp) {
						while (*wp == ' ' || *wp == '\t') wp++;
						if (!*wp) break;
						const char *wend = wp;
						while (*wend && *wend != ' ' && *wend != '\t') wend++;
						str word;
						word.setFromTo(wp, wend);
						str candidate = currentLine;
						if (candidate.size() > 0) candidate.append(" ");
						candidate.append(word);
						if (currentLine.size() > 0 && (f->getStringWidth(candidate.c_str()) * textScale > maxLineW)) {
							float tx = rect.getX(), ty = rect.getY();
							computeTextPosition(f, currentLine.c_str(), rect, tx, ty);
							pMgr->getGUIRenderer()->drawString(f, tx, ty + lineOffsetY, currentLine.c_str(), textScale, col, shadowed);
							lineOffsetY += lineStep;
							currentLine = word;
						} else {
							currentLine = candidate;
						}
						wp = wend;
					}
					if (currentLine.size() > 0) {
						float tx = rect.getX(), ty = rect.getY();
						computeTextPosition(f, currentLine.c_str(), rect, tx, ty);
						pMgr->getGUIRenderer()->drawString(f, tx, ty + lineOffsetY, currentLine.c_str(), textScale, col, shadowed);
						lineOffsetY += lineStep;
					}
				}
			}
			cur = lineEnd;
			if (*cur == '\r') cur++;
			if (*cur == '\n') cur++;
		}
		return;
	}

	float tx = rect.getX();
	float ty = rect.getY();
	computeTextPosition(f, loc, rect, tx, ty);
	pMgr->getGUIRenderer()->drawString(f, tx, ty, loc, textScale, col, shadowed);
}

bool urcElementBase_c::parseURCElement(class parser_c &p) {
	if (p.atChar('{') == false) {
		return true;
	}
	while (p.atChar('}') == false) {
		if (p.atEOF()) {
			g_core->RedWarning("urcElementBase_c::parseURCElement: unexpected EOF reached while parsing %s\n", p.getDebugFileName());
			return true;
		}
		if (!parseURCProperty(p)) {
			if (!urcElementBase_c::parseURCProperty(p)) {
				p.skipLine();
			}
		}
	}
	onURCElementParsed();
	return false;
}

bool urcElementBase_c::parseURCProperty(class parser_c &p) {
	if (p.atWord("rect")) {
		rect.setMinX(p.getFloat());
		rect.setMinY(p.getFloat());
		rect.setW(p.getFloat());
		rect.setH(p.getFloat());
		return true;
	}
	if (p.atWord("shader")) {
		matName = p.getToken();
		return true;
	}
	if (p.atWord("tileshader")) {
		matName = p.getToken();
		bTileShader = true;
		return true;
	}
	if (p.atWord("hoverShader")) {
		p.getToken(hoverMaterial);
		return true;
	}
	if (p.atWord("stuffCommand")) {
		p.getToken(stuffCommand);
		return true;
	}
	if (p.atWord("hoverCommand")) {
		p.getToken(hoverCommand);
		return true;
	}
	if (p.atWord("clicksound")) {
		p.getToken(clickSound);
		return true;
	}
	if (p.atWord("name")) {
		name = p.getToken();
		return true;
	}
	if (p.atWord("title")) {
		p.getToken(title);
		return true;
	}
	if (p.atWord("linkcvar")) {
		setLinkCvar(p.getToken());
		return true;
	}
	if (p.atWord("enabledcvar")) {
		p.getToken(enabledCvar);
		return true;
	}
	if (p.atWord("font")) {
		font = p.getToken();
		return true;
	}
	if (p.atWord("linkcvartoshader")) {
		linkCvarToMat = true;
		return true;
	}
	if (p.atWord("textalign")) {
		if (p.atWord("center") || p.atWord("xcenter")) {
			textAlign = TA_CENTER;
		} else if (p.atWord("right")) {
			textAlign = TA_RIGHT;
		} else if (p.atWord("left")) {
			textAlign = TA_LEFT;
		} else {
			p.getToken();
		}
		return true;
	}
	if (p.atWord("bgColor")) {
		bgColor.setR(p.getFloat());
		bgColor.setG(p.getFloat());
		bgColor.setB(p.getFloat());
		bgColor.setA(p.getFloat());
		return true;
	}
	if (p.atWord("fgColor")) {
		fgColor.setR(p.getFloat());
		fgColor.setG(p.getFloat());
		fgColor.setB(p.getFloat());
		fgColor.setA(p.getFloat());
		return true;
	}
	if (p.atWord("borderStyle")) {
		if (p.atWord("RAISED")) {
			borderStyle = BS_RAISED;
		} else if (p.atWord("NONE")) {
			borderStyle = BS_NONE;
		} else if (p.atWord("3D_BORDER")) {
			borderStyle = BS_3D;
		} else if (p.atWord("INDENT_BORDER")) {
			borderStyle = BS_INDENT;
		} else {
			p.getToken();
		}
		return true;
	}
	if (p.atWord("ordernumber") || p.atWord("fadein")) {
		p.getFloat();
		return true;
	}
	return false;
}
