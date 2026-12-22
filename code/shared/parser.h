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
// parser.h - simple parser class
#ifndef __SHARED_PARSER_H__
#define __SHARED_PARSER_H__

#include "typedefs.h"
#include "str.h"
#include "textNumericParse.h"
#include <api/coreAPI.h>

class parser_c {
	const char *base; // start of the text
	const char *p; // current position in the text
	char *fileData; // alloced by filesystem in parser_c::openFile
	mutable const char *lineCountPtr;
	mutable u32 cachedLineNum;
	mutable const char *lastRawTokenStart;
	mutable const char *lastRawTokenEnd;
	str debugFileName;
	mutable str lastToken;

	static bool isCharInCharset(const char *set, char c) {
		if(set == 0)
			return false;
		while(*set) {
			if(*set == c)
				return true;
			set++;
		}
		return false;
	}
	bool skipCommentsAndWS();
public:
	parser_c();
	parser_c(const char *rawTextData);
	~parser_c();
	bool openFile(const char *fname);
	void setup(const char *newText, const char *newP = 0);
	void clear();
	void setDebugFileName(const char *newDebugFileName);

	// returns true if next token is inside a pair of "
	bool isNextTokenInQuotationMarks();

	// returns true if eof is reached
	inline bool skipToNextToken() {
		const char *cur = p;
		if(cur == 0)
			return true;
		if((unsigned char)*cur > ' ') {
			if(cur[0] == '/' && (cur[1] == '/' || cur[1] == '*')) {
				return skipCommentsAndWS();
			}
			return false;
		}
		while((unsigned char)*cur <= ' ') {
			if(*cur == 0) {
				p = cur;
				return true;
			}
			if(*cur == ' ' || *cur == '\n' || *cur == '\t' || *cur == '\r') {
				cur++;
			} else {
				break;
			}
		}
		p = cur;
		if(cur[0] == '/' && (cur[1] == '/' || cur[1] == '*')) {
			return skipCommentsAndWS();
		}
		return (*cur == 0);
	}
	bool tryToGetNextToken(const char *stopSet = 0) {
		lastRawTokenStart = 0;
		getToken(this->lastToken, stopSet);
		if(this->lastToken.size())
			return false;
		return true;
	}
	const char *getToken(str &out, const char *stopSet = 0, bool bAllowStringEscaping = false);
	const char *getToken(const char *stopSet = 0) {
		lastRawTokenStart = 0;
		return getToken(this->lastToken, stopSet);
	}
	const char *getLine(str &out, const char *stopSet = 0);
	const char *getLine(const char *stopSet = 0) {
		lastRawTokenStart = 0;
		return getLine(this->lastToken, stopSet);
	}
	const char *getLastStoredToken() const {
		if(lastRawTokenStart) {
			lastToken.setFromTo(lastRawTokenStart, lastRawTokenEnd);
			lastRawTokenStart = 0;
		}
		return lastToken;
	}
	// allows token to be separated by ','
	const char *getD3Token(); // (q3 CommaParse equivalent)

	inline float getFloat() {
		if(skipToNextToken()) {
			lastRawTokenStart = 0;
			lastToken.clear();
			return 0.0f;
		}
		const char *cur = p;
		if(*cur == '"') {
			cur++;
			const char *tokStart = cur;
			const char *afterNum = cur;
			float val = TextParse_ParseFloatCString(cur, &afterNum);
			cur = afterNum;
			while(*cur && *cur != '"') {
				cur++;
			}
			lastRawTokenStart = tokStart;
			lastRawTokenEnd = cur;
			if(*cur == '"') {
				cur++;
			}
			p = cur;
			return val;
		}
		const char *tokStart = cur;
		const char *afterNum = cur;
		float val = TextParse_ParseFloatCString(cur, &afterNum);
		cur = afterNum;
		if(*cur != ' ') {
			while(*cur != 0 && !TextParse_IsWS(*cur)) {
				cur++;
			}
		}
		lastRawTokenStart = tokStart;
		lastRawTokenEnd = cur;
		p = cur;
		return val;
	}

