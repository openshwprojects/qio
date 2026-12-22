/*
============================================================================
Copyright (C) 2012 V.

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
// parser.cpp - simple parser class
#include "parser.h"
#include <api/vfsAPI.h>

parser_c::parser_c() {
	base = 0;
	p = 0;
	fileData = 0;
	lineCountPtr = 0;
	cachedLineNum = 0;
	lastRawTokenStart = 0;
	lastRawTokenEnd = 0;
}
parser_c::parser_c(const char *rawTextData) {
	base = rawTextData;
	p = rawTextData;
	fileData = 0;
	lineCountPtr = rawTextData;
	cachedLineNum = 0;
	lastRawTokenStart = 0;
	lastRawTokenEnd = 0;
}
parser_c::~parser_c() {
	clear();
}

void parser_c::clear() {
	if(fileData) {
		g_vfs->FS_FreeFile(fileData);
		fileData = 0;
	}
	base = 0;
	p = 0;
	lineCountPtr = 0;
	cachedLineNum = 0;
	lastRawTokenStart = 0;
	lastRawTokenEnd = 0;
}
bool parser_c::openFile(const char *fname) {
	this->clear();
	int len = g_vfs->FS_ReadFile(fname,(void**)&fileData);
	(void)len;
	if(fileData == 0) {
		return true; // cannot open
	}
	base = (const char *)fileData;
	p = base;
	lineCountPtr = base;
	cachedLineNum = 0;
	debugFileName = fname;
	return false;
}
void parser_c::setup(const char *newText, const char *newP) {
	this->clear();
	base = newText;
	if(newP == 0) {
		p = base;
	} else {
		p = newP;
	}
	lineCountPtr = base;
	cachedLineNum = 0;
}
void parser_c::setDebugFileName(const char *newDebugFileName) {
	this->debugFileName = newDebugFileName;
}
bool parser_c::isNextTokenInQuotationMarks() {
	const char *savedP = p;
	bool eof = skipToNextToken();
	if(!eof && *p == '"') {
		p = savedP;
		return true;
	}
	p = savedP;
	return false;
}
bool parser_c::skipCommentsAndWS() {
	const char *cur = p;
	if(cur == 0)
		return true;
	while(*cur) {
		if((unsigned char)*cur <= ' ') {
			if(*cur == ' ' || *cur == '\n' || *cur == '\t' || *cur == '\r') {
				cur++;
				continue;
			}
			break;
		}
		if(cur[0] == '/') {
			if(cur[1] == '*') {
				cur += 2;
				while(1) {
					if(*cur == 0) {
						p = cur;
						return true; // EOF
					} else if(cur[0] == '*' && cur[1] == '/') {
						cur += 2;
						break;
					}
					cur++;
				}
				continue;
			} else if(cur[1] == '/') {
				cur += 2;
				while(*cur != '\n') {
					if(*cur == 0) {
						p = cur;
						return true; // EOF
					}
					cur++;
				}
				cur++;
				continue;
			}
		}
		break;
	}
	p = cur;
	return (*cur == 0);
}

const char *parser_c::getToken(str &out, const char *stopSet, bool bAllowStringEscaping) {
	if(&out == &this->lastToken) {
		lastRawTokenStart = 0;
	}
	if(skipToNextToken()) {
		out.clear();
		return 0;
	}
	const char *cur = p;
	const char *start, *end;
	if(*cur == '"') {
		cur++;
		start = cur;
		if(bAllowStringEscaping) {
			while(1) {
				if(*cur == '"' && cur[-1] != '\\') {
					break;
				}
				if(*cur == 0) {
					break;
				}
				cur++;
			}
		} else {
			while(*cur != '"' && *cur != 0) {
				cur++;
			}
		}
		end = cur;
		if(*cur != 0) {
			cur++;
		}
	} else if(stopSet == 0) {
		start = cur;
		while(1) {
			while((unsigned char)*cur > ' ') {
				cur++;
			}
			if(*cur == 0 || TextParse_IsWS(*cur)) {
				break;
			}
			cur++;
		}
		end = cur;
	} else {
		start = cur;
		while(*cur != 0 && !TextParse_IsWS(*cur) && !isCharInCharset(stopSet, *cur)) {
			cur++;
		}
		end = cur;
	}
	p = cur;
	out.setFromTo(start, end);
	return out;
}

const char *parser_c::getLine(str &out, const char *stopSet) {
	if(&out == &this->lastToken) {
		lastRawTokenStart = 0;
	}
	if(skipToNextToken()) {
		out.clear();
		return 0;
	}
	const char *cur = p;
	const char *start = cur;
	if(stopSet == 0) {
		while(1) {
			char c = *cur;
			if(c == '\n' || c == 0) {
				break;
			}
			if(c == '/' && cur[1] == '/') {
				out.setFromTo(start, cur);
				out.stripTrailing("\r");
				while(*cur != '\n' && *cur != 0) {
					cur++;
				}
				p = cur;
				return out;
			}
			cur++;
		}
	} else {
		while(1) {
			char c = *cur;
			if(c == '\n' || c == 0 || isCharInCharset(stopSet, c)) {
				break;
			}
			if(c == '/' && cur[1] == '/') {
				out.setFromTo(start, cur);
				out.stripTrailing("\r");
				while(*cur != '\n' && *cur != 0) {
					cur++;
				}
				p = cur;
				return out;
			}
			cur++;
		}
	}
	p = cur;
	out.setFromTo(start, cur);
	out.stripTrailing("\r");
	return out;
}

const char *parser_c::getD3Token() {
	lastRawTokenStart = 0;
	if(skipToNextToken()) {
		lastToken.clear();
		return 0;
	}
	if(*p == ',') {
		p++;
		if(skipToNextToken()) {
			lastToken.clear();
			return 0;
		}
	}
	const char *cur = p;
	if(*cur == '"') {
		cur++;
		const char *start = cur;
		while(*cur != '"' && *cur != 0) {
			cur++;
		}
		lastToken.setFromTo(start, cur);
		if(*cur == '"') {
			cur++;
		}
		if(*cur == ',') {
			cur++;
		}
		p = cur;
		return lastToken;
	}
	const char *start = cur;
	cur++;
	while(*cur != 0 && !TextParse_IsWS(*cur)) {
		if(*cur == ',') {
			lastToken.setFromTo(start, cur);
			p = cur + 1;
			return lastToken;
		}
		cur++;
	}
	lastToken.setFromTo(start, cur);
	p = cur;
	return lastToken;
}

void parser_c::skipLine() {
	if(p == 0)
		return;
	const char *nl = strchr(p, '\n');
	if(nl) {
		p = nl;
	} else {
		p += strlen(p);
	}
}

u32 parser_c::getCurrentLineNumber() const {
	if(base == 0 || p == 0)
		return 0;
	if(lineCountPtr == 0 || p < lineCountPtr) {
		lineCountPtr = base;
		cachedLineNum = 0;
	}
	const char *cur = lineCountPtr;
	u32 lineNum = cachedLineNum;
	while(cur < p) {
		const char *nl = (const char *)memchr(cur, '\n', (size_t)(p - cur));
		if(nl == 0) {
			break;
		}
		lineNum++;
		cur = nl + 1;
	}
	lineCountPtr = p;
	cachedLineNum = lineNum;
	return lineNum;
}
