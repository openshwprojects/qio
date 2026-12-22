/*
============================================================================
Copyright (C) 2026 Qio contributors.

This file is part of Qio source code.
============================================================================
*/
// urc_menu_def_parser.h - Parser for idTech3 Team Arena / RTCW .menu and menus.txt files
// Populates the shared urcMgr_c, urc_c, and urcElement*_c GUI classes.
#ifndef __URC_MENU_DEF_PARSER_H__
#define __URC_MENU_DEF_PARSER_H__

class urcMgr_c;

// Parses a menu list file such as "ui/menus.txt" or "ui/ingame.txt" (loadMenu { "ui/..." })
bool URC_LoadMenuDefListFile(const char *listFilePath, urcMgr_c *mgr);

// Parses a single ".menu" file (assetGlobalDef + one or more menuDef blocks) into mgr
bool URC_ParseMenuDefFile(const char *menuFilePath, urcMgr_c *mgr);

#endif // __URC_MENU_DEF_PARSER_H__