	inline int getInteger() {
		if(skipToNextToken()) {
			lastRawTokenStart = 0;
			lastToken.clear();
			return 0;
		}
		const char *cur = p;
		if(*cur == '"') {
			cur++;
			const char *tokStart = cur;
			const char *afterNum = cur;
			int val = TextParse_ParseIntCString(cur, &afterNum);
			cur = afterNum;
			while(*cur && *cur != '"') {
				cur++;
			}
			lastRawTokenStart = tokStart;
			lastRawTokenEnd = cur;
			if(*cur == '"') {
				cur++;
			}
			p = cur;
			return val;
		}
		const char *tokStart = cur;
		const char *afterNum = cur;
		int val = TextParse_ParseIntCString(cur, &afterNum);
		cur = afterNum;
		if(*cur != ' ') {
			while(*cur != 0 && !TextParse_IsWS(*cur)) {
				cur++;
			}
		}
		lastRawTokenStart = tokStart;
		lastRawTokenEnd = cur;
		p = cur;
		return val;
	}

	// eg "0 0 0 128"
	inline bool getFloatMat(float *out, u32 dims) {
		for(u32 i = 0; i < dims; i++) {
			out[i] = getFloat();
		}
		return false; // OK
	}
	// eg "( 0 0 1 128 )"
	inline bool getFloatMat_braced(float *out, u32 dims) {
		if(atWord("(") == false)
			return true; // error
		for(u32 i = 0; i < dims; i++) {
			out[i] = getFloat();
		}
		if(atWord(")") == false)
			return true; // error
		return false; // OK
	}
	inline bool getFloatMat2D_braced(int y, int x, float *m) {
		if(atWord("(") == false)
			return true; // error
		for(u32 i = 0; i < (u32)y; i++) {
			if(getFloatMat_braced(m + i * x, x)) {
				return true;
			}
		}
		if(atWord(")") == false)
			return true; // error
		return false; // OK
	}
	// numbers might be separated by ','
	inline bool getFloatMatD3(float *out, u32 dims) {
		for(u32 i = 0; i < dims; i++) {
			out[i] = getD3Float();
		}
		return false;
	}
	// eg "( 0, 0, 1, 128 )"
	inline bool getFloatMatD3_braced(float *out, u32 dims) {
		if(atWord_dontNeedWS("(") == false)
			return true; // error
		for(u32 i = 0; i < dims; i++) {
			out[i] = getD3Float();
		}
		if(atWord_dontNeedWS(")") == false)
			return true; // error
		// skip optional ','
		if(atWord_dontNeedWS(",")) {

		}
		return false; // OK
	}

	inline bool atChar(char ch) {
		if(skipToNextToken()) {
			return false;
		}
		if(*p == ch) {
			p++;
			return true;
		}
		return false;
	}

	inline bool atWord(const char *word) {
		if(skipToNextToken()) {
			return false;
		}
		const char *cur = p;
		if(*cur == '"') {
			const char *s = cur + 1;
			u32 i = 0;
			while(word[i]) {
				char cs = s[i];
				char cw = word[i];
				if(cs != cw && TextParse_AsciiLower(cs) != TextParse_AsciiLower(cw)) {
					return false;
				}
				i++;
			}
			if(s[i] == '"') {
				p = s + i + 1;
				return true;
			}
			return false;
		}
		char c0 = cur[0];
		char w0 = word[0];
		if(c0 != w0 && TextParse_AsciiLower(c0) != TextParse_AsciiLower(w0)) {
			return false;
		}
		if(w0 == 0) {
			return false;
		}
		u32 i = 1;
		while(word[i]) {
			char cs = cur[i];
			char cw = word[i];
			if(cs != cw && TextParse_AsciiLower(cs) != TextParse_AsciiLower(cw)) {
				return false;
			}
			i++;
		}
		if(cur[i] == 0 || TextParse_IsWS(cur[i])) {
			p = cur + i;
			return true;
		}
		return false;
	}

