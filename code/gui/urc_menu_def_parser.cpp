/*
============================================================================
Copyright (C) 2026 Qio contributors.

This file is part of Qio source code.
============================================================================
*/
// urc_menu_def_parser.cpp - Parser for idTech3 Team Arena / RTCW / CoD1 / CoD2 .menu and menus.txt files
#include "urc_menu_def_parser.h"
#include "urc_mgr.h"
#include "urc.h"
#include "urc_element_label.h"
#include "urc_element_button.h"
#include "urc_element_checkbox.h"
#include "urc_element_field.h"
#include "urc_element_pulldown.h"
#include "urc_element_slider.h"
#include "urc_element_bindList.h"
#include "urc_element_list.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <shared/parser.h>
#include <api/coreAPI.h>
#include <api/vfsAPI.h>

enum menuItemTypeCanonical_e {
	MITEM_TEXT            = 0,
	MITEM_BUTTON          = 1,
	MITEM_RADIOBUTTON     = 2,
	MITEM_CHECKBOX        = 3,
	MITEM_EDITFIELD       = 4,
	MITEM_COMBO           = 5,
	MITEM_LISTBOX         = 6,
	MITEM_MODEL           = 7,
	MITEM_OWNERDRAW       = 8,
	MITEM_NUMERICFIELD    = 9,
	MITEM_SLIDER          = 10,
	MITEM_YESNO           = 11,
	MITEM_MULTI           = 12,
	MITEM_BIND            = 13,
	MITEM_MENUMODEL       = 14,
	MITEM_VALIDFILEFIELD  = 15,
	MITEM_DVARENUM        = 100,
	MITEM_DECIMALFIELD    = 101,
};

struct menuNamedConst_s {
	const char *name;
	int value;
};

static const menuNamedConst_s g_menuNamedConsts[] = {
	{ "MENU_FALSE", 0 },
	{ "MENU_TRUE", 1 },

	{ "ITEM_TYPE_TEXT", MITEM_TEXT },
	{ "ITEM_TYPE_BUTTON", MITEM_BUTTON },
	{ "ITEM_TYPE_RADIOBUTTON", MITEM_RADIOBUTTON },
	{ "ITEM_TYPE_CHECKBOX", MITEM_CHECKBOX },
	{ "ITEM_TYPE_EDITFIELD", MITEM_EDITFIELD },
	{ "ITEM_TYPE_COMBO", MITEM_COMBO },
	{ "ITEM_TYPE_LISTBOX", MITEM_LISTBOX },
	{ "ITEM_TYPE_MODEL", MITEM_MODEL },
	{ "ITEM_TYPE_OWNERDRAW", MITEM_OWNERDRAW },
	{ "ITEM_TYPE_NUMERICFIELD", MITEM_NUMERICFIELD },
	{ "ITEM_TYPE_SLIDER", MITEM_SLIDER },
	{ "ITEM_TYPE_YESNO", MITEM_YESNO },
	{ "ITEM_TYPE_MULTI", MITEM_MULTI },
	{ "ITEM_TYPE_DVARENUM", MITEM_DVARENUM },
	{ "ITEM_TYPE_BIND", MITEM_BIND },
	{ "ITEM_TYPE_MENUMODEL", MITEM_MENUMODEL },
	{ "ITEM_TYPE_VALIDFILEFIELD", MITEM_VALIDFILEFIELD },
	{ "ITEM_TYPE_DECIMALFIELD", MITEM_DECIMALFIELD },
	{ "ITEM_TYPE_UPREDITFIELD", MITEM_EDITFIELD },

	{ "ITEM_ALIGN_LEFT", TA_LEFT },
	{ "ITEM_ALIGN_CENTER", TA_CENTER },
	{ "ITEM_ALIGN_RIGHT", TA_RIGHT },
	{ "ITEM_ALIGN_CENTER2", TA_CENTER },

	{ "ITEM_TEXTSTYLE_NORMAL", 0 },
	{ "ITEM_TEXTSTYLE_BLINK", 1 },
	{ "ITEM_TEXTSTYLE_PULSE", 2 },
	{ "ITEM_TEXTSTYLE_SHADOWED", 3 },
	{ "ITEM_TEXTSTYLE_OUTLINED", 4 },
	{ "ITEM_TEXTSTYLE_OUTLINESHADOWED", 5 },
	{ "ITEM_TEXTSTYLE_SHADOWEDMORE", 6 },

	{ "WINDOW_BORDER_NONE", 0 },
	{ "WINDOW_BORDER_FULL", 1 },
	{ "WINDOW_BORDER_HORZ", 2 },
	{ "WINDOW_BORDER_VERT", 3 },
	{ "WINDOW_BORDER_KCGRADIENT", 4 },

	{ "WINDOW_STYLE_EMPTY", WS_EMPTY },
	{ "WINDOW_STYLE_FILLED", WS_FILLED },
	{ "WINDOW_STYLE_GRADIENT", WS_GRADIENT },
	{ "WINDOW_STYLE_SHADER", WS_SHADER },
	{ "WINDOW_STYLE_TEAMCOLOR", WS_TEAMCOLOR },
	{ "WINDOW_STYLE_CINEMATIC", WS_CINEMATIC },
	{ "WINDOW_STYLE_CVAR_SHADER", WS_CVAR_SHADER },
	{ "WINDOW_STYLE_DVAR_SHADER", WS_CVAR_SHADER },
	{ "WINDOW_STYLE_LOADBAR", WS_LOADBAR },

	{ "UI_FONT_DEFAULT", 0 },
	{ "UI_FONT_NORMAL", 1 },
	{ "UI_FONT_BIG", 2 },
	{ "UI_FONT_SMALL", 3 },
	{ "UI_FONT_HANDWRITING", 4 },
	{ "UI_FONT_BOLD", 4 },
	{ "UI_FONT_CONSOLE", 5 },

	{ "HORIZONTAL_ALIGN_SUBLEFT", 0 },
	{ "HORIZONTAL_ALIGN_LEFT", 1 },
	{ "HORIZONTAL_ALIGN_CENTER", 2 },
	{ "HORIZONTAL_ALIGN_RIGHT", 3 },
	{ "HORIZONTAL_ALIGN_FULLSCREEN", 4 },
	{ "HORIZONTAL_ALIGN_NOSCALE", 5 },
	{ "HORIZONTAL_ALIGN_TO640", 6 },
	{ "HORIZONTAL_ALIGN_CENTER_SAFEAREA", 7 },
	{ "HORIZONTAL_ALIGN_DEFAULT", 0 },

	{ "VERTICAL_ALIGN_SUBTOP", 0 },
	{ "VERTICAL_ALIGN_TOP", 1 },
	{ "VERTICAL_ALIGN_CENTER", 2 },
	{ "VERTICAL_ALIGN_BOTTOM", 3 },
	{ "VERTICAL_ALIGN_FULLSCREEN", 4 },
	{ "VERTICAL_ALIGN_NOSCALE", 5 },
	{ "VERTICAL_ALIGN_TO480", 6 },
	{ "VERTICAL_ALIGN_CENTER_SAFEAREA", 7 },
	{ "VERTICAL_ALIGN_DEFAULT", 0 },

	{ "FEEDER_HEADS", 0x00 },
	{ "FEEDER_MAPS", 0x01 },
	{ "FEEDER_SERVERS", 0x02 },
	{ "FEEDER_CLANS", 0x03 },
	{ "FEEDER_CLAN_MEMBERS", 0x03 },
	{ "FEEDER_ALLMAPS", 0x04 },
	{ "FEEDER_MODS", 0x09 },
	{ "FEEDER_DEMOS", 0x0a },
	{ "FEEDER_CINEMATICS", 0x0f },
	{ "FEEDER_SAVEGAMES", 0x10 },
	{ "FEEDER_PLAYER_PROFILES", 0x18 },
	{ 0, 0 }
};

