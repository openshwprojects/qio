/*
============================================================================
Copyright (C) 2026 V.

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
// mohScriptParser.cpp - lexer, parser and bytecode compiler for MoHAA .scr files.
// The token rules follow the Morpheus lexer (see OpenMoHAA code/parser/lex_source.txt):
// words run until a delimiter ({}()[],:; whitespace), so "models/a.tik" and "file.scr" are
// single identifiers, and "local.x" / "$name.field" are split into fields only after
// listener keywords, '$', ')' and ']'.
#include "mohScriptLocal.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>

enum mohTok_e {
	TK_EOF,
	TK_EOL,
	TK_IDENT,
	TK_STRING,
	TK_INT,
	TK_FLOAT,
	TK_LISTENER,
	TK_DOLLAR,
	TK_PERIOD,
	TK_SIZE,
	TK_LPAREN,
	TK_RPAREN,
	TK_LBRACKET,
	TK_RBRACKET,
	TK_LBRACE,
	TK_RBRACE,
	TK_COLON,
	TK_DOUBLE_COLON,
	TK_SEMICOLON,
	TK_COMMA,
	TK_TERNARY,
	TK_ASSIGN,
	TK_PLUS_EQ,
	TK_MINUS_EQ,
	TK_MUL_EQ,
	TK_DIV_EQ,
	TK_MOD_EQ,
	TK_AND_EQ,
	TK_XOR_EQ,
	TK_OR_EQ,
	TK_SHL_EQ,
	TK_SHR_EQ,
	TK_EQ,
	TK_NE,
	TK_LT,
	TK_GT,
	TK_LE,
	TK_GE,
	TK_OROR,
	TK_ANDAND,
	TK_BITOR,
	TK_BITXOR,
	TK_BITAND,
	TK_PLUS,
	TK_MINUS,
	TK_NEG,
	TK_INC,
	TK_DEC,
	TK_MUL,
	TK_DIV,
	TK_MOD,
	TK_SHL,
	TK_SHR,
	TK_NOT,
	TK_COMPL,
	TK_IF,
	TK_ELSE,
	TK_WHILE,
	TK_FOR,
	TK_DO,
	TK_SWITCH,
	TK_CASE,
	TK_BREAK,
	TK_CONTINUE,
	TK_TRY,
	TK_CATCH,
	TK_NULL,
	TK_NIL,
	TK_MAKEARRAY,
	TK_ENDARRAY
};

struct mohToken_s {
	mohTok_e type;
	std::string text;
	int ival;
	float fval;
	int line;
};

static void MOH_AppendFormat(std::string &out, const char *fmt, ...) {
	char buf[1024];
	va_list argptr;
	va_start(argptr, fmt);
	_vsnprintf(buf, sizeof(buf) - 1, fmt, argptr);
	va_end(argptr);
	buf[sizeof(buf) - 1] = 0;
	out.append(buf);
}

static bool MOH_IsDigitChar(char c) {
	return c >= '0' && c <= '9';
}
static bool MOH_IsAlnumChar(char c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || MOH_IsDigitChar(c) || c == '_';
}
// characters that end a word
static bool MOH_IsWordChar(char c) {
	switch(c) {
	case 0:
	case '{':
	case '}':
	case '(':
	case ')':
	case '[':
	case ']':
	case '\r':
	case '\n':
	case ',':
	case ':':
	case ';':
	case ' ':
	case '\t':
		return false;
	}
	return true;
}
static bool MOH_IsVarNameChar(char c) {
	return MOH_IsAlnumChar(c) || c == '"' || c == '$' || c == '\\';
}
static bool MOH_IsNonNumericChar(char c) {
	unsigned char u = (unsigned char)c;
	return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || u == '_' || u == '"' || u == '\''
		|| u == '?' || u == '@' || u == '#' || u == '`' || u >= 0x80;
}
static bool MOH_IsSpaceChar(char c) {
	return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}
// lexer {vardigit}: [0-9]*[^0-9[:space:]]
static bool MOH_VarDigitFollows(const char *p) {
	while(MOH_IsDigitChar(*p))
		p++;
	if(*p == 0)
		return false;
	return MOH_IsSpaceChar(*p) == false;
}

struct mohKeyword_s {
	const char *word;
	mohTok_e tok;
	int listener;
};
static const mohKeyword_s moh_keywords[] = {
	{ "if", TK_IF, -1 },
	{ "else", TK_ELSE, -1 },
	{ "while", TK_WHILE, -1 },
	{ "for", TK_FOR, -1 },
	{ "do", TK_DO, -1 },
	{ "game", TK_LISTENER, ML_GAME },
	{ "group", TK_LISTENER, ML_GROUP },
	{ "level", TK_LISTENER, ML_LEVEL },
	{ "local", TK_LISTENER, ML_LOCAL },
	{ "parm", TK_LISTENER, ML_PARM },
	{ "owner", TK_LISTENER, ML_OWNER },
	{ "self", TK_LISTENER, ML_SELF },
	{ "ifequal", TK_EQ, -1 },
	{ "ifstrequal", TK_EQ, -1 },
	{ "ifnotequal", TK_NE, -1 },
	{ "ifstrnotequal", TK_NE, -1 },
	{ "ifless", TK_LT, -1 },
	{ "ifgreater", TK_GT, -1 },
	{ "iflessequal", TK_LE, -1 },
	{ "ifgreaterequal", TK_GE, -1 },
	{ "NULL", TK_NULL, -1 },
	{ "NIL", TK_NIL, -1 },
	{ "try", TK_TRY, -1 },
	{ "catch", TK_CATCH, -1 },
	{ "switch", TK_SWITCH, -1 },
	{ "case", TK_CASE, -1 },
	{ "break", TK_BREAK, -1 },
	{ "continue", TK_CONTINUE, -1 },
	{ "makearray", TK_MAKEARRAY, -1 },
	{ "makeArray", TK_MAKEARRAY, -1 },
	{ "endarray", TK_ENDARRAY, -1 },
	{ "endArray", TK_ENDARRAY, -1 },
	{ 0, TK_EOF, -1 }
};

struct mohOperator_s {
	const char *text;
	mohTok_e tok;
};
// longest first
static const mohOperator_s moh_operators[] = {
	{ "<<=", TK_SHL_EQ },
	{ ">>=", TK_SHR_EQ },
	{ "::", TK_DOUBLE_COLON },
	{ "==", TK_EQ },
	{ "||", TK_OROR },
	{ "&&", TK_ANDAND },
	{ "!=", TK_NE },
	{ "<=", TK_LE },
	{ ">=", TK_GE },
	{ "+=", TK_PLUS_EQ },
	{ "++", TK_INC },
	{ "-=", TK_MINUS_EQ },
	{ "--", TK_DEC },
	{ "*=", TK_MUL_EQ },
	{ "/=", TK_DIV_EQ },
	{ "%=", TK_MOD_EQ },
	{ "<<", TK_SHL },
	{ ">>", TK_SHR },
	{ "&=", TK_AND_EQ },
	{ "^=", TK_XOR_EQ },
	{ "|=", TK_OR_EQ },
	{ "?", TK_TERNARY },
	{ "{", TK_LBRACE },
	{ "}", TK_RBRACE },
	{ "(", TK_LPAREN },
	{ ")", TK_RPAREN },
	{ "[", TK_LBRACKET },
	{ "]", TK_RBRACKET },
	{ "=", TK_ASSIGN },
	{ ":", TK_COLON },
	{ ";", TK_SEMICOLON },
	{ "|", TK_BITOR },
	{ "^", TK_BITXOR },
	{ "&", TK_BITAND },
	{ "<", TK_LT },
	{ ">", TK_GT },
	{ "+", TK_PLUS },
	{ "-", TK_MINUS },
	{ "*", TK_MUL },
	{ "/", TK_DIV },
	{ "%", TK_MOD },
	{ "!", TK_NOT },
	{ "~", TK_COMPL },
	{ ".", TK_PERIOD },
	{ ",", TK_COMMA },
	{ 0, TK_EOF }
};

class mohLexer_c {
	const char *p;
	int line;
	bool bVarMode;
	bool bCheckVar;
	std::vector<mohToken_s> &out;
	std::string &warnings;

	mohTok_e prevType() const {
		if(out.size() == 0)
			return TK_EOL;
		return out[out.size() - 1].type;
	}
	void add(mohTok_e type, const std::string &text = std::string(), int ival = 0, float fval = 0.f) {
		mohToken_s t;
		t.type = type;
		t.text = text;
		t.ival = ival;
		t.fval = fval;
		t.line = line;
		out.push_back(t);
	}
	// reads "..." at p, handling escapes; p points past the closing quote
	std::string readString() {
		std::string s;
		p++; // opening quote
		while(*p && *p != '"' && *p != '\r' && *p != '\n') {
			if(*p == '\\' && p[1] && p[1] != '\r' && p[1] != '\n') {
				char c = p[1];
				if(c == 'n')
					s += '\n';
				else if(c == 't')
					s += '\t';
				else
					s += c;
				p += 2;
				continue;
			}
			s += *p;
			p++;
		}
		if(*p == '"') {
			p++;
		} else {
			MOH_AppendFormat(warnings, "line %i: unterminated string\n", line);
		}
		return s;
	}
	// rest of a word (lexer IDENTIFIER state)
	void readWordRest(std::string &s) {
		while(MOH_IsWordChar(*p)) {
			s += *p;
			p++;
		}
	}
public:
	mohLexer_c(const char *text, std::vector<mohToken_s> &o, std::string &w) : out(o), warnings(w) {
		p = text;
		line = 1;
		bVarMode = false;
		bCheckVar = false;
	}
	void lex() {
		while(1) {
			if(bCheckVar) {
				// after ')' and ']': ".field" continues the expression
				bCheckVar = false;
				const char *q = p;
				while(*q == ' ' || *q == '\t')
					q++;
				if(*q == '.' && MOH_VarDigitFollows(q + 1))
					bVarMode = true;
			}
			if(bVarMode) {
				const char *q = p;
				while(*q == ' ' || *q == '\t')
					q++;
				if(*q == '.' && MOH_VarDigitFollows(q + 1)) {
					p = q + 1;
					add(TK_PERIOD);
					continue;
				}
				if(*p == '"') {
					std::string s = readString();
					add(TK_STRING, s);
					bVarMode = false;
					continue;
				}
				if(MOH_IsVarNameChar(*p)) {
					std::string s;
					while(MOH_IsVarNameChar(*p)) {
						s += *p;
						p++;
					}
					if(s == "size") {
						add(TK_SIZE, s);
						bVarMode = false;
					} else {
						add(TK_IDENT, s);
					}
					continue;
				}
				bVarMode = false;
			}
			char c = *p;
			if(c == 0)
				break;
			if(c == ' ' || c == '\t') {
				// whitespace followed by '-' is unary minus unless another whitespace follows
				if(p[1] == '-') {
					if(p[2] == '=') {
						add(TK_MINUS_EQ);
						p += 3;
					} else if(p[2] == '-') {
						add(TK_DEC);
						p += 3;
					} else if(p[2] == ' ' || p[2] == '\t') {
						add(TK_MINUS);
						p += 3;
					} else {
						add(TK_NEG);
						p += 2;
					}
					continue;
				}
				p++;
				continue;
			}
			if(c == '\\' && (p[1] == '\r' || p[1] == '\n')) {
				// line continuation
				p++;
				while(*p == '\r' || *p == '\n') {
					if(*p == '\n')
						line++;
					p++;
				}
				continue;
			}
			if(c == '\r' || c == '\n') {
				while(*p == '\r' || *p == '\n') {
					if(*p == '\n')
						line++;
					p++;
				}
				if(prevType() != TK_EOL)
					add(TK_EOL);
				continue;
			}
			if(c == '/' && p[1] == '*') {
				p += 2;
				while(*p && !(p[0] == '*' && p[1] == '/')) {
					if(*p == '\n')
						line++;
					p++;
				}
				if(*p == 0) {
					MOH_AppendFormat(warnings, "line %i: unexpected end of file in comment\n", line);
					break;
				}
				p += 2;
				continue;
			}
			if(c == '/' && p[1] == '/') {
				while(*p && *p != '\n' && *p != '\r')
					p++;
				continue;
			}
			if(c == '"') {
				std::string s = readString();
				add(TK_STRING, s);
				continue;
			}
			if(c == '$') {
				while(*p == '$')
					p++;
				add(TK_DOLLAR);
				bVarMode = true;
				continue;
			}
			if(MOH_IsDigitChar(c) || c == '.') {
				// longest match between: "." / [0-9]+ / [0-9.]+{nonnumeric}... / [0-9.]+ / [a-zA-Z0-9_]+...
				int intLen = 0;
				while(MOH_IsDigitChar(p[intLen]))
					intLen++;
				int numLen = 0;
				while(MOH_IsDigitChar(p[numLen]) || p[numLen] == '.')
					numLen++;
				int idLen = MOH_IsNonNumericChar(p[numLen]) ? numLen + 1 : 0;
				int alLen = 0;
				while(MOH_IsAlnumChar(p[alLen]))
					alLen++;
				int periodLen = (c == '.') ? 1 : 0;
				int best = periodLen;
				if(intLen > best)
					best = intLen;
				if(idLen > best)
					best = idLen;
				if(numLen > best)
					best = numLen;
				if(alLen > best)
					best = alLen;
				if(periodLen == best) {
					add(TK_PERIOD);
					p++;
				} else if(intLen == best) {
					std::string s(p, intLen);
					p += intLen;
					add(TK_INT, s, atoi(s.c_str()), (float)atof(s.c_str()));
				} else if(idLen == best || alLen == best) {
					std::string s(p, best);
					p += best;
					readWordRest(s);
					add(TK_IDENT, s);
				} else {
					std::string s(p, numLen);
					p += numLen;
					add(TK_FLOAT, s, 0, (float)atof(s.c_str()));
				}
				continue;
			}
			if(MOH_IsAlnumChar(c)) {
				int alLen = 0;
				while(MOH_IsAlnumChar(p[alLen]))
					alLen++;
				std::string w(p, alLen);
				if(w == "end") {
					p += alLen;
					add(TK_IDENT, w);
					continue;
				}
				const mohKeyword_s *kw = 0;
				for(const mohKeyword_s *k = moh_keywords; k->word; k++) {
					if(w == k->word) {
						kw = k;
						break;
					}
				}
				if(kw) {
					p += alLen;
					add(kw->tok, w, kw->listener);
					if(kw->tok == TK_LISTENER)
						bVarMode = true;
					continue;
				}
				p += alLen;
				readWordRest(w);
				add(TK_IDENT, w);
				continue;
			}
			// "-" followed by whitespace
			if(c == '-' && (p[1] == ' ' || p[1] == '\t')) {
				add(TK_MINUS);
				p += 2;
				continue;
			}
			const mohOperator_s *op = 0;
			for(const mohOperator_s *o = moh_operators; o->text; o++) {
				size_t l = strlen(o->text);
				if(!strncmp(p, o->text, l)) {
					op = o;
					break;
				}
			}
			if(op) {
				p += strlen(op->text);
				add(op->tok, op->text);
				if(op->tok == TK_RPAREN || op->tok == TK_RBRACKET)
					bCheckVar = true;
				continue;
			}
			if(MOH_IsWordChar(c)) {
				std::string s;
				readWordRest(s);
				add(TK_IDENT, s);
				continue;
			}
			// unknown control character
			p++;
		}
		if(prevType() != TK_EOL)
			add(TK_EOL);
		add(TK_EOF);
	}
};

//
// syntax tree
//
enum mohNodeType_e {
	MN_NOP,
	MN_LIST,
	MN_LABEL, // str, kids = parameters
	MN_CASE, // kids[0] = value
	MN_IF, // cond, then, [else]
	MN_WHILE, // cond, body, [increment]
	MN_DO, // body, cond
	MN_SWITCH, // value, body
	MN_BREAK,
	MN_CONTINUE,
	MN_CMD, // str, kids = args
	MN_METHOD, // str, kids[0] = object, kids[1..] = args
	MN_ASSIGN, // lvalue, value
	MN_STRING,
	MN_INT,
	MN_FLOAT,
	MN_NIL,
	MN_NULL,
	MN_LISTENER, // ival
	MN_TARGETNAME, // kids[0] = name
	MN_FIELD, // str, kids[0] = object
	MN_SIZE,
	MN_INDEX, // object, index
	MN_VECTOR,
	MN_BINOP, // ival = mohBinOp_e
	MN_AND,
	MN_OR,
	MN_NOT,
	MN_NEG,
	MN_COMPL,
	MN_TERNARY,
	MN_CMD_EXPR,
	MN_METHOD_EXPR,
	MN_CONSTARRAY,
	MN_MAKEARRAY // kids = rows (MN_LIST)
};

struct mohNode_s {
	mohNodeType_e type;
	int line;
	int ival;
	float fval;
	std::string str;
	std::vector<mohNode_s*> kids;
};

class mohParser_c {
	std::vector<mohToken_s> &toks;
	size_t pos;
	int parenDepth;
	std::string &warnings;
	std::vector<mohNode_s*> allNodes;
	bool bStatementError;

	void skipParenEOL() {
		if(parenDepth > 0) {
			while(toks[pos].type == TK_EOL)
				pos++;
		}
	}
	const mohToken_s &peek() {
		skipParenEOL();
		return toks[pos];
	}
	mohTok_e peekType() {
		return peek().type;
	}
	void advance() {
		skipParenEOL();
		if(toks[pos].type != TK_EOF)
			pos++;
	}
	void skipEOLs() {
		while(toks[pos].type == TK_EOL)
			pos++;
	}
	void error(const char *msg) {
		if(bStatementError)
			return;
		bStatementError = true;
		const mohToken_s &t = toks[pos];
		MOH_AppendFormat(warnings, "line %i: %s (near '%s')\n", t.line, msg, t.text.c_str());
	}
	bool expect(mohTok_e t, const char *what) {
		if(peekType() != t) {
			std::string msg = "expected ";
			msg += what;
			error(msg.c_str());
			return false;
		}
		advance();
		return true;
	}
	mohNode_s *newNode(mohNodeType_e type) {
		mohNode_s *n = new mohNode_s;
		n->type = type;
		n->line = toks[pos].line;
		n->ival = 0;
		n->fval = 0.f;
		allNodes.push_back(n);
		return n;
	}
	static bool canStartPrimExpr(mohTok_e t) {
		switch(t) {
		case TK_IDENT:
		case TK_STRING:
		case TK_INT:
		case TK_FLOAT:
		case TK_LISTENER:
		case TK_DOLLAR:
		case TK_LPAREN:
		case TK_NULL:
		case TK_NIL:
		case TK_NEG:
		case TK_NOT:
		case TK_COMPL:
			return true;
		default:
			return false;
		}
	}
	static int binaryPrecedence(mohTok_e t, int &op) {
		switch(t) {
		case TK_OROR:
			op = -1;
			return 1;
		case TK_ANDAND:
			op = -2;
			return 2;
		case TK_BITOR:
			op = MBO_BITOR;
			return 3;
		case TK_BITXOR:
			op = MBO_BITXOR;
			return 4;
		case TK_BITAND:
			op = MBO_BITAND;
			return 5;
		case TK_EQ:
			op = MBO_EQ;
			return 6;
		case TK_NE:
			op = MBO_NE;
			return 6;
		case TK_LT:
			op = MBO_LT;
			return 7;
		case TK_GT:
			op = MBO_GT;
			return 7;
		case TK_LE:
			op = MBO_LE;
			return 7;
		case TK_GE:
			op = MBO_GE;
			return 7;
		case TK_SHL:
			op = MBO_SHL;
			return 8;
		case TK_SHR:
			op = MBO_SHR;
			return 8;
		case TK_PLUS:
			op = MBO_PLUS;
			return 9;
		case TK_MINUS:
			op = MBO_MINUS;
			return 9;
		case TK_MUL:
			op = MBO_MUL;
			return 10;
		case TK_DIV:
			op = MBO_DIV;
			return 10;
		case TK_MOD:
			op = MBO_MOD;
			return 10;
		default:
			return -1;
		}
	}
	bool parseParamList(std::vector<mohNode_s*> &out) {
		while(canStartPrimExpr(peekType())) {
			mohNode_s *e = parsePrimExpr();
			if(e == 0)
				return false;
			out.push_back(e);
		}
		return true;
	}
	mohNode_s *makeString(const std::string &s) {
		mohNode_s *n = newNode(MN_STRING);
		n->str = s;
		return n;
	}
	// first :: second :: ...
	mohNode_s *parseConstArrayRest(mohNode_s *first) {
		mohNode_s *n = newNode(MN_CONSTARRAY);
		n->kids.push_back(first);
		while(peekType() == TK_DOUBLE_COLON) {
			advance();
			if(peekType() == TK_IDENT) {
				n->kids.push_back(makeString(peek().text));
				advance();
			} else {
				mohNode_s *e = parseNonIdentPrimExpr();
				if(e == 0)
					return 0;
				n->kids.push_back(e);
			}
		}
		return n;
	}
	// event parameter / condition: nonident_prim_expr, identifier (string), const array
	mohNode_s *parsePrimExpr() {
		mohNode_s *n;
		if(peekType() == TK_IDENT) {
			n = makeString(peek().text);
			advance();
		} else {
			n = parseNonIdentPrimExpr();
			if(n == 0)
				return 0;
		}
		if(peekType() == TK_DOUBLE_COLON)
			return parseConstArrayRest(n);
		return n;
	}
	mohNode_s *parseNonIdentBase() {
		const mohToken_s &t = peek();
		mohNode_s *n;
		switch(t.type) {
		case TK_DOLLAR:
			{
				advance();
				const mohToken_s &t2 = peek();
				n = newNode(MN_TARGETNAME);
				if(t2.type == TK_IDENT || t2.type == TK_STRING) {
					n->kids.push_back(makeString(t2.text));
					advance();
				} else if(t2.type == TK_LPAREN) {
					advance();
					parenDepth++;
					mohNode_s *e = parseExpr();
					parenDepth--;
					if(e == 0 || !expect(TK_RPAREN, "')'"))
						return 0;
					n->kids.push_back(e);
				} else {
					error("expected targetname after '$'");
					return 0;
				}
				return n;
			}
		case TK_STRING:
			n = makeString(t.text);
			advance();
			return n;
		case TK_INT:
			n = newNode(MN_INT);
			n->ival = t.ival;
			advance();
			return n;
		case TK_FLOAT:
			n = newNode(MN_FLOAT);
			n->fval = t.fval;
			advance();
			return n;
		case TK_LISTENER:
			n = newNode(MN_LISTENER);
			n->ival = t.ival;
			advance();
			return n;
		case TK_NULL:
			n = newNode(MN_NULL);
			advance();
			return n;
		case TK_NIL:
			n = newNode(MN_NIL);
			advance();
			return n;
		case TK_LPAREN:
			{
				advance();
				parenDepth++;
				mohNode_s *e1 = parseExpr(false);
				if(e1 == 0) {
					parenDepth--;
					return 0;
				}
				if(peekType() == TK_RPAREN) {
					parenDepth--;
					advance();
					return e1;
				}
				mohNode_s *e2 = parseExpr(false);
				if(e2 == 0) {
					parenDepth--;
					return 0;
				}
				if(peekType() == TK_RPAREN && e2->type == MN_NEG) {
					// "(a -1)" - binary minus written without the second space
					parenDepth--;
					advance();
					n = newNode(MN_BINOP);
					n->ival = MBO_MINUS;
					n->kids.push_back(e1);
					n->kids.push_back(e2->kids[0]);
					return n;
				}
				mohNode_s *e3 = parseExpr(false);
				parenDepth--;
				if(e3 == 0 || !expect(TK_RPAREN, "')' after vector"))
					return 0;
				n = newNode(MN_VECTOR);
				n->kids.push_back(e1);
				n->kids.push_back(e2);
				n->kids.push_back(e3);
				return n;
			}
		default:
			error("expected expression");
			return 0;
		}
	}
	mohNode_s *parseNonIdentPrimExpr() {
		mohTok_e t = peekType();
		if(t == TK_NEG || t == TK_NOT || t == TK_COMPL) {
			advance();
			mohNode_s *e = parseNonIdentPrimExpr();
			if(e == 0)
				return 0;
			mohNode_s *n = newNode(t == TK_NEG ? MN_NEG : (t == TK_NOT ? MN_NOT : MN_COMPL));
			n->kids.push_back(e);
			return n;
		}
		mohNode_s *base = parseNonIdentBase();
		if(base == 0)
			return 0;
		while(1) {
			t = peekType();
			if(t == TK_PERIOD) {
				advance();
				const mohToken_s &f = peek();
				if(f.type == TK_IDENT || f.type == TK_STRING) {
					mohNode_s *n = newNode(MN_FIELD);
					n->str = f.text;
					n->kids.push_back(base);
					advance();
					base = n;
				} else if(f.type == TK_SIZE) {
					mohNode_s *n = newNode(MN_SIZE);
					n->kids.push_back(base);
					advance();
					base = n;
				} else {
					error("expected field name after '.'");
					return 0;
				}
			} else if(t == TK_LBRACKET) {
				advance();
				parenDepth++;
				mohNode_s *idx = parseExpr();
				parenDepth--;
				if(idx == 0 || !expect(TK_RBRACKET, "']'"))
					return 0;
				mohNode_s *n = newNode(MN_INDEX);
				n->kids.push_back(base);
				n->kids.push_back(idx);
				base = n;
			} else {
				break;
			}
		}
		return base;
	}
	mohNode_s *parseMakeArray() {
		advance(); // makearray
		mohNode_s *n = newNode(MN_MAKEARRAY);
		int savedParenDepth = parenDepth;
		parenDepth = 0; // rows end with EOL
		while(1) {
			skipEOLs();
			mohTok_e t = peekType();
			if(t == TK_ENDARRAY) {
				advance();
				break;
			}
			if(t == TK_EOF) {
				error("missing endarray");
				parenDepth = savedParenDepth;
				return 0;
			}
			mohNode_s *row = newNode(MN_LIST);
			if(!parseParamList(row->kids) || row->kids.size() == 0) {
				error("bad makearray row");
				parenDepth = savedParenDepth;
				return 0;
			}
			n->kids.push_back(row);
		}
		parenDepth = savedParenDepth;
		return n;
	}
	// operand of a binary expression
	mohNode_s *parseUnaryExpr() {
		const mohToken_s &t = peek();
		if(t.type == TK_IDENT) {
			std::string name = t.text;
			advance();
			if(peekType() == TK_DOUBLE_COLON)
				return parseConstArrayRest(makeString(name));
			if(canStartPrimExpr(peekType())) {
				mohNode_s *n = newNode(MN_CMD_EXPR);
				n->str = name;
				if(!parseParamList(n->kids))
					return 0;
				return n;
			}
			return makeString(name);
		}
		if(t.type == TK_MAKEARRAY)
			return parseMakeArray();
		if(t.type == TK_NEG || t.type == TK_MINUS || t.type == TK_NOT || t.type == TK_COMPL) {
			mohTok_e tt = t.type;
			advance();
			mohNode_s *e = parseUnaryExpr();
			if(e == 0)
				return 0;
			mohNode_s *n = newNode((tt == TK_NEG || tt == TK_MINUS) ? MN_NEG : (tt == TK_NOT ? MN_NOT : MN_COMPL));
			n->kids.push_back(e);
			return n;
		}
		mohNode_s *base = parseNonIdentPrimExpr();
		if(base == 0)
			return 0;
		if(peekType() == TK_IDENT) {
			mohNode_s *n = newNode(MN_METHOD_EXPR);
			n->str = peek().text;
			advance();
			n->kids.push_back(base);
			if(!parseParamList(n->kids))
				return 0;
			return n;
		}
		if(peekType() == TK_DOUBLE_COLON)
			return parseConstArrayRest(base);
		return base;
	}
	mohNode_s *parseBinary(int minPrec, bool bNegIsBinary) {
		mohNode_s *lhs = parseUnaryExpr();
		if(lhs == 0)
			return 0;
		while(1) {
			mohTok_e t = peekType();
			int op = 0;
			int prec;
			if(t == TK_NEG && bNegIsBinary) {
				// "a -1" outside of vectors and parameter lists
				op = MBO_MINUS;
				prec = 9;
			} else {
				prec = binaryPrecedence(t, op);
			}
			if(prec < 0 || prec < minPrec)
				break;
			advance();
			mohNode_s *rhs = parseBinary(prec + 1, bNegIsBinary);
			if(rhs == 0)
				return 0;
			mohNode_s *n;
			if(op == -1) {
				n = newNode(MN_OR);
			} else if(op == -2) {
				n = newNode(MN_AND);
			} else {
				n = newNode(MN_BINOP);
				n->ival = op;
			}
			n->kids.push_back(lhs);
			n->kids.push_back(rhs);
			lhs = n;
		}
		return lhs;
	}
	mohNode_s *parseExpr(bool bNegIsBinary = true) {
		mohNode_s *c = parseBinary(1, bNegIsBinary);
		if(c == 0)
			return 0;
		if(peekType() == TK_TERNARY) {
			advance();
			mohNode_s *a = parseExpr(bNegIsBinary);
			if(a == 0 || !expect(TK_COLON, "':'"))
				return 0;
			mohNode_s *b = parseExpr(bNegIsBinary);
			if(b == 0)
				return 0;
			mohNode_s *n = newNode(MN_TERNARY);
			n->kids.push_back(c);
			n->kids.push_back(a);
			n->kids.push_back(b);
			return n;
		}
		return c;
	}
	mohNode_s *parseStatementForCondition() {
		skipEOLs();
		mohNode_s *s = parseStatement();
		if(s && peekType() == TK_SEMICOLON)
			advance();
		return s;
	}
	mohNode_s *parseCompound() {
		skipEOLs();
		if(!expect(TK_LBRACE, "'{'"))
			return 0;
		mohNode_s *list = parseStatementList(TK_RBRACE);
		if(!expect(TK_RBRACE, "'}'"))
			return 0;
		return list;
	}
	mohNode_s *parseStatement() {
		const mohToken_s &t = peek();
		mohNode_s *n;
		switch(t.type) {
		case TK_LBRACE:
			return parseCompound();
		case TK_IF:
			{
				n = newNode(MN_IF);
				advance();
				mohNode_s *cond = parsePrimExpr();
				if(cond == 0)
					return 0;
				mohNode_s *body = parseStatementForCondition();
				if(body == 0)
					return 0;
				n->kids.push_back(cond);
				n->kids.push_back(body);
				size_t save = pos;
				skipEOLs();
				if(peekType() == TK_ELSE) {
					advance();
					mohNode_s *elseBody = parseStatementForCondition();
					if(elseBody == 0)
						return 0;
					n->kids.push_back(elseBody);
				} else {
					pos = save;
				}
				return n;
			}
		case TK_WHILE:
			{
				n = newNode(MN_WHILE);
				advance();
				mohNode_s *cond = parsePrimExpr();
				if(cond == 0)
					return 0;
				mohNode_s *body = parseStatementForCondition();
				if(body == 0)
					return 0;
				n->kids.push_back(cond);
				n->kids.push_back(body);
				return n;
			}
		case TK_FOR:
			{
				mohNode_s *list = newNode(MN_LIST);
				n = newNode(MN_WHILE);
				advance();
				if(!expect(TK_LPAREN, "'(' after for"))
					return 0;
				parenDepth++;
				if(peekType() != TK_SEMICOLON) {
					mohNode_s *init = parseStatement();
					if(init == 0) {
						parenDepth--;
						return 0;
					}
					list->kids.push_back(init);
				}
				if(!expect(TK_SEMICOLON, "';' in for")) {
					parenDepth--;
					return 0;
				}
				mohNode_s *cond = parseExpr();
				if(cond == 0 || !expect(TK_SEMICOLON, "';' in for")) {
					parenDepth--;
					return 0;
				}
				mohNode_s *inc = newNode(MN_LIST);
				while(peekType() != TK_RPAREN && peekType() != TK_EOF) {
					if(peekType() == TK_SEMICOLON) {
						advance();
						continue;
					}
					mohNode_s *s = parseStatement();
					if(s == 0) {
						parenDepth--;
						return 0;
					}
					inc->kids.push_back(s);
				}
				parenDepth--;
				if(!expect(TK_RPAREN, "')' after for"))
					return 0;
				mohNode_s *body = parseStatementForCondition();
				if(body == 0)
					return 0;
				n->kids.push_back(cond);
				n->kids.push_back(body);
				n->kids.push_back(inc);
				list->kids.push_back(n);
				return list;
			}
		case TK_DO:
			{
				n = newNode(MN_DO);
				advance();
				mohNode_s *body = parseStatementForCondition();
				if(body == 0)
					return 0;
				skipEOLs();
				if(!expect(TK_WHILE, "'while' after do"))
					return 0;
				mohNode_s *cond = parsePrimExpr();
				if(cond == 0)
					return 0;
				n->kids.push_back(body);
				n->kids.push_back(cond);
				return n;
			}
		case TK_SWITCH:
			{
				n = newNode(MN_SWITCH);
				advance();
				mohNode_s *v = parsePrimExpr();
				if(v == 0)
					return 0;
				mohNode_s *body = parseCompound();
				if(body == 0)
					return 0;
				n->kids.push_back(v);
				n->kids.push_back(body);
				return n;
			}
		case TK_TRY:
			{
				advance();
				mohNode_s *b1 = parseCompound();
				if(b1 == 0)
					return 0;
				skipEOLs();
				if(!expect(TK_CATCH, "'catch'"))
					return 0;
				mohNode_s *b2 = parseCompound();
				if(b2 == 0)
					return 0;
				return b1; // catch block is never run
			}
		case TK_BREAK:
			n = newNode(MN_BREAK);
			advance();
			return n;
		case TK_CONTINUE:
			n = newNode(MN_CONTINUE);
			advance();
			return n;
		case TK_SEMICOLON:
			n = newNode(MN_NOP);
			advance();
			return n;
		case TK_CASE:
			{
				n = newNode(MN_CASE);
				advance();
				mohNode_s *v = parsePrimExpr();
				if(v == 0)
					return 0;
				n->kids.push_back(v);
				std::vector<mohNode_s*> params;
				if(!parseParamList(params))
					return 0;
				if(!expect(TK_COLON, "':' after case"))
					return 0;
				return n;
			}
		case TK_IDENT:
			{
				std::string name = t.text;
				int line = t.line;
				advance();
				std::vector<mohNode_s*> params;
				if(!parseParamList(params))
					return 0;
				if(peekType() == TK_COLON) {
					advance();
					n = newNode(MN_LABEL);
				} else {
					n = newNode(MN_CMD);
				}
				n->line = line;
				n->str = name;
				n->kids = params;
				return n;
			}
		default:
			{
				int line = t.line;
				mohNode_s *obj = parseNonIdentPrimExpr();
				if(obj == 0)
					return 0;
				mohTok_e t2 = peekType();
				if(t2 == TK_IDENT) {
					n = newNode(MN_METHOD);
					n->line = line;
					n->str = peek().text;
					advance();
					n->kids.push_back(obj);
					if(!parseParamList(n->kids))
						return 0;
					return n;
				}
				int op = -1;
				switch(t2) {
				case TK_ASSIGN:
					break;
				case TK_PLUS_EQ:
					op = MBO_PLUS;
					break;
				case TK_MINUS_EQ:
					op = MBO_MINUS;
					break;
				case TK_MUL_EQ:
					op = MBO_MUL;
					break;
				case TK_DIV_EQ:
					op = MBO_DIV;
					break;
				case TK_MOD_EQ:
					op = MBO_MOD;
					break;
				case TK_AND_EQ:
					op = MBO_BITAND;
					break;
				case TK_XOR_EQ:
					op = MBO_BITXOR;
					break;
				case TK_OR_EQ:
					op = MBO_BITOR;
					break;
				case TK_SHL_EQ:
					op = MBO_SHL;
					break;
				case TK_SHR_EQ:
					op = MBO_SHR;
					break;
				case TK_INC:
				case TK_DEC:
					{
						advance();
						mohNode_s *one = newNode(MN_INT);
						one->ival = 1;
						mohNode_s *b = newNode(MN_BINOP);
						b->ival = (t2 == TK_INC) ? MBO_PLUS : MBO_MINUS;
						b->kids.push_back(obj);
						b->kids.push_back(one);
						n = newNode(MN_ASSIGN);
						n->line = line;
						n->kids.push_back(obj);
						n->kids.push_back(b);
						return n;
					}
				default:
					error("expected command or assignment");
					return 0;
				}
				advance();
				mohNode_s *rhs = parseExpr();
				if(rhs == 0)
					return 0;
				if(op >= 0) {
					mohNode_s *b = newNode(MN_BINOP);
					b->ival = op;
					b->kids.push_back(obj);
					b->kids.push_back(rhs);
					rhs = b;
				}
				n = newNode(MN_ASSIGN);
				n->line = line;
				n->kids.push_back(obj);
				n->kids.push_back(rhs);
				return n;
			}
		}
	}
	mohNode_s *parseStatementList(mohTok_e endTok) {
		mohNode_s *list = newNode(MN_LIST);
		while(1) {
			parenDepth = 0;
			mohTok_e t = toks[pos].type;
			if(t == TK_EOL || t == TK_SEMICOLON) {
				pos++;
				continue;
			}
			if(t == endTok || t == TK_EOF)
				break;
			if(endTok != TK_RBRACE && t == TK_RBRACE) {
				MOH_AppendFormat(warnings, "line %i: unexpected '}'\n", toks[pos].line);
				pos++;
				continue;
			}
			bStatementError = false;
			size_t start = pos;
			mohNode_s *s = parseStatement();
			if(s == 0) {
				// skip the rest of the line
				parenDepth = 0;
				if(pos == start)
					pos++;
				while(toks[pos].type != TK_EOL && toks[pos].type != TK_EOF)
					pos++;
				continue;
			}
			list->kids.push_back(s);
		}
		return list;
	}
public:
	mohParser_c(std::vector<mohToken_s> &t, std::string &w) : toks(t), warnings(w) {
		pos = 0;
		parenDepth = 0;
		bStatementError = false;
	}
	~mohParser_c() {
		for(size_t i = 0; i < allNodes.size(); i++)
			delete allNodes[i];
	}
	mohNode_s *parseProgram() {
		return parseStatementList(TK_EOF);
	}
};

//
// bytecode compiler
//
class mohCompiler_c {
	mohScriptFile_c *scr;
	std::string &warnings;
	int curLine;
	struct context_s {
		bool bSwitch;
		int switchIndex;
		std::vector<int> breaks;
		std::vector<int> continues;
	};
	std::vector<context_s> contexts;

	void emit(int v) {
		scr->code.push_back(v);
		scr->lines.push_back(curLine);
	}
	int here() const {
		return (int)scr->code.size();
	}
	// returns the position of the jump target operand
	int emitJump(int op) {
		emit(op);
		emit(-1);
		return here() - 1;
	}
	void patch(int at, int target) {
		scr->code[at] = target;
	}
	int lowerString(const std::string &s) {
		std::string l = s;
		MOH_ToLower(l);
		return scr->addString(l);
	}
	static bool caseKey(mohNode_s *v, std::string &out) {
		char buf[32];
		if(v->type == MN_INT) {
			sprintf(buf, "%i", v->ival);
			out = buf;
			return true;
		}
		if(v->type == MN_NEG && v->kids[0]->type == MN_INT) {
			sprintf(buf, "%i", -v->kids[0]->ival);
			out = buf;
			return true;
		}
		if(v->type == MN_STRING) {
			out = v->str;
			MOH_ToLower(out);
			return true;
		}
		return false;
	}
	void stmt(mohNode_s *n) {
		curLine = n->line;
		switch(n->type) {
		case MN_NOP:
			break;
		case MN_LIST:
			for(size_t i = 0; i < n->kids.size(); i++)
				stmt(n->kids[i]);
			break;
		case MN_LABEL:
			{
				std::string name = n->str;
				MOH_ToLower(name);
				// labels inside a switch block are its cases (like "case x:")
				int sw = -1;
				for(int i = (int)contexts.size() - 1; i >= 0; i--) {
					if(contexts[i].bSwitch) {
						sw = i;
						break;
					}
				}
				if(sw >= 0) {
					mohSwitchTable_s &tab = scr->switches[contexts[sw].switchIndex];
					if(name == "default") {
						tab.defaultPos = here();
					} else if(tab.cases.find(name) == tab.cases.end()) {
						tab.cases[name] = here();
					}
					break;
				}
				if(scr->labels.find(name) != scr->labels.end()) {
					MOH_AppendFormat(warnings, "line %i: duplicate label '%s'\n", n->line, n->str.c_str());
				} else {
					scr->labels[name] = here();
				}
				for(size_t i = 0; i < n->kids.size(); i++) {
					mohNode_s *p = n->kids[i];
					if(p->type != MN_FIELD || p->kids[0]->type != MN_LISTENER) {
						MOH_AppendFormat(warnings, "line %i: bad parameter of label '%s'\n", n->line, n->str.c_str());
						continue;
					}
					emit(MOP_PARAM);
					emit(p->kids[0]->ival);
					emit(lowerString(p->str));
				}
			}
			break;
		case MN_CASE:
			{
				std::string key;
				int ctx = -1;
				for(int i = (int)contexts.size() - 1; i >= 0; i--) {
					if(contexts[i].bSwitch) {
						ctx = i;
						break;
					}
				}
				if(ctx < 0 || !caseKey(n->kids[0], key)) {
					MOH_AppendFormat(warnings, "line %i: bad case label\n", n->line);
					break;
				}
				mohSwitchTable_s &tab = scr->switches[contexts[ctx].switchIndex];
				if(tab.cases.find(key) == tab.cases.end())
					tab.cases[key] = here();
			}
			break;
		case MN_IF:
			{
				expr(n->kids[0]);
				int jf = emitJump(MOP_JUMP_FALSE);
				stmt(n->kids[1]);
				if(n->kids.size() > 2) {
					int j = emitJump(MOP_JUMP);
					patch(jf, here());
					stmt(n->kids[2]);
					patch(j, here());
				} else {
					patch(jf, here());
				}
			}
			break;
		case MN_WHILE:
			{
				int top = here();
				expr(n->kids[0]);
				int jf = emitJump(MOP_JUMP_FALSE);
				context_s c;
				c.bSwitch = false;
				c.switchIndex = -1;
				contexts.push_back(c);
				stmt(n->kids[1]);
				int cont = here();
				if(n->kids.size() > 2)
					stmt(n->kids[2]);
				curLine = n->line;
				emit(MOP_JUMP);
				emit(top);
				int end = here();
				patch(jf, end);
				context_s &cc = contexts.back();
				for(size_t i = 0; i < cc.breaks.size(); i++)
					patch(cc.breaks[i], end);
				for(size_t i = 0; i < cc.continues.size(); i++)
					patch(cc.continues[i], cont);
				contexts.pop_back();
			}
			break;
		case MN_DO:
			{
				int top = here();
				context_s c;
				c.bSwitch = false;
				c.switchIndex = -1;
				contexts.push_back(c);
				stmt(n->kids[0]);
				int cont = here();
				expr(n->kids[1]);
				emit(MOP_JUMP_TRUE);
				emit(top);
				int end = here();
				context_s &cc = contexts.back();
				for(size_t i = 0; i < cc.breaks.size(); i++)
					patch(cc.breaks[i], end);
				for(size_t i = 0; i < cc.continues.size(); i++)
					patch(cc.continues[i], cont);
				contexts.pop_back();
			}
			break;
		case MN_SWITCH:
			{
				expr(n->kids[0]);
				int index = (int)scr->switches.size();
				scr->switches.push_back(mohSwitchTable_s());
				emit(MOP_SWITCH);
				emit(index);
				context_s c;
				c.bSwitch = true;
				c.switchIndex = index;
				contexts.push_back(c);
				stmt(n->kids[1]);
				int end = here();
				scr->switches[index].endPos = end;
				context_s &cc = contexts.back();
				for(size_t i = 0; i < cc.breaks.size(); i++)
					patch(cc.breaks[i], end);
				std::vector<int> pendingContinues = cc.continues;
				contexts.pop_back();
				// "continue" inside a switch belongs to the enclosing loop
				for(size_t i = 0; i < pendingContinues.size(); i++) {
					int loop = -1;
					for(int j = (int)contexts.size() - 1; j >= 0; j--) {
						if(contexts[j].bSwitch == false) {
							loop = j;
							break;
						}
					}
					if(loop >= 0)
						contexts[loop].continues.push_back(pendingContinues[i]);
					else
						patch(pendingContinues[i], end);
				}
			}
			break;
		case MN_BREAK:
			if(contexts.size() == 0) {
				MOH_AppendFormat(warnings, "line %i: break outside of loop or switch\n", n->line);
				break;
			}
			contexts.back().breaks.push_back(emitJump(MOP_JUMP));
			break;
		case MN_CONTINUE:
			{
				int loop = -1;
				for(int j = (int)contexts.size() - 1; j >= 0; j--) {
					if(contexts[j].bSwitch == false) {
						loop = j;
						break;
					}
				}
				if(loop < 0) {
					MOH_AppendFormat(warnings, "line %i: continue outside of loop\n", n->line);
					break;
				}
				contexts[loop].continues.push_back(emitJump(MOP_JUMP));
			}
			break;
		case MN_CMD:
			{
				std::string name = n->str;
				MOH_ToLower(name);
				if(name == "end") {
					if(n->kids.size()) {
						expr(n->kids[0]);
						curLine = n->line;
						emit(MOP_END_VALUE);
					} else {
						emit(MOP_END);
					}
					break;
				}
				for(size_t i = 0; i < n->kids.size(); i++)
					expr(n->kids[i]);
				curLine = n->line;
				emit(MOP_CMD);
				emit(scr->addString(name));
				emit((int)n->kids.size());
			}
			break;
		case MN_METHOD:
			{
				for(size_t i = 1; i < n->kids.size(); i++)
					expr(n->kids[i]);
				expr(n->kids[0]);
				curLine = n->line;
				emit(MOP_METHOD);
				emit(lowerString(n->str));
				emit((int)n->kids.size() - 1);
			}
			break;
		case MN_ASSIGN:
			{
				expr(n->kids[1]);
				// flatten the lvalue into base + fields / indexes
				std::vector<mohNode_s*> comps;
				mohNode_s *base = n->kids[0];
				while(base->type == MN_FIELD || base->type == MN_INDEX) {
					comps.insert(comps.begin(), base);
					base = base->kids[0];
				}
				if(comps.size() == 0) {
					MOH_AppendFormat(warnings, "line %i: bad assignment target\n", n->line);
					emit(MOP_CMD);
					emit(scr->addString("__pop"));
					emit(1);
					break;
				}
				expr(base);
				mohAssignPath_s path;
				for(size_t i = 0; i < comps.size(); i++) {
					if(comps[i]->type == MN_INDEX) {
						expr(comps[i]->kids[1]);
						path.names.push_back(std::string());
						path.bIndex.push_back(true);
					} else {
						std::string f = comps[i]->str;
						MOH_ToLower(f);
						path.names.push_back(f);
						path.bIndex.push_back(false);
					}
				}
				curLine = n->line;
				emit(MOP_ASSIGN);
				emit((int)scr->paths.size());
				scr->paths.push_back(path);
			}
			break;
		default:
			// expression used as a statement
			expr(n);
			emit(MOP_CMD);
			emit(scr->addString("__pop"));
			emit(1);
			break;
		}
	}
	void expr(mohNode_s *n) {
		curLine = n->line;
		switch(n->type) {
		case MN_STRING:
			emit(MOP_PUSH_STR);
			emit(scr->addString(n->str));
			break;
		case MN_INT:
			emit(MOP_PUSH_INT);
			emit(n->ival);
			break;
		case MN_FLOAT:
			{
				int bits;
				memcpy(&bits, &n->fval, sizeof(bits));
				emit(MOP_PUSH_FLOAT);
				emit(bits);
			}
			break;
		case MN_NIL:
			emit(MOP_PUSH_NIL);
			break;
		case MN_NULL:
			emit(MOP_PUSH_NULL);
			break;
		case MN_LISTENER:
			emit(MOP_PUSH_LISTENER);
			emit(n->ival);
			break;
		case MN_TARGETNAME:
			expr(n->kids[0]);
			emit(MOP_TARGETNAME);
			break;
		case MN_FIELD:
			expr(n->kids[0]);
			emit(MOP_FIELD);
			emit(lowerString(n->str));
			break;
		case MN_SIZE:
			expr(n->kids[0]);
			emit(MOP_SIZE);
			break;
		case MN_INDEX:
			expr(n->kids[0]);
			expr(n->kids[1]);
			emit(MOP_INDEX);
			break;
		case MN_VECTOR:
			expr(n->kids[0]);
			expr(n->kids[1]);
			expr(n->kids[2]);
			emit(MOP_VECTOR);
			break;
		case MN_BINOP:
			expr(n->kids[0]);
			expr(n->kids[1]);
			emit(MOP_BINOP);
			emit(n->ival);
			break;
		case MN_AND:
		case MN_OR:
			{
				expr(n->kids[0]);
				int j = emitJump(n->type == MN_AND ? MOP_AND : MOP_OR);
				expr(n->kids[1]);
				emit(MOP_TOBOOL);
				patch(j, here());
			}
			break;
		case MN_NOT:
			expr(n->kids[0]);
			emit(MOP_NOT);
			break;
		case MN_NEG:
			expr(n->kids[0]);
			emit(MOP_NEG);
			break;
		case MN_COMPL:
			expr(n->kids[0]);
			emit(MOP_COMPL);
			break;
		case MN_TERNARY:
			{
				expr(n->kids[0]);
				int jf = emitJump(MOP_JUMP_FALSE);
				expr(n->kids[1]);
				int j = emitJump(MOP_JUMP);
				patch(jf, here());
				expr(n->kids[2]);
				patch(j, here());
			}
			break;
		case MN_CMD_EXPR:
			for(size_t i = 0; i < n->kids.size(); i++)
				expr(n->kids[i]);
			curLine = n->line;
			emit(MOP_CMD_EXPR);
			emit(lowerString(n->str));
			emit((int)n->kids.size());
			break;
		case MN_METHOD_EXPR:
			for(size_t i = 1; i < n->kids.size(); i++)
				expr(n->kids[i]);
			expr(n->kids[0]);
			curLine = n->line;
			emit(MOP_METHOD_EXPR);
			emit(lowerString(n->str));
			emit((int)n->kids.size() - 1);
			break;
		case MN_CONSTARRAY:
			for(size_t i = 0; i < n->kids.size(); i++)
				expr(n->kids[i]);
			emit(MOP_CONSTARRAY);
			emit((int)n->kids.size());
			break;
		case MN_MAKEARRAY:
			for(size_t i = 0; i < n->kids.size(); i++) {
				mohNode_s *row = n->kids[i];
				for(size_t j = 0; j < row->kids.size(); j++)
					expr(row->kids[j]);
				emit(MOP_CONSTARRAY);
				emit((int)row->kids.size());
			}
			emit(MOP_MAKEARRAY);
			emit((int)n->kids.size());
			break;
		default:
			MOH_AppendFormat(warnings, "line %i: statement used as expression\n", n->line);
			emit(MOP_PUSH_NIL);
			break;
		}
	}
public:
	mohCompiler_c(mohScriptFile_c *s, std::string &w) : scr(s), warnings(w) {
		curLine = 0;
	}
	void compile(mohNode_s *program) {
		stmt(program);
		emit(MOP_END);
	}
};

int mohScriptFile_c::addString(const std::string &s) {
	for(size_t i = 0; i < strings.size(); i++) {
		if(strings[i] == s)
			return (int)i;
	}
	strings.push_back(s);
	return (int)strings.size() - 1;
}
int mohScriptFile_c::findLabel(const char *labelName) const {
	std::string l = labelName;
	MOH_ToLower(l);
	std::map<std::string, int>::const_iterator it = labels.find(l);
	if(it == labels.end())
		return -1;
	return it->second;
}

bool MOH_CompileScript(mohScriptFile_c *out, const char *text, std::string &err) {
	std::vector<mohToken_s> toks;
	mohLexer_c lexer(text, toks, err);
	lexer.lex();
	mohParser_c parser(toks, err);
	mohNode_s *program = parser.parseProgram();
	if(program == 0)
		return false;
	mohCompiler_c compiler(out, err);
	compiler.compile(program);
	return true;
}
