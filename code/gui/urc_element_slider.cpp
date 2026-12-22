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
// urc_element_slider.cpp
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include "urc_element_slider.h"
#include "urc_mgr.h"
#include <shared/parser.h>
#include <api/rAPI.h>
#include <api/guiAPI.h>
#include <api/fontAPI.h>
#include <api/cvarAPI.h>

urcElementSlider_c::urcElementSlider_c() {
	currentFrac = 0.5f;
	rangeMin = 0.f;
	rangeMax = 1.f;
	stepSize = 0.f;
	bIntegerSlider = false;
	bShowInlineLabel = false;
}

void urcElementSlider_c::syncFromCvar() {
	if (linkCvar.size() == 0) {
		return;
	}
	float range = rangeMax - rangeMin;
	if (fabs(range) < 0.00001f) {
		currentFrac = 0.f;
		return;
	}
	char tmp[128];
	tmp[0] = 0;
	g_cvars->Cvar_VariableStringBuffer(linkCvar.c_str(), tmp, sizeof(tmp));
	if (!tmp[0]) {
		return;
	}
	float val = (float)atof(tmp);
	float f = (val - rangeMin) / range;
	if (f < 0.f) f = 0.f;
	if (f > 1.f) f = 1.f;
	currentFrac = f;
}

void urcElementSlider_c::onURCElementParsed() {
	syncFromCvar();
}

void urcElementSlider_c::computeTrackRect(rect_c &outTrack) const {
	if (bShowInlineLabel && bHasExplicitTextOffset) {
		float tx = rect.getX() + textAlignX + 8.f;
		float tw = rect.getMaxX() - tx - 8.f;
		if (tw < 48.f) tw = 82.f;
		if (tw > 82.f) tw = 82.f;
		float th = (rect.getH() > 10.f) ? 10.f : rect.getH();
		float ty = rect.getCenterY() - th * 0.5f;
		outTrack.setMinX(tx);
		outTrack.setMinY(ty);
		outTrack.setW(tw);
		outTrack.setH(th);
	} else {
		outTrack = rect;
	}
}

void urcElementSlider_c::setFraction(float f) {
	if (f < 0.f) f = 0.f;
	if (f > 1.f) f = 1.f;
	float range = rangeMax - rangeMin;
	if (fabs(range) > 0.00001f && stepSize > 0.00001f) {
		float fracStep = stepSize / fabs(range);
		if (fracStep > 0.f && fracStep <= 1.f) {
			f = floor(f / fracStep + 0.5f) * fracStep;
			if (f < 0.f) f = 0.f;
			if (f > 1.f) f = 1.f;
		}
	}
	currentFrac = f;
	float val = rangeMin + currentFrac * range;
	if (linkCvar.size()) {
		char tmp[128];
		if (bIntegerSlider) {
			sprintf(tmp, "%d", (int)floor(val + 0.5f));
		} else {
			sprintf(tmp, "%.3f", val);
		}
		g_cvars->Cvar_Set(linkCvar.c_str(), tmp);
	}
}

void urcElementSlider_c::updateFromMouseX(float mouseX) {
	rect_c track;
	computeTrackRect(track);
	float w = track.getW();
	if (w <= 1.f) {
		return;
	}
	float f = (mouseX - track.getX()) / w;
	setFraction(f);
}

void urcElementSlider_c::onElementClicked(int mouseX, int mouseY, class urcMgr_c *pMgr) {
	updateFromMouseX((float)mouseX);
	pMgr->setActiveSlider(this);
}

bool urcElementSlider_c::parseURCProperty(class parser_c &p) {
	if (p.atWord("slidertype")) {
		if (p.atWord("integer") || p.atWord("int")) {
			bIntegerSlider = true;
		} else {
			p.getToken();
		}
		return true;
	}
	if (p.atWord("setrange")) {
		rangeMin = p.getFloat();
		rangeMax = p.getFloat();
		return true;
	}
	if (p.atWord("stepsize")) {
		stepSize = p.getFloat();
		return true;
	}
	if (p.atWord("thumbshader")) {
		p.getToken(thumbMaterial);
		return true;
	}
	return false;
}

void urcElementSlider_c::renderURCElement(class urcMgr_c *pMgr) {
	if (pMgr->getActiveSlider() != this) {
		syncFromCvar();
	}
	const guiRenderer_i *gr = pMgr->getGUIRenderer();
	const bool isHovered = isCurrentlyEnabled() && rect.isInside((int)gr->getMouseX(), (int)gr->getMouseY());

	if (bShowInlineLabel) {
		renderBackgroundAndBorder(pMgr, isHovered);
		if (title.size()) {
			renderElementText(pMgr, title.c_str(), isHovered);
		}
	}

	rect_c track;
	computeTrackRect(track);
	const char *barMat = bShowInlineLabel ? "ui/assets/slider2.tga" : matName.c_str();
	if (barMat && barMat[0] && rf->isMaterialOrImagePresent(barMat)) {
		gr->drawStretchPic(track.getX(), track.getY(), track.getW(), track.getH(), 0.f, 0.f, 1.f, 1.f, barMat);
	} else {
		float trackFrame[4] = { 0.55f, 0.55f, 0.55f, 0.85f * fadeAlpha };
		float trackBg[4]    = { 0.12f, 0.12f, 0.12f, 0.85f * fadeAlpha };
		float trackFill[4]  = { 0.55f, 0.48f, 0.22f, 0.85f * fadeAlpha };
		gr->drawRectRGBA(track.getX(), track.getY(), track.getW(), track.getH(), trackBg, trackFrame, 1.f);
		if (currentFrac > 0.01f) {
			gr->fillRectRGBA(track.getX() + 1.f, track.getY() + 1.f, (track.getW() - 2.f) * currentFrac, track.getH() - 2.f, trackFill);
		}
	}

	const float thumbW = 10.f;
	const float thumbH = track.getH() + 2.f;
	float thumbX = track.getX() + (track.getW() - thumbW) * currentFrac;
	float thumbY = track.getCenterY() - thumbH * 0.5f;

	const char *thumbCandidates[] = {
		thumbMaterial.c_str(),
		bShowInlineLabel ? "ui/assets/sliderbutt_1.tga" : "textures/menu/slider_thumb",
		"textures/mohmenu/slider_thumb",
		0
	};
	const char *foundThumb = 0;
	for (int i = 0; thumbCandidates[i]; i++) {
		if (thumbCandidates[i][0] && rf->isMaterialOrImagePresent(thumbCandidates[i])) {
			foundThumb = thumbCandidates[i];
			break;
		}
	}
	if (foundThumb) {
		gr->drawStretchPic(thumbX, thumbY, thumbW, thumbH, 0.f, 0.f, 1.f, 1.f, foundThumb);
	} else {
		float tBorder[4] = { 0.95f, 0.92f, 0.78f, 0.95f * fadeAlpha };
		float tFill[4]   = { isHovered ? 0.85f : 0.62f, isHovered ? 0.75f : 0.58f, 0.32f, 0.95f * fadeAlpha };
		gr->drawRectRGBA(thumbX, thumbY, thumbW, thumbH, tFill, tBorder, 1.f);
	}
}
