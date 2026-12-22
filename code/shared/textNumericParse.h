/*
============================================================================
Copyright (C) 2026 Qio Developers

This file is part of Qio source code.

Qio source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.
============================================================================
*/
// textNumericParse.h - locale-free ASCII token and numeric parsing primitives
#ifndef __SHARED_TEXT_NUMERIC_PARSE_H__
#define __SHARED_TEXT_NUMERIC_PARSE_H__

#include "typedefs.h"

inline bool TextParse_IsWS(char c) {
	return ((unsigned char)c <= ' ') && (c == ' ' || c == '\n' || c == '\t' || c == '\r');
}

inline bool TextParse_IsInlineSpace(char c) {
	return (c == ' ' || c == '\t');
}

inline unsigned char TextParse_AsciiLower(char c) {
	unsigned char uc = (unsigned char)c;
	return ((unsigned char)(uc - 'A') <= (unsigned char)('Z' - 'A')) ? (unsigned char)(uc + 32) : uc;
}

inline double TextParse_ApplyPow10(double val, int exp10) {
	static const double pow10Table[39] = {
		1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,
		1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19,
		1e20, 1e21, 1e22, 1e23, 1e24, 1e25, 1e26, 1e27, 1e28, 1e29,
		1e30, 1e31, 1e32, 1e33, 1e34, 1e35, 1e36, 1e37, 1e38
	};
	if(exp10 == 0 || val == 0.0) {
		return val;
	}
	if(exp10 > 0) {
		if(exp10 <= 38) {
			return val * pow10Table[exp10];
		}
		return val * 1e38 * 1e38;
	}
	int negExp = -exp10;
	if(negExp <= 38) {
		return val / pow10Table[negExp];
	}
	if(negExp <= 64) {
		return (val / pow10Table[38]) / pow10Table[negExp - 38];
	}
	return 0.0;
}

// Parses a floating-point number from a NUL-terminated buffer without heap allocation or CRT locale locking.
inline float TextParse_ParseFloatCString(const char *cur, const char **outEnd) {
	bool neg = false;
	if(*cur == '-') {
		neg = true;
		cur++;
	} else if(*cur == '+') {
		cur++;
	}

	u32 hi = 0;
	u32 lo = 0;
	u32 sigDigits = 0;
	u32 loDigits = 0;
	int exp10 = 0;
	bool hasDigits = false;

	if(*cur == '0') {
		hasDigits = true;
		do {
			cur++;
		} while(*cur == '0');
	}

	while(1) {
		u32 d = (u32)(unsigned char)(*cur - '0');
		if(d > 9)
			break;
		hasDigits = true;
		if(sigDigits < 9) {
			hi = hi * 10 + d;
			sigDigits++;
		} else if(sigDigits < 18) {
			lo = lo * 10 + d;
			sigDigits++;
			loDigits++;
		} else {
			exp10++;
		}
		cur++;
	}

	if(*cur == '.') {
		cur++;
		if(sigDigits == 0) {
			while(*cur == '0') {
				hasDigits = true;
				exp10--;
				cur++;
			}
		}
		while(1) {
			u32 d = (u32)(unsigned char)(*cur - '0');
			if(d > 9)
				break;
			hasDigits = true;
			if(sigDigits < 9) {
				hi = hi * 10 + d;
				sigDigits++;
				exp10--;
			} else if(sigDigits < 18) {
				lo = lo * 10 + d;
				sigDigits++;
				loDigits++;
				exp10--;
			}
			cur++;
		}
	}

	if(!hasDigits) {
		*outEnd = cur;
		return 0.0f;
	}

	if(*cur == 'e' || *cur == 'E') {
		const char *expStart = cur;
		cur++;
		bool expNeg = false;
		if(*cur == '-') {
			expNeg = true;
			cur++;
		} else if(*cur == '+') {
			cur++;
		}
		u32 d0 = (u32)(unsigned char)(*cur - '0');
		if(d0 <= 9) {
			int eVal = (int)d0;
			cur++;
			while(1) {
				u32 d = (u32)(unsigned char)(*cur - '0');
				if(d > 9)
					break;
				if(eVal < 10000) {
					eVal = eVal * 10 + (int)d;
				}
				cur++;
			}
			exp10 += expNeg ? -eVal : eVal;
		} else {
			cur = expStart;
		}
	}

	*outEnd = cur;

	if(hi == 0) {
		return neg ? -0.0f : 0.0f;
	}

	double val;
	if(loDigits == 0) {
		if(exp10 == 0) {
			float f = (float)hi;
			return neg ? -f : f;
		}
		val = (double)hi;
	} else {
		static const double loScale[10] = {
			1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9
		};
		val = (double)hi * loScale[loDigits] + (double)lo;
	}

	val = TextParse_ApplyPow10(val, exp10);
	float res = (float)val;
	return neg ? -res : res;
}