//=============================================================================
// Lightweight C-style #include / #define preprocessor for CoD1 & CoD2 .menu/.h
//=============================================================================

struct menuMacroDef_s {
	str name;
	str value;
};

class menuMacroTable_c {
	arraySTD_c<menuMacroDef_s> defs;
public:
	const char *find(const char *name) const {
		for (int i = (int)defs.size() - 1; i >= 0; i--) {
			if (!strcmp(defs[i].name.c_str(), name)) {
				return defs[i].value.c_str();
			}
		}
		return 0;
	}
	void set(const char *name, const char *value) {
		for (u32 i = 0; i < defs.size(); i++) {
			if (!strcmp(defs[i].name.c_str(), name)) {
				defs[i].value = value;
				return;
			}
		}
		menuMacroDef_s &d = defs.pushBack();
		d.name = name;
		d.value = value;
	}
	void remove(const char *name) {
		for (int i = (int)defs.size() - 1; i >= 0; i--) {
			if (!strcmp(defs[i].name.c_str(), name)) {
				defs.erase(i);
			}
		}
	}
};

static bool URC_IsIdentStart(char c) {
	return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

static bool URC_IsIdentChar(char c) {
	return URC_IsIdentStart(c) || (c >= '0' && c <= '9');
}

static void URC_StripMenuComments(const char *in, str &out) {
	out.clear();
	if (!in) {
		return;
	}
	arraySTD_c<char> buf;
	const char *p = in;
	if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) {
		p += 3;
	}
	bool inQuotes = false;
	while (*p) {
		if (*p == '"') {
			inQuotes = !inQuotes;
			buf.push_back(*p++);
			continue;
		}
		if (*p == '\n') {
			inQuotes = false;
			buf.push_back(*p++);
			continue;
		}
		if (!inQuotes) {
			if ((p[0] == '/' && p[1] == '/') || (p[0] == '\\' && p[1] == '\\')) {
				p += 2;
				while (*p && *p != '\n') {
					p++;
				}
				continue;
			}
			if (p[0] == '/' && p[1] == '*') {
				p += 2;
				while (*p && !(p[0] == '*' && p[1] == '/')) {
					if (*p == '\n') {
						buf.push_back('\n');
					}
					p++;
				}
				if (*p) {
					p += 2;
				}
				continue;
			}
		}
		buf.push_back(*p++);
	}
	buf.push_back(0);
	out = buf.getArray();
}

static void URC_ExpandMacrosInText(const char *src, const menuMacroTable_c &macros, arraySTD_c<char> &out, int depth) {
	if (!src || !*src) {
		return;
	}
	if (depth > 8) {
		while (*src) {
			out.push_back(*src++);
		}
		return;
	}
	const char *p = src;
	while (*p) {
		if (*p == '"') {
			out.push_back(*p++);
			while (*p && *p != '"' && *p != '\n') {
				out.push_back(*p++);
			}
			if (*p == '"') {
				out.push_back(*p++);
			}
			continue;
		}
		if (URC_IsIdentStart(*p)) {
			const char *idStart = p;
			p++;
			while (URC_IsIdentChar(*p)) {
				p++;
			}
			// Never substitute built-in named constants that carry canonical IDs (e.g. ITEM_TYPE_DVARENUM vs ITEM_TYPE_BIND)
			str ident;
			ident.setFromTo(idStart, p);
			bool isCanonicalConst = false;
			for (int k = 0; g_menuNamedConsts[k].name; k++) {
				if (!strcmp(ident.c_str(), g_menuNamedConsts[k].name)) {
					isCanonicalConst = true;
					break;
				}
			}
			const char *repl = isCanonicalConst ? 0 : macros.find(ident.c_str());
			if (repl) {
				URC_ExpandMacrosInText(repl, macros, out, depth + 1);
			} else {
				for (const char *c = idStart; c < p; c++) {
					out.push_back(*c);
				}
			}
			continue;
		}
		out.push_back(*p++);
	}
}