	inline bool atWord_dontNeedWS(const char *word) {
		if(skipToNextToken()) {
			return false;
		}
		const char *cur = p;
		char w0 = word[0];
		if(w0 == 0) {
			return true;
		}
		char c0 = cur[0];
		if(c0 != w0 && TextParse_AsciiLower(c0) != TextParse_AsciiLower(w0)) {
			return false;
		}
		u32 i = 1;
		while(word[i]) {
			char cs = cur[i];
			char cw = word[i];
			if(cs != cw && TextParse_AsciiLower(cs) != TextParse_AsciiLower(cw)) {
				return false;
			}
			i++;
		}
		p = cur + i;
		return true;
	}

	inline int getD3Integer() {
		if(skipToNextToken()) {
			lastRawTokenStart = 0;
			lastToken.clear();
			return 0;
		}
		if(*p == ',') {
			p++;
			if(skipToNextToken()) {
				lastRawTokenStart = 0;
				lastToken.clear();
				return 0;
			}
		}
		const char *cur = p;
		if(*cur == '"') {
			cur++;
			const char *tokStart = cur;
			const char *afterNum = cur;
			int val = TextParse_ParseIntCString(cur, &afterNum);
			cur = afterNum;
			while(*cur && *cur != '"') {
				cur++;
			}
			lastRawTokenStart = tokStart;
			lastRawTokenEnd = cur;
			if(*cur == '"') {
				cur++;
			}
			if(*cur == ',') {
				cur++;
			}
			p = cur;
			return val;
		}
		const char *tokStart = cur;
		const char *afterNum = cur;
		int val = TextParse_ParseIntCString(cur, &afterNum);
		cur = afterNum;
		while(*cur != 0 && !TextParse_IsWS(*cur) && *cur != ',' && !(cur > tokStart && (*cur == '}' || *cur == ')'))) {
			cur++;
		}
		lastRawTokenStart = tokStart;
		lastRawTokenEnd = cur;
		if(*cur == ',') {
			cur++;
		}
		p = cur;
		return val;
	}

	inline float getD3Float() {
		if(skipToNextToken()) {
			lastRawTokenStart = 0;
			lastToken.clear();
			return 0.0f;
		}
		if(*p == ',') {
			p++;
			if(skipToNextToken()) {
				lastRawTokenStart = 0;
				lastToken.clear();
				return 0.0f;
			}
		}
		const char *cur = p;
		if(*cur == '"') {
			cur++;
			const char *tokStart = cur;
			const char *afterNum = cur;
			float val = TextParse_ParseFloatCString(cur, &afterNum);
			cur = afterNum;
			while(*cur && *cur != '"') {
				cur++;
			}
			lastRawTokenStart = tokStart;
			lastRawTokenEnd = cur;
			if(*cur == '"') {
				cur++;
			}
			if(*cur == ',') {
				cur++;
			}
			p = cur;
			return val;
		}
		const char *tokStart = cur;
		const char *afterNum = cur;
		float val = TextParse_ParseFloatCString(cur, &afterNum);
		cur = afterNum;
		while(*cur != 0 && !TextParse_IsWS(*cur) && *cur != ',' && !(cur > tokStart && (*cur == '}' || *cur == ')'))) {
			cur++;
		}
		lastRawTokenStart = tokStart;
		lastRawTokenEnd = cur;
		if(*cur == ',') {
			cur++;
		}
		p = cur;
		return val;
	}

	const char *getNextWordInLine() {
		const char *cur = p;
		while(1) {
			if(*cur == '\n' || *cur == 0) {
				p = cur;
				return 0;
			} else if(cur[0] == '/' && cur[1] == '/') {
				p = cur;
				return 0;
			} else if(cur[0] == '/' && cur[1] == '*') {
				cur += 2;
				while(!(cur[0] == '*' && cur[1] == '/')) {
					if(*cur == 0) {
						p = cur;
						return 0;
					}
					cur++;
				}
				cur += 2;
			} else if(!TextParse_IsWS(*cur)) {
				break;
			} else {
				cur++;
			}
		}
		p = cur;
		getToken();
		return lastToken;
	}
	void skipLine();
	void skipBytes(u32 numBytes) {
		p += numBytes;
	}
	void readBytes(void *out, u32 numBytes) {
		memcpy(out,p,numBytes);
		p += numBytes;
	}