inline int TextParse_ParseIntCString(const char *cur, const char **outEnd) {
	bool neg = false;
	if(*cur == '-') {
		neg = true;
		cur++;
	} else if(*cur == '+') {
		cur++;
	}
	u32 val = 0;
	while(1) {
		u32 d = (u32)(unsigned char)(*cur - '0');
		if(d > 9)
			break;
		val = val * 10 + d;
		cur++;
	}
	*outEnd = cur;
	return neg ? (int)(0U - val) : (int)val;
}

inline float TextParse_ParseFloatBounded(const char *&p, const char *end) {
	while(p < end && TextParse_IsInlineSpace(*p)) {
		p++;
	}
	if(p >= end) {
		return 0.0f;
	}
	bool neg = false;
	const char *cur = p;
	if(*cur == '-') {
		neg = true;
		cur++;
	} else if(*cur == '+') {
		cur++;
	}

	u32 hi = 0;
	u32 lo = 0;
	u32 sigDigits = 0;
	u32 loDigits = 0;
	int exp10 = 0;
	bool hasDigits = false;

	if(cur < end && *cur == '0') {
		hasDigits = true;
		do {
			cur++;
		} while(cur < end && *cur == '0');
	}

	while(cur < end) {
		u32 d = (u32)(unsigned char)(*cur - '0');
		if(d > 9)
			break;
		hasDigits = true;
		if(sigDigits < 9) {
			hi = hi * 10 + d;
			sigDigits++;
		} else if(sigDigits < 18) {
			lo = lo * 10 + d;
			sigDigits++;
			loDigits++;
		} else {
			exp10++;
		}
		cur++;
	}

	if(cur < end && *cur == '.') {
		cur++;
		if(sigDigits == 0) {
			while(cur < end && *cur == '0') {
				hasDigits = true;
				exp10--;
				cur++;
			}
		}
		while(cur < end) {
			u32 d = (u32)(unsigned char)(*cur - '0');
			if(d > 9)
				break;
			hasDigits = true;
			if(sigDigits < 9) {
				hi = hi * 10 + d;
				sigDigits++;
				exp10--;
			} else if(sigDigits < 18) {
				lo = lo * 10 + d;
				sigDigits++;
				loDigits++;
				exp10--;
			}
			cur++;
		}
	}

	if(!hasDigits) {
		p = cur;
		return 0.0f;
	}

	if(cur < end && (*cur == 'e' || *cur == 'E')) {
		const char *expStart = cur;
		cur++;
		bool expNeg = false;
		if(cur < end && *cur == '-') {
			expNeg = true;
			cur++;
		} else if(cur < end && *cur == '+') {
			cur++;
		}
		if(cur < end) {
			u32 d0 = (u32)(unsigned char)(*cur - '0');
			if(d0 <= 9) {
				int eVal = (int)d0;
				cur++;
				while(cur < end) {
					u32 d = (u32)(unsigned char)(*cur - '0');
					if(d > 9)
						break;
					if(eVal < 10000) {
						eVal = eVal * 10 + (int)d;
					}
					cur++;
				}
				exp10 += expNeg ? -eVal : eVal;
			} else {
				cur = expStart;
			}
		} else {
			cur = expStart;
		}
	}

	p = cur;
	if(hi == 0) {
		return neg ? -0.0f : 0.0f;
	}

	double val;
	if(loDigits == 0) {
		if(exp10 == 0) {
			float f = (float)hi;
			return neg ? -f : f;
		}
		val = (double)hi;
	} else {
		static const double loScale[10] = {
			1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9
		};
		val = (double)hi * loScale[loDigits] + (double)lo;
	}

	val = TextParse_ApplyPow10(val, exp10);
	float res = (float)val;
	return neg ? -res : res;
}

inline s32 TextParse_ParseSignedIntBounded(const char *&p, const char *end) {
	bool neg = false;
	const char *cur = p;
	if(cur < end && *cur == '-') {
		neg = true;
		cur++;
	} else if(cur < end && *cur == '+') {
		cur++;
	}
	u32 val = 0;
	while(cur < end) {
		u32 d = (u32)(unsigned char)(*cur - '0');
		if(d > 9)
			break;
		val = val * 10 + d;
		cur++;
	}
	p = cur;
	return neg ? (s32)(0U - val) : (s32)val;
}

#endif // __SHARED_TEXT_NUMERIC_PARSE_H__