static bool URC_PreprocessMenuFileRecursive(const char *filePath, menuMacroTable_c &macros, arraySTD_c<char> &outBuf, int includeDepth) {
	if (!filePath || !filePath[0] || !g_vfs || includeDepth > 16) {
		return false;
	}
	if (!g_vfs->FS_FileExists(filePath)) {
		return false;
	}
	char *rawData = 0;
	int rawLen = g_vfs->FS_ReadFile(filePath, (void **)&rawData);
	if (!rawData || rawLen <= 0) {
		if (rawData) {
			g_vfs->FS_FreeFile(rawData);
		}
		return true; // empty optional file like ui/safearea.menu
	}
	str clean;
	URC_StripMenuComments(rawData, clean);
	g_vfs->FS_FreeFile(rawData);

	const char *p = clean.c_str();
	while (*p) {
		// Read one logical line (joining trailing '\' continuations)
		str line;
		arraySTD_c<char> lineChars;
		for (;;) {
			const char *lineStart = p;
			while (*p && *p != '\n') {
				p++;
			}
			const char *lineEnd = p;
			if (*p == '\n') {
				p++;
			}
			if (lineEnd > lineStart && lineEnd[-1] == '\r') {
				lineEnd--;
			}
			bool continued = false;
			const char *trimEnd = lineEnd;
			while (trimEnd > lineStart && (trimEnd[-1] == ' ' || trimEnd[-1] == '\t')) {
				trimEnd--;
			}
			if (trimEnd > lineStart && trimEnd[-1] == '\\') {
				trimEnd--;
				continued = true;
			}
			for (const char *c = lineStart; c < (continued ? trimEnd : lineEnd); c++) {
				lineChars.push_back(*c);
			}
			if (!continued || !*p) {
				break;
			}
			lineChars.push_back(' ');
		}
		lineChars.push_back(0);

		const char *lp = lineChars.getArray();
		while (*lp == ' ' || *lp == '\t') {
			lp++;
		}
		if (*lp == '#') {
			lp++;
			while (*lp == ' ' || *lp == '\t') {
				lp++;
			}
			if (!_strnicmp(lp, "include", 7) && (lp[7] == ' ' || lp[7] == '\t' || lp[7] == '"' || lp[7] == '<')) {
				lp += 7;
				while (*lp == ' ' || *lp == '\t') {
					lp++;
				}
				char closeCh = (*lp == '<') ? '>' : '"';
				if (*lp == '"' || *lp == '<') {
					lp++;
					const char *incStart = lp;
					while (*lp && *lp != closeCh) {
						lp++;
					}
					str incPath;
					incPath.setFromTo(incStart, lp);
					incPath.backSlashesToSlashes();
					if (incPath.size() > 0) {
						URC_PreprocessMenuFileRecursive(incPath.c_str(), macros, outBuf, includeDepth + 1);
						outBuf.push_back('\n');
					}
				}
			} else if (!_strnicmp(lp, "define", 6) && (lp[6] == ' ' || lp[6] == '\t')) {
				lp += 6;
				while (*lp == ' ' || *lp == '\t') {
					lp++;
				}
				if (URC_IsIdentStart(*lp)) {
					const char *nameStart = lp;
					lp++;
					while (URC_IsIdentChar(*lp)) {
						lp++;
					}
					str mName;
					mName.setFromTo(nameStart, lp);
					while (*lp == ' ' || *lp == '\t') {
						lp++;
					}
					const char *valStart = lp;
					const char *valEnd = valStart + strlen(valStart);
					while (valEnd > valStart && (valEnd[-1] == ' ' || valEnd[-1] == '\t')) {
						valEnd--;
					}
					str mVal;
					mVal.setFromTo(valStart, valEnd);
					macros.set(mName.c_str(), mVal.c_str());
				}
			} else if (!_strnicmp(lp, "undef", 5) && (lp[5] == ' ' || lp[5] == '\t')) {
				lp += 5;
				while (*lp == ' ' || *lp == '\t') {
					lp++;
				}
				if (URC_IsIdentStart(*lp)) {
					const char *nameStart = lp;
					lp++;
					while (URC_IsIdentChar(*lp)) {
						lp++;
					}
					str mName;
					mName.setFromTo(nameStart, lp);
					macros.remove(mName.c_str());
				}
			}
			continue;
		}

		URC_ExpandMacrosInText(lineChars.getArray(), macros, outBuf, 0);
		outBuf.push_back('\n');
	}
	return true;
}

//=============================================================================

static int URC_ParseMenuIntOrConst(parser_c &p) {
	str tok = p.getToken();
	if (tok.size() == 0) {
		return 0;
	}
	const char *s = tok.c_str();
	if ((s[0] >= '0' && s[0] <= '9') || s[0] == '-' || s[0] == '+') {
		if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
			return (int)strtol(s, 0, 16);
		}
		return atoi(s);
	}
	for (int i = 0; g_menuNamedConsts[i].name; i++) {
		if (!_stricmp(s, g_menuNamedConsts[i].name)) {
			return g_menuNamedConsts[i].value;
		}
	}
	return 0;
}

static int URC_ParseMenuItemType(parser_c &p, bool isCoD2Format) {
	str tok = p.getToken();
	if (tok.size() == 0) {
		return 0;
	}
	const char *s = tok.c_str();
	if ((s[0] >= '0' && s[0] <= '9') || s[0] == '-' || s[0] == '+') {
		int rawType = (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) ? (int)strtol(s, 0, 16) : atoi(s);
		if (isCoD2Format) {
			switch (rawType) {
			case 13: return MITEM_DVARENUM;
			case 14: return MITEM_BIND;
			case 15: return MITEM_MENUMODEL;
			case 16: return MITEM_VALIDFILEFIELD;
			case 17: return MITEM_DECIMALFIELD;
			case 18: return MITEM_EDITFIELD;
			default: return rawType;
			}
		}
		return rawType;
	}
	for (int i = 0; g_menuNamedConsts[i].name; i++) {
		if (!_stricmp(s, g_menuNamedConsts[i].name)) {
			return g_menuNamedConsts[i].value;
		}
	}
	return 0;
}

static borderStyle_e URC_MapRtcwBorder(int b) {
	switch (b) {
	case 0: return BS_NONE;
	case 1: return BS_FULL;
	case 2: return BS_HORZ;
	case 3: return BS_VERT;
	case 4: return BS_KCGRADIENT;
	default: return BS_NONE;
	}
}

static const char *URC_MapRtcwFontId(int fontId, bool isCoDFormat) {
	switch (fontId) {
	case 2: return "ui_big";
	case 3: return "ui_small";
	case 4: return isCoDFormat ? "ui_bold" : "ui_handwriting";
	case 5: return "ui_console";
	default: return "ui_normal";
	}
}

