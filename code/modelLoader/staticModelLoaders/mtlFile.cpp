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
#include "mtlFile.h"
#include <shared/parser.h>
#include <api/coreAPI.h>
#include <ctype.h>

static bool MTL_EqualNameSlashInsensitive(const char *a, const char *b) {
	if(a == 0 || b == 0)
		return false;
	while(*a && *b) {
		char ca = (*a == '\\') ? '/' : (char)tolower((unsigned char)*a);
		char cb = (*b == '\\') ? '/' : (char)tolower((unsigned char)*b);
		if(ca != cb)
			return false;
		a++;
		b++;
	}
	return (*a == 0 && *b == 0);
}

bool mtlFile_c::loadMTL(const char *fileName) {
	parser_c p;
	if(p.openFile(fileName)) {
		g_core->RedWarning("mtlFile_c::loadMTL: cannot open %s\n",fileName);
		return true;
	}
	while(p.atEOF() == false) {
		if(p.atWord_dontNeedWS("#")) {
			p.skipLine();
		} else if(p.atWord("newmtl")) {
			parseNewMTL:
			mtlEntry_s &newMat = entries.pushBack();
			newMat.name = p.getToken();
			while(p.atEOF() == false) {
				if(p.atWord("Ns") || p.atWord("Ni") || p.atWord("d") || p.atWord("Tr") || p.atWord("sharpness")) {
					p.getFloat();
				} else if(p.atWord("Tf") || p.atWord("Ka") || p.atWord("Kd") || p.atWord("Ks") || p.atWord("Ke")) {
					p.getFloat();
					p.getFloat();
					p.getFloat();
				} else if(p.atWord("illum")) {
					p.getInteger();
				} else if(p.atWord("map_Ka")) {
					newMat.map_Ka = p.getToken();
					newMat.map_Ka.backSlashesToSlashes();
				} else if(p.atWord("map_Kd")) {
					newMat.map_Kd = p.getToken();
					newMat.map_Kd.backSlashesToSlashes();
				} else if(p.atWord("map_bump")) {
					newMat.map_bump = p.getToken();
					newMat.map_bump.backSlashesToSlashes();
				} else if(p.atWord("bump")) {
					newMat.bump = p.getToken();
					newMat.bump.backSlashesToSlashes();
				} else if(p.atWord("map_refl")) {
					newMat.map_refl = p.getToken();
					newMat.map_refl.backSlashesToSlashes();
				} else if(p.atWord("map_d")) {
					newMat.map_d = p.getToken();
					newMat.map_d.backSlashesToSlashes();
				} else if(p.atWord("map_Ks") || p.atWord("map_Ns") || p.atWord("map_Ke") || p.atWord("disp") || p.atWord("decal")) {
					p.skipLine();
				} else if(p.atWord("newmtl")) {
					goto parseNewMTL;
				} else if(p.atWord_dontNeedWS("#")) {
					p.skipLine();
				} else {
					p.skipLine();
				}
			}
		} else {
			p.skipLine();
		}
	}
	return false;
}
const mtlEntry_s *mtlFile_c::findEntry(const char *mtlName) const {
	for(u32 i = 0; i < entries.size(); i++) {
		if(!_stricmp(entries[i].name,mtlName) || MTL_EqualNameSlashInsensitive(entries[i].name.c_str(), mtlName)) {
			return &entries[i];
		}
	}
	return 0;
}
