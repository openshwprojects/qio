/*
============================================================================
Copyright (C) 2026 Qio contributors.

This file is part of Qio source code.
============================================================================
*/
// urc_element_list.h - scrollable list / feeder listbox for .urc and RTCW .menu
#ifndef __URC_ELEMENT_LIST_H__
#define __URC_ELEMENT_LIST_H__

#include "urc_element_base.h"

struct urcListItem_s {
	str label;
	str value;
	str command;
};

class urcElementList_c : public urcElementBase_c {
	arraySTD_c<urcListItem_s> items;
	int feederType;
	bool bFeederPopulated;
	float rowHeight;
	int scrollRow;
	int selectedIndex;
	str doubleClickScript;

	void ensureFeederPopulated();
	void selectRow(int idx, class urcMgr_c *pMgr, bool triggerDoubleClick);
public:
	urcElementList_c();

	void setFeederType(int feeder) { feederType = feeder; bFeederPopulated = false; }
	void setRowHeight(float h) { if (h >= 10.f) rowHeight = h; }
	void setDoubleClickScript(const char *s) { doubleClickScript = s; }
	void addItem(const char *label, const char *val = "", const char *cmd = "");

	virtual bool parseURCProperty(class parser_c &p);
	virtual void renderURCElement(class urcMgr_c *pMgr);
	virtual void onElementClicked(int mouseX, int mouseY, class urcMgr_c *pMgr);
	virtual void onElementMouseWheel(int delta, int mouseX, int mouseY, class urcMgr_c *pMgr);

	virtual bool isClickable() const { return true; }
	virtual bool isList() const { return true; }
};

#endif // __URC_ELEMENT_LIST_H__