static bool URC_HasSameLineRectAlignToken(parser_c &p) {
	const char *cp = p.getCurDataPtr();
	if (!cp) {
		return false;
	}
	while (*cp == ' ' || *cp == '\t') {
		cp++;
	}
	if (!*cp || *cp == '\r' || *cp == '\n' || *cp == ';' || *cp == '}') {
		return false;
	}
	if ((*cp >= '0' && *cp <= '9') || *cp == '-' || *cp == '+') {
		return true;
	}
	if (!_strnicmp(cp, "HORIZONTAL_ALIGN_", 17) || !_strnicmp(cp, "VERTICAL_ALIGN_", 15)) {
		return true;
	}
	return false;
}

static void URC_ParseMenuRect(parser_c &p, float &rx, float &ry, float &rw, float &rh) {
	rx = p.getFloat();
	ry = p.getFloat();
	rw = p.getFloat();
	rh = p.getFloat();
	if (URC_HasSameLineRectAlignToken(p)) {
		int hAlign = URC_ParseMenuIntOrConst(p);
		int vAlign = 0;
		if (URC_HasSameLineRectAlignToken(p)) {
			vAlign = URC_ParseMenuIntOrConst(p);
		}
		if (hAlign == 2 || hAlign == 7) {
			rx += 320.f;
		} else if (hAlign == 3) {
			rx += 640.f;
		}
		if (vAlign == 2 || vAlign == 7) {
			ry += 240.f;
		} else if (vAlign == 3) {
			ry += 480.f;
		}
	}
}

// Extracts raw script text inside { ... }, preserving quotes and semicolons.
static bool URC_ExtractRawBraceBlock(parser_c &p, str &outScript) {
	outScript.clear();
	p.skipToNextToken();
	const char *cur = p.getCurDataPtr();
	if (!cur || *cur != '{') {
		return false;
	}
	cur++; // skip opening '{'
	const char *start = cur;
	int depth = 1;
	bool inQuotes = false;
	while (*cur && depth > 0) {
		if (!inQuotes && cur[0] == '/' && cur[1] == '/') {
			cur += 2;
			while (*cur && *cur != '\n') {
				cur++;
			}
			continue;
		}
		if (!inQuotes && cur[0] == '/' && cur[1] == '*') {
			cur += 2;
			while (*cur && !(cur[0] == '*' && cur[1] == '/')) {
				cur++;
			}
			if (*cur) cur += 2;
			continue;
		}
		if (*cur == '"') {
			inQuotes = !inQuotes;
		} else if (!inQuotes) {
			if (*cur == '{') {
				depth++;
			} else if (*cur == '}') {
				depth--;
				if (depth == 0) {
					break;
				}
			}
		}
		cur++;
	}
	outScript.setFromTo(start, cur);
	if (*cur == '}') {
		cur++;
	}
	p.setCurDataPtr(cur);
	return true;
}

static void URC_AppendScriptBlock(str &dst, const str &addition) {
	if (addition.size() == 0) {
		return;
	}
	if (dst.size() > 0) {
		dst.append(" ; ");
	}
	dst.append(addition);
}

static void URC_ParseCvarTestList(parser_c &p, arraySTD_c<str> &outList) {
	outList.clear();
	str raw;
	if (!URC_ExtractRawBraceBlock(p, raw)) {
		return;
	}
	parser_c sub(raw.c_str());
	while (!sub.atEOF()) {
		if (sub.atChar(';') || sub.atChar(',')) {
			continue;
		}
		str val = sub.getToken(";,");
		if (val.size()) {
			outList.push_back(val);
		}
	}
}

static void URC_PopulateDvarEnumOptions(const char *enumName, arraySTD_c<pullDownOption_s> &outOptions) {
	if (!enumName || !enumName[0]) {
		return;
	}
	if (!_stricmp(enumName, "r_mode") || !_stricmp(enumName, "ui_r_mode")) {
		const char *modes[][2] = {
			{ "640x480", "3" },
			{ "800x600", "4" },
			{ "1024x768", "6" },
			{ "1152x864", "7" },
			{ "1280x1024", "8" },
			{ "1600x1200", "9" },
			{ "2048x1536", "10" },
			{ "1280x720", "11" },
			{ "1920x1080", "12" },
		};
		for (u32 i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
			pullDownOption_s opt;
			opt.label = modes[i][0];
			opt.cvarValue = modes[i][1];
			outOptions.push_back(opt);
		}
	} else if (!_stricmp(enumName, "r_displayRefresh") || !_stricmp(enumName, "ui_r_displayRefresh")) {
		const char *rates[][2] = {
			{ "60 Hz", "60" },
			{ "75 Hz", "75" },
			{ "85 Hz", "85" },
			{ "100 Hz", "100" },
			{ "120 Hz", "120" },
			{ "144 Hz", "144" },
		};
		for (u32 i = 0; i < sizeof(rates) / sizeof(rates[0]); i++) {
			pullDownOption_s opt;
			opt.label = rates[i][0];
			opt.cvarValue = rates[i][1];
			outOptions.push_back(opt);
		}
	}
}

static void URC_ParseAssetGlobalDef(parser_c &p, urcMgr_c *mgr) {
	str raw;
	if (!URC_ExtractRawBraceBlock(p, raw)) {
		return;
	}
	parser_c sub(raw.c_str());
	while (!sub.atEOF()) {
		if (sub.atWord("cursor")) {
			mgr->setCursorMaterial(sub.getToken());
		} else if (sub.atWord("gradientBar")) {
			mgr->setGradientBarMaterial(sub.getToken());
		} else if (sub.atWord("font") || sub.atWord("smallFont") || sub.atWord("bigFont") ||
			sub.atWord("extraBigFont") || sub.atWord("boldFont") || sub.atWord("consoleFont")) {
			sub.getToken();
			sub.getFloat();
		} else if (sub.atWord("shadowColor")) {
			sub.getFloat(); sub.getFloat(); sub.getFloat(); sub.getFloat();
		} else if (sub.atWord("fadeClamp") || sub.atWord("fadeCycle") || sub.atWord("fadeAmount")) {
			sub.getFloat();
		} else {
			sub.getToken();
		}
	}
}