	const char *getDebugFileName() const {
		return debugFileName;
	}
	u32 getCurrentLineNumber() const;

	inline bool atEOF() const {
		const char *tmp = p;
		if(tmp == 0)
			return true;
		if((unsigned char)*tmp > ' ' && *tmp != '/')
			return false;
		while(*tmp) {
			if(tmp[0] == '/') {
				if(tmp[1] == '/') {
					tmp += 2;
					while(*tmp != '\n') {
						if(*tmp == 0) {
							return true;
						}
						tmp++;
					}
					tmp++;
					continue;
				} else if(tmp[1] == '*') {
					tmp += 2;
					while(1) {
						if(*tmp == 0) {
							return true;
						} else if(tmp[0] == '*' && tmp[1] == '/') {
							tmp += 2;
							break;
						}
						tmp++;
					}
					continue;
				}
			}
			if(!TextParse_IsWS(*tmp)) {
				return false;
			}
			tmp++;
		}
		return true;
	}
	inline bool isAtEOL() const {
		const char *tmp = p;
		while(*tmp) {
			if(*tmp == '\n') {
				return true;
			}
			if(!TextParse_IsWS(*tmp)) {
				if(tmp[0] == '/' && tmp[1] == '/')
					return true;
				return false;
			}
			tmp++;
		}
		return false;
	}
	bool skipCurlyBracedBlock(bool needFirstBrace = true) {
		skipToNextToken();
		const char *cur = p;
		if(cur == 0 || *cur == 0)
			return true;
		if(needFirstBrace) {
			if(*cur != '{') {
				return true;
			}
			cur++;
		}
		int level = 1;
		while(1) {
			// All ASCII bytes 0x01..0x7A ('z' == 122) are strictly below '{' (123) and '}' (125) and non-NUL!
			while((unsigned char)(*cur - 1) < (unsigned char)('{' - 1)) {
				cur++;
			}
			char c = *cur;
			if(c == 0) {
				p = cur;
				return true;
			}
			cur++;
			if(c == '{') {
				level++;
			} else if(c == '}') {
				level--;
				if(level == 0) {
					p = cur;
					return false;
				}
			}
		}
	}
	bool getBracedBlock() {
		lastRawTokenStart = 0;
		skipToNextToken();
		if(*p != '(') {
			return true; // error
		}
		const char *start = p;
		p++;
		int level = 1;
		lastToken.clear();
		while(level) {
			if(*p == '(') {
				level++;
			} else if(*p == ')') {
				level--;
			} else if(*p == 0) {
				g_core->RedWarning("parser_c::getBracedBlock: unexpected end of file\n");
				return true; // error
			} else if(p[0] == '/') {
				if(p[1] == '*') {
					lastToken.append(start, p);
					p += 2;
					while(1) {
						if(*p == 0) {
							g_core->RedWarning("parser_c::getBracedBlock: unexpected end of file found in multiline comment\n");
							return true; // error
						} else if(p[0] == '*' && p[1] == '/') {
							p += 2;
							break;
						}
						p++;
					}
					start = p;
					continue;
				} else if(p[1] == '/') {
					lastToken.append(start, p);
					p += 2;
					while(*p != '\n') {
						if(*p == 0) {
							g_core->RedWarning("parser_c::getBracedBlock: unexpected end of file found in comment\n");
							return true; // error
						}
						p++;
					}
					start = p;
					continue;
				}
			}
			p++;
		}
		if(start != p) {
			lastToken.append(start, p);
		}
		return false; // OK
	}
	const char *getCurDataPtr() const {
		return p;
	}
	void setCurDataPtr(const char *newP) {
		if(newP < lineCountPtr) {
			lineCountPtr = base;
			cachedLineNum = 0;
		}
		p = newP;
	}
};

#endif // __SHARED_PARSER_H__