struct parsedRtcwItem_s {
	int itemType;
	bool hasExplicitType;
	bool visible;
	bool decoration;
	bool autoWrapped;
	str name;
	str group;
	float rx, ry, rw, rh;
	float originX, originY;
	windowStyle_e windowStyle;
	borderStyle_e borderStyle;
	float borderSize;
	fcolor4_c foreColor;
	fcolor4_c backColor;
	fcolor4_c borderColor;
	str background;
	str text;
	str textFile;
	float textScale;
	int textStyle;
	textAlign_e textAlign;
	float textAlignX;
	float textAlignY;
	str fontName;
	str cvar;
	float sliderMin, sliderMax;
	bool hasSliderRange;
	int maxChars;
	int feeder;
	float elementHeight;
	str cvarTest;
	cvarTestMode_e cvarTestMode;
	arraySTD_c<str> cvarTestValues;
	arraySTD_c<pullDownOption_s> multiOptions;
	str actionScript;
	str mouseEnterScript;
	str mouseExitScript;
	str doubleClickScript;
	bool isModelOrOwnerDraw;

	parsedRtcwItem_s() {
		itemType = MITEM_TEXT;
		hasExplicitType = false;
		visible = false;
		decoration = false;
		autoWrapped = false;
		rx = ry = rw = rh = 0.f;
		originX = originY = 0.f;
		windowStyle = WS_EMPTY;
		borderStyle = BS_NONE;
		borderSize = 1.f;
		foreColor.set(1.f, 1.f, 1.f, 1.f);
		backColor.set(0.f, 0.f, 0.f, 0.f);
		borderColor.set(0.5f, 0.5f, 0.5f, 0.5f);
		textScale = 0.25f;
		textStyle = 0;
		textAlign = TA_LEFT;
		textAlignX = 0.f;
		textAlignY = 0.f;
		fontName = "ui_normal";
		sliderMin = 0.f;
		sliderMax = 1.f;
		hasSliderRange = false;
		maxChars = 64;
		feeder = 0;
		elementHeight = 16.f;
		cvarTestMode = CTM_NONE;
		isModelOrOwnerDraw = false;
	}
};

static urcElementBase_c *URC_BuildElementFromRtcwItem(const parsedRtcwItem_s &it, const urc_c *parentMenu, float menuOriginX, float menuOriginY) {
	urcElementBase_c *el = 0;
	const int t = it.itemType;

	if (t == MITEM_MODEL || t == MITEM_MENUMODEL || it.isModelOrOwnerDraw) {
		urcElementLabel_c *lbl = new urcElementLabel_c();
		lbl->setRenderModelPlaceholder(true);
		el = lbl;
	} else if (t == MITEM_CHECKBOX || t == MITEM_YESNO || t == MITEM_RADIOBUTTON) {
		urcElementCheckbox_c *cb = new urcElementCheckbox_c();
		cb->setYesNoTextMode(t == MITEM_YESNO);
		el = cb;
	} else if (t == MITEM_EDITFIELD || t == MITEM_NUMERICFIELD || t == MITEM_VALIDFILEFIELD || t == MITEM_DECIMALFIELD) {
		urcElementField_c *fld = new urcElementField_c();
		fld->setNumericOnly(t == MITEM_NUMERICFIELD || t == MITEM_DECIMALFIELD);
		fld->setMaxChars(it.maxChars);
		fld->setShowInlineLabel(it.text.size() > 0);
		el = fld;
	} else if (t == MITEM_MULTI || t == MITEM_COMBO || t == MITEM_DVARENUM) {
		urcElementPullDown_c *pd = new urcElementPullDown_c();
		pd->setInlineMultiMode(true);
		for (u32 i = 0; i < it.multiOptions.size(); i++) {
			pd->addMultiOption(it.multiOptions[i].label.c_str(), it.multiOptions[i].cvarValue.c_str());
		}
		el = pd;
	} else if (t == MITEM_SLIDER) {
		urcElementSlider_c *sl = new urcElementSlider_c();
		if (it.hasSliderRange) {
			sl->setRange(it.sliderMin, it.sliderMax, 0.f);
		}
		sl->setShowInlineLabel(true);
		el = sl;
	} else if (t == MITEM_BIND) {
		urcElementBindList_c *bl = new urcElementBindList_c();
		bl->setupSingleBindCommand(it.text.c_str(), it.cvar.c_str());
		el = bl;
	} else if (t == MITEM_LISTBOX) {
		urcElementList_c *lst = new urcElementList_c();
		lst->setFeederType(it.feeder);
		lst->setRowHeight(it.elementHeight);
		lst->setDoubleClickScript(it.doubleClickScript.c_str());
		el = lst;
	} else if (!it.decoration && (t == MITEM_BUTTON || it.actionScript.size() > 0)) {
		el = new urcElementButton_c();
	} else {
		urcElementLabel_c *lbl = new urcElementLabel_c();
		if (it.textFile.size() > 0) {
			lbl->setTextFilePath(it.textFile.c_str());
		}
		el = lbl;
	}

	const rect_c &mr = parentMenu->getMenuRect();
	const float ofsX = (parentMenu->isFullScreen() ? 0.f : mr.getX()) + menuOriginX + it.originX;
	const float ofsY = (parentMenu->isFullScreen() ? 0.f : mr.getY()) + menuOriginY + it.originY;

	float finalW = it.rw;
	float finalH = it.rh;
	if (!it.decoration && (t == MITEM_BUTTON || it.actionScript.size() > 0)) {
		if (fabs(finalW) < 2.f && it.text.size() > 0) {
			finalW = 160.f;
		}
		if (fabs(finalH) < 2.f && it.text.size() > 0) {
			finalH = 16.f;
		}
	}

	el->setName(it.name.c_str());
	el->setGroup(it.group.c_str());
	el->setRect(it.rx + ofsX, it.ry + ofsY, finalW, finalH);
	el->setVisible(it.visible);
	el->setDecoration(it.decoration);
	el->setWindowStyle(it.windowStyle);
	el->setBorderStyle(it.borderStyle);
	el->setBorderSize(it.borderSize);
	el->setFgColor(it.foreColor);
	el->setBgColor(it.backColor);
	el->setBorderColor(it.borderColor);
	el->setFocusColor(parentMenu->getFocusColor());
	el->setMatName(it.background.c_str());
	el->setTitle(it.text.c_str());
	el->setFontName(it.fontName.c_str());
	el->setTextScale(it.textScale);
	el->setTextStyle(it.textStyle);
	el->setTextAlign(it.textAlign);
	el->setAutoWrapped(it.autoWrapped);
	el->setExplicitTextOffset(it.textAlignX, it.textAlignY);
	const bool isCvarBoundControl = (t == MITEM_CHECKBOX || t == MITEM_YESNO || t == MITEM_RADIOBUTTON ||
		t == MITEM_EDITFIELD || t == MITEM_NUMERICFIELD || t == MITEM_VALIDFILEFIELD || t == MITEM_DECIMALFIELD ||
		t == MITEM_MULTI || t == MITEM_COMBO || t == MITEM_DVARENUM || t == MITEM_SLIDER);
	if (it.cvar.size() > 0 && t != MITEM_BIND &&
		(isCvarBoundControl || it.windowStyle == WS_CVAR_SHADER || it.text.size() == 0)) {
		el->setLinkCvar(it.cvar.c_str());
	}
	if (it.windowStyle == WS_CVAR_SHADER) {
		el->setLinkCvarToShader(true);
	}
	if (it.cvarTest.size() > 0 && it.cvarTestMode != CTM_NONE) {
		el->setCvarTest(it.cvarTest.c_str());
		el->setCvarTestMode(it.cvarTestMode, it.cvarTestValues);
	}
	el->setMenuActionScript(it.actionScript.c_str());
	el->setMenuMouseEnterScript(it.mouseEnterScript.c_str());
	el->setMenuMouseExitScript(it.mouseExitScript.c_str());
	el->finalizeElementSetup();
	return el;
}

static void URC_ParseRtcwItemDef(parser_c &p, urc_c *menu, float menuOriginX, float menuOriginY, bool isCoD2Format, bool isCoDFormat) {
	str raw;
	if (!URC_ExtractRawBraceBlock(p, raw)) {
		return;
	}
	parsedRtcwItem_s it;
	parser_c sub(raw.c_str());
	while (!sub.atEOF()) {
		sub.skipToNextToken();
		const char *cp = sub.getCurDataPtr();
		if (!cp || !*cp) {
			break;
		}
		if (cp[0] == '\\' && cp[1] == '\\') {
			sub.skipLine();
			continue;
		}
		if (cp[0] == ';') {
			sub.setCurDataPtr(cp + 1);
			continue;
		}

		if (sub.atWord("name")) {
			it.name = sub.getToken();
		} else if (sub.atWord("group")) {
			it.group = sub.getToken();
		} else if (sub.atWord("text")) {
			it.text = sub.getToken();
		} else if (sub.atWord("textfile")) {
			it.textFile = sub.getToken();
		} else if (sub.atWord("rect")) {
			URC_ParseMenuRect(sub, it.rx, it.ry, it.rw, it.rh);
		} else if (sub.atWord("origin")) {
			it.originX = sub.getFloat();
			it.originY = sub.getFloat();
		} else if (sub.atWord("style")) {
			it.windowStyle = (windowStyle_e)URC_ParseMenuIntOrConst(sub);
		} else if (sub.atWord("type")) {
			it.itemType = URC_ParseMenuItemType(sub, isCoD2Format);
			it.hasExplicitType = true;
		} else if (sub.atWord("decoration")) {
			it.decoration = true;
		} else if (sub.atWord("autowrapped") || sub.atWord("wrapped")) {
			it.autoWrapped = true;
		} else if (sub.atWord("visible")) {
			it.visible = (URC_ParseMenuIntOrConst(sub) != 0);
		} else if (sub.atWord("border")) {
			it.borderStyle = URC_MapRtcwBorder(URC_ParseMenuIntOrConst(sub));
		} else if (sub.atWord("bordersize")) {
			it.borderSize = sub.getFloat();
		} else if (sub.atWord("forecolor")) {
			it.foreColor.set(sub.getFloat(), sub.getFloat(), sub.getFloat(), sub.getFloat());
		} else if (sub.atWord("backcolor")) {
			it.backColor.set(sub.getFloat(), sub.getFloat(), sub.getFloat(), sub.getFloat());
		} else if (sub.atWord("bordercolor") || sub.atWord("outlinecolor")) {
			it.borderColor.set(sub.getFloat(), sub.getFloat(), sub.getFloat(), sub.getFloat());
		} else if (sub.atWord("background")) {
			it.background = sub.getToken();
		} else if (sub.atWord("cinematic")) {
			sub.getToken();
		} else if (sub.atWord("textscale")) {
			it.textScale = sub.getFloat();
		} else if (sub.atWord("textstyle")) {
			it.textStyle = URC_ParseMenuIntOrConst(sub);
		} else if (sub.atWord("textalign") || sub.atWord("align")) {
			int a = URC_ParseMenuIntOrConst(sub);
			if (a == 3) a = TA_CENTER;
			if (a >= 0 && a <= 2) {
				it.textAlign = (textAlign_e)a;
			}
		} else if (sub.atWord("textalignx")) {
			it.textAlignX = sub.getFloat();
		} else if (sub.atWord("textaligny")) {
			it.textAlignY = sub.getFloat();
		} else if (sub.atWord("textfont")) {
			it.fontName = URC_MapRtcwFontId(URC_ParseMenuIntOrConst(sub), isCoDFormat);
		} else if (sub.atWord("cvar") || sub.atWord("dvar")) {
			it.cvar = sub.getToken();
		} else if (sub.atWord("cvarFloat") || sub.atWord("dvarFloat")) {
			it.cvar = sub.getToken();
			sub.getFloat(); // default value
			it.sliderMin = sub.getFloat();
			it.sliderMax = sub.getFloat();
			it.hasSliderRange = true;
		} else if (sub.atWord("cvarFloatList") || sub.atWord("dvarFloatList")) {
			str listRaw;
			if (URC_ExtractRawBraceBlock(sub, listRaw)) {
				parser_c lp(listRaw.c_str());
				while (!lp.atEOF()) {
					if (lp.atChar(',') || lp.atChar(';')) continue;
					pullDownOption_s opt;
					opt.label = lp.getToken(",;");
					if (lp.atEOF()) break;
					lp.atChar(',');
					opt.cvarValue = lp.getToken(",;");
					if (opt.label.size()) {
						it.multiOptions.push_back(opt);
					}
				}
			}
		} else if (sub.atWord("cvarStrList") || sub.atWord("dvarStrList")) {
			str listRaw;
			if (URC_ExtractRawBraceBlock(sub, listRaw)) {
				parser_c lp(listRaw.c_str());
				while (!lp.atEOF()) {
					if (lp.atChar(',') || lp.atChar(';')) continue;
					pullDownOption_s opt;
					opt.label = lp.getToken(",;");
					if (lp.atEOF()) break;
					lp.atChar(',');
					lp.atChar(';');
					opt.cvarValue = lp.getToken(",;");
					if (opt.label.size()) {
						it.multiOptions.push_back(opt);
					}
				}
			}
		} else if (sub.atWord("dvarEnumList")) {
			str enumName = sub.getToken();
			URC_PopulateDvarEnumOptions(enumName.c_str(), it.multiOptions);
		} else if (sub.atWord("cvarTest") || sub.atWord("dvarTest")) {
			it.cvarTest = sub.getToken();
		} else if (sub.atWord("showCvar") || sub.atWord("showDvar")) {
			it.cvarTestMode = CTM_SHOW;
			URC_ParseCvarTestList(sub, it.cvarTestValues);
		} else if (sub.atWord("hideCvar") || sub.atWord("hideDvar")) {
			it.cvarTestMode = CTM_HIDE;
			URC_ParseCvarTestList(sub, it.cvarTestValues);
		} else if (sub.atWord("enableCvar") || sub.atWord("enableDvar")) {
			it.cvarTestMode = CTM_ENABLE;
			URC_ParseCvarTestList(sub, it.cvarTestValues);
		} else if (sub.atWord("disableCvar") || sub.atWord("disableDvar")) {
			it.cvarTestMode = CTM_DISABLE;
			URC_ParseCvarTestList(sub, it.cvarTestValues);
		} else if (sub.atWord("focusDvar") || sub.atWord("focusCvar")) {
			str ignored;
			URC_ExtractRawBraceBlock(sub, ignored);
		} else if (sub.atWord("execKey")) {
			sub.getToken();
			str ignored;
			URC_ExtractRawBraceBlock(sub, ignored);
		} else if (sub.atWord("execKeyInt")) {
			sub.getInteger();
			str ignored;
			URC_ExtractRawBraceBlock(sub, ignored);
		} else if (sub.atWord("maxchars") || sub.atWord("maxPaintChars")) {
			it.maxChars = sub.getInteger();
		} else if (sub.atWord("feeder")) {
			it.feeder = URC_ParseMenuIntOrConst(sub);
		} else if (sub.atWord("elementheight")) {
			it.elementHeight = sub.getFloat();
		} else if (sub.atWord("elementwidth") || sub.atWord("elementtype")) {
			URC_ParseMenuIntOrConst(sub);
		} else if (sub.atWord("columns")) {
			int numCols = sub.getInteger();
			for (int c = 0; c < numCols * 3 && !sub.atEOF(); c++) {
				sub.getFloat();
			}
		} else if (sub.atWord("doubleClick")) {
			URC_ExtractRawBraceBlock(sub, it.doubleClickScript);
		} else if (sub.atWord("action")) {
			URC_ExtractRawBraceBlock(sub, it.actionScript);
		} else if (sub.atWord("mouseEnter") || sub.atWord("onFocus")) {
			str blk;
			if (URC_ExtractRawBraceBlock(sub, blk)) {
				URC_AppendScriptBlock(it.mouseEnterScript, blk);
			}
		} else if (sub.atWord("mouseExit") || sub.atWord("leaveFocus")) {
			str blk;
			if (URC_ExtractRawBraceBlock(sub, blk)) {
				URC_AppendScriptBlock(it.mouseExitScript, blk);
			}
		} else if (sub.atWord("accept")) {
			str ignored;
			URC_ExtractRawBraceBlock(sub, ignored);
		} else if (sub.atWord("ownerdraw")) {
			URC_ParseMenuIntOrConst(sub);
			it.isModelOrOwnerDraw = true;
		} else if (sub.atWord("ownerdrawFlag")) {
			URC_ParseMenuIntOrConst(sub);
		} else if (sub.atWord("asset_model")) {
			sub.getToken();
			it.isModelOrOwnerDraw = true;
		} else if (sub.atWord("model_origin")) {
			sub.getFloat(); sub.getFloat(); sub.getFloat();
		} else if (sub.atWord("model_animplay")) {
			sub.getInteger(); sub.getInteger(); sub.getInteger(); sub.getInteger();
		} else if (sub.atWord("model_angle") || sub.atWord("model_fovx") || sub.atWord("model_fovy")) {
			sub.getFloat();
		} else if (sub.atWord("addColorRange") || sub.atWord("addColorRangeRel")) {
			for (int k = 0; k < 6 && !sub.atEOF(); k++) sub.getFloat();
		} else {
			sub.getToken();
			sub.skipToNextToken();
			const char *nextCh = sub.getCurDataPtr();
			if (nextCh && *nextCh == '{') {
				str ignored;
				URC_ExtractRawBraceBlock(sub, ignored);
			} else {
				sub.skipLine();
			}
		}
	}

	urcElementBase_c *built = URC_BuildElementFromRtcwItem(it, menu, menuOriginX, menuOriginY);
	if (built) {
		menu->addElement(built);
	}
}

static void URC_ParseRtcwMenuDef(parser_c &p, const char *filePath, urcMgr_c *mgr, bool isCoD2Format, bool isCoDFormat) {
	str raw;
	if (!URC_ExtractRawBraceBlock(p, raw)) {
		return;
	}
	urc_c *menu = new urc_c();
	menu->setFName(filePath);
	menu->setVirtualScreen(true, 640, 480);
	float menuOriginX = 0.f;
	float menuOriginY = 0.f;

	parser_c sub(raw.c_str());
	while (!sub.atEOF()) {
		sub.skipToNextToken();
		const char *cp = sub.getCurDataPtr();
		if (!cp || !*cp) {
			break;
		}
		if (cp[0] == '\\' && cp[1] == '\\') {
			sub.skipLine();
			continue;
		}
		if (cp[0] == ';') {
			sub.setCurDataPtr(cp + 1);
			continue;
		}

		if (sub.atWord("itemDef")) {
			URC_ParseRtcwItemDef(sub, menu, menuOriginX, menuOriginY, isCoD2Format, isCoDFormat);
		} else if (sub.atWord("name")) {
			menu->setName(sub.getToken());
		} else if (sub.atWord("fullScreen")) {
			menu->setFullScreen(URC_ParseMenuIntOrConst(sub) != 0);
		} else if (sub.atWord("popup")) {
			menu->setPopup(true);
		} else if (sub.atWord("outOfBoundsClick")) {
			menu->setPopup(true);
		} else if (sub.atWord("visible")) {
			URC_ParseMenuIntOrConst(sub);
		} else if (sub.atWord("rect")) {
			float x = 0.f, y = 0.f, w = 640.f, h = 480.f;
			URC_ParseMenuRect(sub, x, y, w, h);
			menu->setMenuRect(x, y, w, h);
		} else if (sub.atWord("origin")) {
			menuOriginX = sub.getFloat();
			menuOriginY = sub.getFloat();
		} else if (sub.atWord("style")) {
			menu->setWindowStyle((windowStyle_e)URC_ParseMenuIntOrConst(sub));
		} else if (sub.atWord("border")) {
			menu->setBorderStyle(URC_MapRtcwBorder(URC_ParseMenuIntOrConst(sub)));
		} else if (sub.atWord("bordersize")) {
			menu->setBorderSize(sub.getFloat());
		} else if (sub.atWord("backcolor")) {
			fcolor4_c c;
			c.set(sub.getFloat(), sub.getFloat(), sub.getFloat(), sub.getFloat());
			menu->setBgColor(c);
		} else if (sub.atWord("forecolor") || sub.atWord("disablecolor")) {
			fcolor4_c c;
			c.set(sub.getFloat(), sub.getFloat(), sub.getFloat(), sub.getFloat());
			if (!sub.atWord("disablecolor")) {
				menu->setFgColor(c);
			}
		} else if (sub.atWord("focusColor")) {
			fcolor4_c c;
			c.set(sub.getFloat(), sub.getFloat(), sub.getFloat(), sub.getFloat());
			menu->setFocusColor(c);
		} else if (sub.atWord("bordercolor") || sub.atWord("outlinecolor")) {
			fcolor4_c c;
			c.set(sub.getFloat(), sub.getFloat(), sub.getFloat(), sub.getFloat());
			menu->setBorderColor(c);
		} else if (sub.atWord("background")) {
			menu->setBackgroundMaterial(sub.getToken());
		} else if (sub.atWord("onOpen")) {
			str script;
			if (URC_ExtractRawBraceBlock(sub, script)) {
				menu->setOnOpenScript(script.c_str());
			}
		} else if (sub.atWord("onClose")) {
			str script;
			if (URC_ExtractRawBraceBlock(sub, script)) {
				menu->setOnCloseScript(script.c_str());
			}
		} else if (sub.atWord("onESC")) {
			str script;
			if (URC_ExtractRawBraceBlock(sub, script)) {
				menu->setOnEscScript(script.c_str());
			}
		} else if (sub.atWord("execKey")) {
			sub.getToken();
			str ignored;
			URC_ExtractRawBraceBlock(sub, ignored);
		} else if (sub.atWord("execKeyInt")) {
			sub.getInteger();
			str ignored;
			URC_ExtractRawBraceBlock(sub, ignored);
		} else if (sub.atWord("soundLoop") || sub.atWord("cinematic")) {
			sub.getToken();
		} else if (sub.atWord("fadeClamp") || sub.atWord("fadeAmount") || sub.atWord("fadeCycle")) {
			sub.getFloat();
		} else {
			sub.getToken();
			sub.skipToNextToken();
			const char *nextCh = sub.getCurDataPtr();
			if (nextCh && *nextCh == '{') {
				str ignored;
				URC_ExtractRawBraceBlock(sub, ignored);
			} else {
				sub.skipLine();
			}
		}
	}

	if (menu->getName() && menu->getName()[0]) {
		menu->setLoaded(true);
		mgr->registerPreloadedMenu(menu);
	} else {
		delete menu;
	}
}

bool URC_ParseMenuDefFile(const char *menuFilePath, urcMgr_c *mgr) {
	if (!menuFilePath || !menuFilePath[0] || !mgr || !g_vfs) {
		return true;
	}
	menuMacroTable_c macros;
	arraySTD_c<char> preprocessed;
	if (!URC_PreprocessMenuFileRecursive(menuFilePath, macros, preprocessed, 0)) {
		return true;
	}
	preprocessed.push_back(0);

	const bool isCoD2Format = g_vfs->FS_FileExists("ui/menudefinition.h");
	const bool isCoDFormat = isCoD2Format || g_vfs->FS_FileExists("localizedstrings/english/menu.str") || g_vfs->FS_FileExists("localizedstrings/menu.str");

	parser_c p;
	p.setup(preprocessed.getArray());
	p.setDebugFileName(menuFilePath);

	while (!p.atEOF()) {
		p.skipToNextToken();
		const char *cp = p.getCurDataPtr();
		if (!cp || !*cp) {
			break;
		}
		if (cp[0] == '{' || cp[0] == '}') {
			p.setCurDataPtr(cp + 1);
			continue;
		}
		if (p.atWord("assetGlobalDef")) {
			URC_ParseAssetGlobalDef(p, mgr);
		} else if (p.atWord("menuDef")) {
			URC_ParseRtcwMenuDef(p, menuFilePath, mgr, isCoD2Format, isCoDFormat);
		} else {
			p.getToken();
		}
	}
	return false;
}

bool URC_LoadMenuDefListFile(const char *listFilePath, urcMgr_c *mgr) {
	if (!listFilePath || !listFilePath[0] || !mgr) {
		return true;
	}
	if (!g_vfs->FS_FileExists(listFilePath)) {
		return true;
	}
	parser_c p;
	if (p.openFile(listFilePath)) {
		return true;
	}
	int loadedCount = 0;
	while (!p.atEOF()) {
		if (p.atChar('{') || p.atChar('}')) {
			continue;
		}
		if (p.atWord("loadMenu")) {
			str block;
			if (URC_ExtractRawBraceBlock(p, block)) {
				parser_c bp(block.c_str());
				str menuPath = bp.getToken();
				if (menuPath.size() > 0) {
					if (!URC_ParseMenuDefFile(menuPath.c_str(), mgr)) {
						loadedCount++;
					}
				}
			}
		} else {
			p.getToken();
		}
	}
	g_core->Print("GUI: loaded %d .menu files from %s\n", loadedCount, listFilePath);
	return false;
}
