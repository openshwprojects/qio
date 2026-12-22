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

// mat_main.cpp - renderer materials managment
#include "mat_local.h"
#include "mat_impl.h"
#include <api/coreAPI.h>
#include <shared/startupProfile.h>
#include <api/vfsAPI.h>
#include <api/rbAPI.h>
#include <api/imgAPI.h>
#include <api/rAPI.h>
#include <shared/hashTableTemplate.h>
#include <shared/autoCmd.h>
#include <shared/tableList.h>
#include <shared/str.h>
#include <shared/textureWrapMode.h>

struct matFile_s {
	str fname;
	str text;

	bool reloadMaterialSourceText() {
		text.clear();
		char *tmpFileData;
		u32 len = g_vfs->FS_ReadFile(this->fname,(void**)&tmpFileData);
		if(tmpFileData == 0) {
			g_core->RedWarning("matFile_s::reloadMaterialSourceText: failed to reload file %s\n",this->fname.c_str());
			return true; // error
		}
		this->text = tmpFileData;
		g_vfs->FS_FreeFile(tmpFileData);
		return false;
	}
	void iterateAllAvailableMaterialNames(void (*callback)(const char *s)) {
		const char *p = this->text.c_str();
		while(p && *p) {
			// skip comments and whitespaces
			p = G_SkipToNextToken(p);
			if(p == 0 || *p == 0)
				break;
			// skip tables
			if(!_strnicmp(p,"table",5) && G_isWS(p[5])) {
				p += 5; // skip 'table' token
				p = G_SkipToNextToken(p);
				// skip table name
				while(iswspace(*p) == false && *p && *p != '{')
					p++;
				p = G_SkipToNextToken(p);
				if(*p != '{') {
					g_core->RedWarning("Expected '{' after table\n");
					return;
				}
				p++;
				p = STR_SkipCurlyBracedSection(p);
			} else {
				// that's a material
				const char *nameStart = p;
				while(iswspace(*p) == false && *p)
					p++;
				str matName;
				matName.setFromTo(nameStart,p);
				//g_core->Print("Material: %s\n",matName.c_str());
				p = G_SkipToNextToken(p);
				if(*p != '{') {
					g_core->RedWarning("Expected '{' after material name %s\n",matName.c_str());
					return;
				}
				p++;
				p = STR_SkipCurlyBracedSection(p);
				callback(matName);
			}
		}	
	}
};

static hashTableTemplateExt_c<mtrIMPL_c> materials;
static arraySTD_c<matFile_s*> matFiles;

class matTextIndexEntry_c {
	str name;
	matTextIndexEntry_c *hashNext;
public:
	matFile_s *matFile;
	u32 braceOffset;

	matTextIndexEntry_c(const char *matName, matFile_s *mf, u32 ofs)
		: name(matName), hashNext(0), matFile(mf), braceOffset(ofs) {}
	const char *getName() const { return name.c_str(); }
	matTextIndexEntry_c *getHashNext() { return hashNext; }
	void setHashNext(matTextIndexEntry_c *next) { hashNext = next; }
};

static hashTableTemplateExt_c<matTextIndexEntry_c> matTextIndex;
static hashTableTemplateExt_c<matTextIndexEntry_c> matTableIndex;

static void MAT_ClearMaterialTextIndex() {
	for(u32 i = 0; i < matTextIndex.size(); i++) {
		delete matTextIndex[i];
	}
	matTextIndex.clear();
	for(u32 i = 0; i < matTableIndex.size(); i++) {
		delete matTableIndex[i];
	}
	matTableIndex.clear();
}

static const char *MAT_SkipCommentsAndWS(const char *p) {
	if(p == 0)
		return 0;
	while(*p) {
		if((unsigned char)*p <= ' ') {
			p++;
			continue;
		}
		if(p[0] == '/' && p[1] == '/') {
			p += 2;
			while(*p && *p != '\n') {
				p++;
			}
			if(*p == '\n') {
				p++;
			}
			continue;
		}
		if(p[0] == '/' && p[1] == '*') {
			p += 2;
			while(*p && !(p[0] == '*' && p[1] == '/')) {
				p++;
			}
			if(p[0] == '*' && p[1] == '/') {
				p += 2;
			}
			continue;
		}
		break;
	}
	return p;
}

static const char *MAT_SkipBracedBlock(const char *p) {
	u32 depth = 1;
	while(p && *p && depth > 0) {
		if(p[0] == '/' && p[1] == '/') {
			p += 2;
			while(*p && *p != '\n') {
				p++;
			}
			continue;
		}
		if(p[0] == '/' && p[1] == '*') {
			p += 2;
			while(*p && !(p[0] == '*' && p[1] == '/')) {
				p++;
			}
			if(p[0] == '*' && p[1] == '/') {
				p += 2;
			}
			continue;
		}
		if(*p == '"') {
			p++;
			while(*p && *p != '"' && *p != '\n') {
				p++;
			}
			if(*p == '"') {
				p++;
			}
			continue;
		}
		if(*p == '{') {
			depth++;
		} else if(*p == '}') {
			depth--;
		}
		p++;
	}
	return p;
}

static void MAT_IndexSingleMatFile(matFile_s *mf) {
	if(mf == 0)
		return;
	const char *base = mf->text.c_str();
	if(base == 0 || base[0] == 0)
		return;
	const char *p = base;
	// Skip optional UTF-8 BOM
	if((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) {
		p += 3;
	}
	while(p && *p) {
		p = MAT_SkipCommentsAndWS(p);
		if(p == 0 || *p == 0)
			break;
		if(*p == '{') {
			p = MAT_SkipBracedBlock(p + 1);
			continue;
		}
		if(*p == '}') {
			p++;
			continue;
		}
		if(!_strnicmp(p,"table",5) && (unsigned char)p[5] <= ' ') {
			p += 5;
			p = MAT_SkipCommentsAndWS(p);
			str tableName;
			if(p && *p == '"') {
				p++;
				const char *nameStart = p;
				while(*p && *p != '"') {
					p++;
				}
				tableName.setFromTo(nameStart, p);
				if(*p == '"') {
					p++;
				}
			} else if(p) {
				const char *nameStart = p;
				while(*p && (unsigned char)*p > ' ' && *p != '{' && *p != '}' && !(p[0] == '/' && (p[1] == '/' || p[1] == '*'))) {
					p++;
				}
				tableName.setFromTo(nameStart, p);
			}
			p = MAT_SkipCommentsAndWS(p);
			if(p && *p == '{') {
				if(tableName.length() > 0 && matTableIndex.getEntry(tableName.c_str()) == 0) {
					u32 braceOfs = (u32)(p - base);
					matTableIndex.addObject(new matTextIndexEntry_c(tableName.c_str(), mf, braceOfs));
				}
				p = MAT_SkipBracedBlock(p + 1);
			}
			continue;
		}

		str token;
		if(*p == '"') {
			p++;
			const char *start = p;
			while(*p && *p != '"') {
				p++;
			}
			token.setFromTo(start, p);
			if(*p == '"') {
				p++;
			}
		} else {
			const char *start = p;
			while(*p && (unsigned char)*p > ' ' && *p != '{' && *p != '}' && !(p[0] == '/' && (p[1] == '/' || p[1] == '*'))) {
				p++;
			}
			token.setFromTo(start, p);
		}

		const char *afterToken = MAT_SkipCommentsAndWS(p);
		if(afterToken == 0 || *afterToken == 0)
			break;
		if(*afterToken == '{') {
			token.backSlashesToSlashes();
			if(token.length() > 0 && matTextIndex.getEntry(token.c_str()) == 0) {
				u32 braceOfs = (u32)(afterToken - base);
				matTextIndex.addObject(new matTextIndexEntry_c(token.c_str(), mf, braceOfs));
			}
			p = MAT_SkipBracedBlock(afterToken + 1);
		} else {
			// Optional leading keyword (e.g. Doom 3 'material <name> { ... }') - continue to next token.
			p = afterToken;
		}
	}
}

static void MAT_RebuildMaterialTextIndex() {
	MAT_ClearMaterialTextIndex();
	for(u32 i = 0; i < matFiles.size(); i++) {
		MAT_IndexSingleMatFile(matFiles[i]);
	}
}

bool MAT_CacheMatFileText(const char *fname) {
	char *data;
	u32 len = g_vfs->FS_ReadFile(fname,(void**)&data);
	if(data == 0)
		return true;
	matFile_s *mf = new matFile_s;
	mf->fname = fname;
	mf->text = data;
	g_vfs->FS_FreeFile(data);
	matFiles.push_back(mf);
	MAT_IndexSingleMatFile(mf);
	return false;
}

const char *MAT_FindMaterialDefInText(const char *matName, const char *text) {
	u32 matNameLen = strlen(matName);
	const char *p = text;
	while(*p) {
#if 0
		if(!_strnicmp(p,matName,matNameLen) && G_isWS(p[matNameLen])) {
			const char *matNameStart = p;
			p += matNameLen;
			p = G_SkipToNextToken(p);
			if(*p != '{') {
				continue;
			}
			const char *brace = p;
			p++;
			// now we're sure that 'p' is at valid material text,
			// so we can start parsing
			return brace;
		}
		p++;
#else
		// parse the material file

		// skip comments
		if(p[0] == '/') {
			if(p[1] == '/') {
				p += 2; // skip "//"
				// skip single line comment
				while(*p != '\n') {
					if(*p == 0)
						return 0; // EOF hit
					p++;
				}
				p++; // skip '\n'
				continue;
			} else if(p[1] == '*') {
				p += 2; // skip "/*"
				// multiline
				while(!(p[0] == '*' && p[1] == '/')) {
					if(*p == 0)
						return 0; // EOF hit
					p++;
				}
				p += 2; // skip "*/"
				continue;
			}
			p++; // skip '/'
			continue;
		} else if(*p == '{') {
			p++; // skip '{'
			p = STR_SkipCurlyBracedSection(p);
			if(p == 0 || *p == 0)
				return 0; // EOF hit
			continue;
		} else if(G_isWS(*p)) {
			p++; // skip single whitespace
			continue;
		} else if(!stricmpn_slashes(p,matName,matNameLen) && G_isWS(p[matNameLen])) {
			const char *matNameStart = p;
			p += matNameLen;
			p = G_SkipToNextToken(p);
			if(*p != '{') {
				continue;
			}
			const char *brace = p;
			p++;
			// now we're sure that 'p' is at valid material text,
			// so we can start parsing
			return brace;
		} else {
			p++; // skip single character
		}
#endif
	}
	return 0;
}
bool MAT_FindMaterialText(const char *matName, matTextDef_s &out) {
	if(matName == 0 || matName[0] == 0)
		return false;
	str cleanName = matName;
	cleanName.backSlashesToSlashes();
	matTextIndexEntry_c *entry = matTextIndex.getEntry(cleanName.c_str());
	if(entry && entry->matFile) {
		const char *base = entry->matFile->text.c_str();
		out.p = base + entry->braceOffset;
		out.textBase = base;
		out.sourceFile = entry->matFile->fname;
		return true;
	}
	return false;
}
const char *MAT_FindTableDefInText(const char *tableName, const char *text) {
	u32 tableNameLen = strlen(tableName);
	const char *p = text;
	while(*p) {
		if(!_strnicmp(p,"table",5) && G_isWS(p[5])) {
			p += 5;
			p = G_SkipToNextToken(p);
			if(!_strnicmp(p,tableName,tableNameLen) && G_isWS(p[tableNameLen])) {
				const char *tableNameStart = p;
				p += tableNameLen;
				p = G_SkipToNextToken(p);
				if(*p != '{') {
					continue;
				}
				const char *brace = p;
				p++;
				// now we're sure that 'p' is at valid material text,
				// so we can start parsing
				return brace;
			}
		}
		p++;
	}
	return 0;
}
bool MAT_FindTableText(const char *tableName, matTextDef_s &out) {
	if(tableName == 0 || tableName[0] == 0)
		return false;
	matTextIndexEntry_c *entry = matTableIndex.getEntry(tableName);
	if(entry && entry->matFile) {
		const char *base = entry->matFile->text.c_str();
		out.p = base + entry->braceOffset;
		out.textBase = base;
		out.sourceFile = entry->matFile->fname;
		return true;
	}
	return false;
}
bool MAT_FindTableText(const char *tableName, const char **p, const char **textBase, const char **sourceFileName) {
	matTextDef_s tmp;
	if(MAT_FindTableText(tableName,tmp)) {
		*p = tmp.p;
		*textBase = tmp.textBase;
		*sourceFileName = tmp.sourceFile;
		return true;
	}
	return false;
}
// tables list for Doom3/Quake4 material tables
static tableList_c mat_tableList(MAT_FindTableText);

u32 MAT_GetNumAllocatedMaterials() {
	return materials.size();
}
mtrAPI_i *MAT_GetAllocatedMaterial(u32 i) {
	return materials[i];
}
const char *MAT_GetAllocatedMaterialName(u32 i) {
	return materials[i]->getName();
}
const class tableListAPI_i *MAT_GetTablesAPI() {
	return &mat_tableList;
}
matFile_s *MAT_FindMatFileForName(const char *fname) {
	for(u32 i = 0; i < matFiles.size(); i++) {
		matFile_s *mf = matFiles[i];
		if(!_stricmp(mf->fname,fname)) {
			return mf;
		}
	}
	return 0;
}

void MAT_ScanForFiles(const char *path, const char *ext) {
	int numFiles;
	char **fnames = g_vfs->FS_ListFiles(path,ext,&numFiles);
	for(u32 i = 0; i < numFiles; i++) {
		const char *fname = fnames[i];
		str fullPath = path;
		fullPath.append(fname);
		MAT_CacheMatFileText(fullPath);
	}
	g_vfs->FS_FreeFileList(fnames);
}
void MAT_ScanForMaterialFiles() {
	QIO_PROFILE_SCOPE("Materials.ScanFiles", g_core->Milliseconds);
	g_core->Print("Magic sizeof(mtrIMPL_c) number: %i\n",sizeof(mtrIMPL_c));
	QIO_PROFILE_CALL("Materials.ScanShaders", g_core->Milliseconds, MAT_ScanForFiles("scripts/",".shader"));
	QIO_PROFILE_CALL("Materials.ScanMtr", g_core->Milliseconds, MAT_ScanForFiles("materials/",".mtr"));
}
static u32 MAT_ReadU32LE(const byte *p) {
	return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static bool MAT_TryParseCoD2BinaryMaterialFile(const char *vfsMatPath, str &outImageStem, str *outTechSet = 0) {
	if (!g_vfs || !vfsMatPath || !vfsMatPath[0] || !g_vfs->FS_FileExists(vfsMatPath)) {
		return false;
	}
	byte *buf = 0;
	u32 len = g_vfs->FS_ReadFile(vfsMatPath, (void **)&buf);
	if (!buf || len < 0x48 || len > 4096) {
		if (buf) g_vfs->FS_FreeFile(buf);
		return false;
	}
	u32 matOfs = MAT_ReadU32LE(buf + 0x00);
	u32 imgOfs = MAT_ReadU32LE(buf + 0x04);
	u32 techOfs = MAT_ReadU32LE(buf + 0x38);
	u32 texTblOfs = MAT_ReadU32LE(buf + 0x3C);
	bool ok = false;
	if (texTblOfs >= 0x40 && texTblOfs < len && matOfs >= 0x40 && matOfs < len && imgOfs >= 0x40 && imgOfs < len) {
		u32 end = imgOfs;
		while (end < len && buf[end] != 0) {
			if (buf[end] < 32 || buf[end] >= 127) {
				end = imgOfs;
				break;
			}
			end++;
		}
		if (end > imgOfs && end < len && buf[end] == 0) {
			outImageStem.setFromTo((const char *)(buf + imgOfs), (const char *)(buf + end));
			ok = (outImageStem.length() > 0);
		}
		if (ok && outTechSet && techOfs >= 0x40 && techOfs < len) {
			u32 tend = techOfs;
			while (tend < len && buf[tend] >= 32 && buf[tend] < 127) {
				tend++;
			}
			if (tend > techOfs && tend < len && buf[tend] == 0) {
				outTechSet->setFromTo((const char *)(buf + techOfs), (const char *)(buf + tend));
			}
		}
	}
	g_vfs->FS_FreeFile(buf);
	return ok;
}

static bool MAT_ResolveCoD2BinaryMaterialImage(const char *inMatName, str &outImagePath, str *outTechSet = 0, str *outSkyBaseName = 0) {
	if (outTechSet) outTechSet->clear();
	if (outSkyBaseName) outSkyBaseName->clear();
	if (!inMatName || !inMatName[0] || inMatName[0] == '(' || inMatName[0] == '$' || inMatName[0] == '*') {
		return false;
	}
	str base = inMatName;
	base.backSlashesToSlashes();
	const char *ext = base.getExt();
	if (ext && _stricmp(ext, "vmt")) {
		base.stripExtension();
	}
	str rel = base;
	if (!_strnicmp(rel.c_str(), "materials/", 10)) {
		rel = rel.c_str() + 10;
	}
	if (rel.length() == 0) {
		return false;
	}

	const char *suffixes[] = { "", ".tga", ".dds", ".jpg" };
	str imgStem;
	str techSet;
	bool foundMat = false;
	for (u32 i = 0; i < 4; i++) {
		str cand = "materials/";
		cand.append(rel);
		cand.append(suffixes[i]);
		if (MAT_TryParseCoD2BinaryMaterialFile(cand.c_str(), imgStem, &techSet)) {
			foundMat = true;
			break;
		}
	}
	if (!foundMat) {
		return false;
	}
	if (techSet.length() > 0) {
		if (outTechSet) *outTechSet = techSet;
		if (!_stricmp(techSet.c_str(), "sky") && outSkyBaseName) {
			int sl = (int)imgStem.length();
			if (sl > 3 && !_stricmp(imgStem.c_str() + sl - 3, "_ft")) {
				str stemBase;
				stemBase.setFromTo(imgStem.c_str(), imgStem.c_str() + sl - 3);
				*outSkyBaseName = "images/";
				outSkyBaseName->append(stemBase);
			}
		}
	}

	if (!_stricmp(imgStem.c_str(), "$white")) {
		outImagePath = "$whiteimage";
		return true;
	}
	if (!_stricmp(imgStem.c_str(), "$black")) {
		if (g_vfs && g_vfs->FS_FileExists("images/$black.iwi")) {
			outImagePath = "images/$black.iwi";
		} else {
			outImagePath = "(0 0 0)";
		}
		return true;
	}

	str iwiPath = "images/";
	iwiPath.append(imgStem);
	iwiPath.append(".iwi");
	if (g_vfs && g_vfs->FS_FileExists(iwiPath.c_str())) {
		outImagePath = iwiPath;
		return true;
	}
	str genericImg = "images/";
	genericImg.append(imgStem);
	if (g_img && g_img->isImagePresent(genericImg.c_str())) {
		outImagePath = genericImg;
		return true;
	}
	if (g_img && g_img->isImagePresent(base.c_str())) {
		outImagePath = base;
		return true;
	}
	return false;
}

void MAT_LoadMaterial(class mtrIMPL_c *mat, const char *alternateText = 0) {
	if(mat == 0) {
		// this should never happen
		g_core->RedWarning("MAT_LoadMaterial: NULL material pointer\n");
		return;
	}
	if(mat->getName() == 0 || mat->getName()[0] == 0) {
		// this should never happen
		g_core->RedWarning("MAT_LoadMaterial: material name not set! Cannot load material.\n");
		return;
	}
	// try to load from material text (.shader/.mtr files)
	matTextDef_s text;
	if(alternateText) {
		text.p = alternateText;
		text.sourceFile = "memory";
		text.textBase = alternateText;
		mat->loadFromText(text);
	} else if(MAT_FindMaterialText(mat->getName(),text)) {
		mat->loadFromText(text);
	} else {
		if(mat->isVMTMaterial()) {
			if(mat->loadFromVMTFile()) {
			str cod2ImagePath, cod2TechSet, skyBase;
			if(MAT_ResolveCoD2BinaryMaterialImage(mat->getName(), cod2ImagePath, &cod2TechSet, &skyBase)) {
				mat->createFromImage(cod2ImagePath.c_str());
				mat->applyCoD2TechniqueFlags(cod2TechSet.c_str(), skyBase.c_str());
			} else {
				mat->createFromImage();
			}
			}
		} else {
			// create material directly from image
			str cod2ImagePath, cod2TechSet, skyBase;
			if(MAT_ResolveCoD2BinaryMaterialImage(mat->getName(), cod2ImagePath, &cod2TechSet, &skyBase)) {
				mat->createFromImage(cod2ImagePath.c_str());
				mat->applyCoD2TechniqueFlags(cod2TechSet.c_str(), skyBase.c_str());
			} else {
				mat->createFromImage();
			}
		}
	}
}
mtrIMPL_c *MAT_RegisterMaterial(const char *inMatName) {
	// strip the image name extension (if any)
	str matName = inMatName;
	matName.backSlashesToSlashes();
	const char *ext = matName.getExt();
	// strip non-vmt extensions, but don't touch single-color materials
	if(inMatName[0] != '(') {
		if(ext && _stricmp(ext,"vmt")) {
			matName.stripExtension();
		}
	}
	mtrIMPL_c *ret = materials.getEntry(matName);
	if(ret) {
		return ret;
	}
	ret = new mtrIMPL_c;
	// set material name first and add it to hash table
	ret->setName(matName);
	materials.addObject(ret);
	// load material from material text (.shader/.mtr file)
	// or (if material text is not present) directly from texture if
	MAT_LoadMaterial(ret);
	return ret;
}
void MAT_ReloadSingleMaterial_internal(mtrIMPL_c *mat, const char *alternateText = 0) {
	// free old material data (but dont reset material name)
	mat->clear();
	// load material once again
	MAT_LoadMaterial(mat, alternateText);
}

void MAT_PrintMaterialSourceFileName(const char *matName) {
	mtrIMPL_c *mat = materials.getEntry(matName);
	if(mat == 0) {
		g_core->RedWarning("MAT_PrintMaterialSourceFileName: material %s was not loaded.\n",matName);
		return;
	}
	// see if we have to reload entire .mtr text file
	const char *sourceFileName = mat->getSourceFileName();
	g_core->Print("Material %s was loaded from file %s\n",matName,sourceFileName);
}
// reload entire material source text 
// but recreate only material with given name
// (matName is the name of single material)
void MAT_ReloadSingleMaterial(const char *matName, const char *alternateText) {
	mtrIMPL_c *mat = materials.getEntry(matName);
	if(mat == 0) {
		g_core->RedWarning("MAT_ReloadMaterial: material %s was not loaded.\n",matName);
		return;
	}
	if(alternateText == 0) {
		// see if we have to reload entire .mtr text file
		const char *sourceFileName = mat->getSourceFileName();
		matFile_s *mtrTextFile = MAT_FindMatFileForName(sourceFileName);
		if(mtrTextFile) {
			// reload mtr text file
			mtrTextFile->reloadMaterialSourceText();
			MAT_RebuildMaterialTextIndex();
		}
	}
	// reparse specified material text / reload its single image
	MAT_ReloadSingleMaterial_internal(mat,alternateText);
}
// reload entire material source text
// and recreate all of the present materials using it
// (mtrSourceFileName is the name of .shader / .mtr file)
void MAT_ReloadMaterialFileSource(const char *mtrSourceFileName) {
	matFile_s *mtrTextFile = MAT_FindMatFileForName(mtrSourceFileName);
	if(mtrTextFile) {
		g_core->Print("MAT_ReloadMaterialFileSource: refreshing material file %s\n",mtrSourceFileName);
		// reload existing mtr text file
		mtrTextFile->reloadMaterialSourceText();
		MAT_RebuildMaterialTextIndex();
		// reload materials
		u32 c_reloadedMats = 0;
		for(u32 i = 0; i < materials.size(); i++) {
			mtrIMPL_c *m = materials[i];
			if(!_stricmp(m->getSourceFileName(),mtrSourceFileName)) {
				MAT_ReloadSingleMaterial_internal(m);
				c_reloadedMats++;
			}
		}
		// if none found, try to assume that user skipped the directory name
		if(c_reloadedMats == 0) {
			for(u32 i = 0; i < materials.size(); i++) {
				mtrIMPL_c *m = materials[i];
				const char *fname = m->getSourceFileName();
				const char *p = strchr(fname,'/');
				if(!_stricmp(p,mtrSourceFileName)) {
					MAT_ReloadSingleMaterial_internal(m);
					c_reloadedMats++;
				}
			}
		}
		g_core->Print("MAT_ReloadMaterialFileSource: reloaded %i materials for source file %s\n",c_reloadedMats,mtrSourceFileName);
	} else {
		g_core->Print("MAT_ReloadMaterialFileSource: loading NEW materials source file %s\n",mtrSourceFileName);
		// add a NEW material file
		if(MAT_CacheMatFileText(mtrSourceFileName)) {
			// try to fix the path
			str np = "materials/";
			np.append(mtrSourceFileName);
			if(MAT_CacheMatFileText(np)) {
				g_core->RedWarning("MAT_ReloadMaterialFileSource: %s does not exist\n",mtrSourceFileName);
				return;
			}
		}
	}
}
void MAT_IterateAllAvailableMaterialNames(void (*callback)(const char *s)) {
	for(u32 i = 0; i < matFiles.size(); i++) {
		matFiles[i]->iterateAllAvailableMaterialNames(callback);
	}
}
void MAT_IterateAllAvailableMaterialFileNames(void (*callback)(const char *s)) {
	for(u32 i = 0; i < matFiles.size(); i++) {
		callback(matFiles[i]->fname.c_str());
	}
}
u32 MAT_GetNumCachedMaterialFiles() {
	return matFiles.size();
}
const char *MAT_GetMaterialFileName(u32 i) {
	return matFiles[i]->fname;
}
void MAT_CacheMaterial(const char *fname) {
	g_core->Print("Caching material %s...\n",fname);
	MAT_RegisterMaterial(fname);
}
void MAT_ClearMaterialInUseFlags() {
	for(u32 i = 0; i < materials.size(); i++) {
		mtrIMPL_c *m = materials[i];
		m->markAsNotUsed();
	}
}
void MAT_FreeUnusedMaterials() {
	// make sure that renderer materials are marked as used
	rf->markUsedMaterials();

	u32 c_removed = 0;
	u32 c_left = 0;
	for(int i = 0; i < materials.size(); i++) {
		mtrIMPL_c *m = materials[i];
		if(m->isMarkedAsUsed() == false) {
			g_core->Print("MAT_FreeUnusedMaterials: material %s is not used - removing\n",m->getName());
			materials.removeEntry(m);
			i--;
			delete m;
			c_removed++;
		} else {
			g_core->Print("MAT_FreeUnusedMaterials: material %s is still used.\n",m->getName());
			c_left++;
		}
	}
	g_core->Print("MAT_FreeUnusedMaterials: %i removed, %i left\n",c_removed,c_left);
}
void MAT_CacheAllMaterialsFromMatFile(const char *fname) {
	for(u32 i = 0; i < matFiles.size(); i++) {
		if(!stricmp(matFiles[i]->fname,fname)) {
			matFiles[i]->iterateAllAvailableMaterialNames(MAT_CacheMaterial);
		}
	}
}
class mtrAPI_i *MAT_CreateHLBSPTexture(const char *newMatName, const byte *pixels, u32 width, u32 height, const byte *palette) {
	mtrIMPL_c *ret = materials.getEntry(newMatName);
	if(ret == 0) {
		ret = new mtrIMPL_c;
		// set material name first and add it to hash table
		ret->setName(newMatName);
		materials.addObject(ret);
	} else {
		// just clear the existing material
		ret->clear();
	}
	byte *converted = 0;
	u32 convertedW, convertedH;
	g_img->convert8BitImageToRGBA32(&converted,&convertedW,&convertedH,pixels,width,height,palette);
	textureAPI_i *tex = MAT_CreateTexture(newMatName,converted,convertedW,convertedH,4);
	g_img->freeImageData(converted);
	ret->createFromTexturePointer(tex);
	return ret;
}
class mtrAPI_i *MAT_RegisterMaterialAPI(const char *matName) {
	return MAT_RegisterMaterial(matName);
}
class mtrAPI_i *MAT_FindLoadedMaterialAPI(const char *matName) {
	mtrIMPL_c *ret = materials.getEntry(matName);
	if(ret) {
		return ret;
	}
	return 0;;
}
bool MAT_IsMaterialOrImagePresent(const char *matName) {
	if(matName == 0 || matName[0] == 0)
		return false;
	str cleanName = matName;
	cleanName.backSlashesToSlashes();
	if(materials.getEntry(cleanName))
		return true;
	// try to load from material text (.shader/.mtr files)
	matTextDef_s text;
	if(MAT_FindMaterialText(cleanName,text)) {
		return true; // OK, found
	}
	str stripped = cleanName;
	const char *ext = stripped.getExt();
	if(cleanName[0] != '(' && ext && _stricmp(ext,"vmt")) {
		stripped.stripExtension();
		if(materials.getEntry(stripped) || MAT_FindMaterialText(stripped,text)) {
			return true;
		}
	}
	// Check VFS existence without decoding pixel buffers.
	str cod2Img;
	if(MAT_ResolveCoD2BinaryMaterialImage(cleanName.c_str(), cod2Img)) {
		return true;
	}
	if(g_img && g_img->isImagePresent(cleanName.c_str())) {
		return true;
	}
	return false;
}

namespace {
	struct matPrefetchSet_s {
		enum { HASH_BUCKETS = 1024 };
		arraySTD_c<str> paths;
		arraySTD_c<int> hashNext;
		int buckets[HASH_BUCKETS];

		matPrefetchSet_s() {
			memset(buckets, 0xff, sizeof(buckets));
		}

		static u32 hashPath(const char *s) {
			u32 h = 2166136261u;
			for(; *s; s++) {
				unsigned char c = (unsigned char)*s;
				if((unsigned char)(c - 'A') <= ('Z' - 'A')) c += 32;
				if(c == '\\') c = '/';
				h ^= (u32)c;
				h *= 16777619u;
			}
			return h;
		}

		void addCandidate(const char *rawPath) {
			if(rawPath == 0 || rawPath[0] == 0)
				return;
			char c0 = rawPath[0];
			if(c0 == '$' || c0 == '*' || c0 == '_' || c0 == '(' || c0 == ')' || c0 == '{' || c0 == '}' || c0 == ',')
				return;
			if((c0 >= '0' && c0 <= '9') || c0 == '-' || c0 == '.')
				return;
			if(!_stricmp(rawPath, "default") || !_stricmp(rawPath, "cubemap") || !_stricmp(rawPath, "videomap"))
				return;

			str clean = rawPath;
			clean.backSlashesToSlashes();
			if(MAT_FindCachedTexture(clean.c_str(), TWM_REPEAT) != 0)
				return;

			u32 b = hashPath(clean.c_str()) & (HASH_BUCKETS - 1);
			for(int idx = buckets[b]; idx >= 0; idx = hashNext[idx]) {
				if(!_stricmp(paths[idx].c_str(), clean.c_str()))
					return;
			}
			int newIdx = (int)paths.size();
			paths.pushBack() = clean;
			hashNext.push_back(buckets[b]);
			buckets[b] = newIdx;
		}
	};

	static const char *MAT_ReadScriptToken(const char *p, const char *end, str &outTok) {
		outTok.clear();
		while(p < end) {
			while(p < end && (unsigned char)*p <= ' ') p++;
			if(p >= end) return p;
			if(p + 1 < end && p[0] == '/' && p[1] == '/') {
				p += 2;
				while(p < end && *p != '\n') p++;
				continue;
			}
			if(p + 1 < end && p[0] == '/' && p[1] == '*') {
				p += 2;
				while(p + 1 < end && !(p[0] == '*' && p[1] == '/')) p++;
				if(p + 1 < end) p += 2;
				continue;
			}
			break;
		}
		if(p >= end) return p;
		if(*p == '{' || *p == '}' || *p == '(' || *p == ')' || *p == ',') {
			outTok.setFromTo(p, p + 1);
			return p + 1;
		}
		if(*p == '"') {
			p++;
			const char *s = p;
			while(p < end && *p != '"' && *p != '\n') p++;
			outTok.setFromTo(s, p);
			if(p < end && *p == '"') p++;
			return p;
		}
		const char *s = p;
		while(p < end && (unsigned char)*p > ' ' && *p != '{' && *p != '}' && *p != '(' && *p != ')' && *p != ',' &&
			!(p + 1 < end && p[0] == '/' && (p[1] == '/' || p[1] == '*'))) {
			p++;
		}
		outTok.setFromTo(s, p);
		return p;
	}

	static bool MAT_IsImageExprKeyword(const char *tok) {
		return !_stricmp(tok, "heightmap") || !_stricmp(tok, "addnormals") ||
			!_stricmp(tok, "makealpha") || !_stricmp(tok, "makeintensity") ||
			!_stricmp(tok, "smoothnormals") || !_stricmp(tok, " downsize");
	}

	static const char *MAT_CollectImageExprTokens(const char *p, const char *end, matPrefetchSet_s &out) {
		str tok;
		p = MAT_ReadScriptToken(p, end, tok);
		if(tok.length() == 0)
			return p;
		if(MAT_IsImageExprKeyword(tok.c_str())) {
			const char *nextP = MAT_ReadScriptToken(p, end, tok);
			if(tok.length() == 1 && tok[0] == '(') {
				p = nextP;
				int parenDepth = 1;
				while(p < end && parenDepth > 0) {
					p = MAT_ReadScriptToken(p, end, tok);
					if(tok.length() == 0) break;
					if(tok.length() == 1 && tok[0] == '(') {
						parenDepth++;
					} else if(tok.length() == 1 && tok[0] == ')') {
						parenDepth--;
					} else if(tok.length() == 1 && tok[0] == ',') {
						continue;
					} else if(!MAT_IsImageExprKeyword(tok.c_str())) {
						out.addCandidate(tok.c_str());
					}
				}
			}
			return p;
		}
		out.addCandidate(tok.c_str());
		return p;
	}

	static void MAT_CollectScriptBlockTextures(const char *braceOpen, matPrefetchSet_s &out) {
		if(braceOpen == 0 || *braceOpen != '{')
			return;
		const char *end = MAT_SkipBracedBlock(braceOpen + 1);
		const char *p = braceOpen + 1;
		str tok;
		while(p < end) {
			p = MAT_ReadScriptToken(p, end, tok);
			if(tok.length() == 0)
				break;
			const char *k = tok.c_str();
			if(!_stricmp(k, "diffusemap") || !_stricmp(k, "bumpmap") || !_stricmp(k, "specularmap") ||
				!_stricmp(k, "map") || !_stricmp(k, "clampmap") || !_stricmp(k, "qer_editorimage")) {
				p = MAT_CollectImageExprTokens(p, end, out);
			} else if(!_stricmp(k, "animmap")) {
				// Skip frequency token, then collect all frame textures on the same line
				p = MAT_ReadScriptToken(p, end, tok);
				while(p < end) {
					const char *scan = p;
					bool hitNewline = false;
					while(scan < end && (unsigned char)*scan <= ' ') {
						if(*scan == '\n' || *scan == '\r') {
							hitNewline = true;
							break;
						}
						scan++;
					}
					if(hitNewline || scan >= end || *scan == '}')
						break;
					p = MAT_ReadScriptToken(p, end, tok);
					if(tok.length() == 0)
						break;
					out.addCandidate(tok.c_str());
				}
			}
		}
	}
}

void MAT_PrefetchMaterials(const char * const *matNames, u32 numMats) {
	if(g_img == 0 || matNames == 0 || numMats == 0)
		return;

	matPrefetchSet_s candidates;
	for(u32 i = 0; i < numMats; i++) {
		const char *raw = matNames[i];
		if(raw == 0 || raw[0] == 0 || raw[0] == '(' || raw[0] == '$' || raw[0] == '*')
			continue;
		str cleanName = raw;
		cleanName.backSlashesToSlashes();
		if(materials.getEntry(cleanName))
			continue;

		matTextDef_s text;
		bool foundScript = MAT_FindMaterialText(cleanName.c_str(), text);
		if(!foundScript) {
			const char *ext = cleanName.getExt();
			if(ext && _stricmp(ext, "vmt")) {
				str stripped = cleanName;
				stripped.stripExtension();
				if(materials.getEntry(stripped))
					continue;
				foundScript = MAT_FindMaterialText(stripped.c_str(), text);
			}
		}

		if(foundScript && text.p) {
			MAT_CollectScriptBlockTextures(text.p, candidates);
		} else {
			candidates.addCandidate(cleanName.c_str());
			str base = cleanName;
			base.stripExtension();
			str bump = base;
			bump.append("_n");
			candidates.addCandidate(bump.c_str());
			str height = base;
			height.append("_h");
			candidates.addCandidate(height.c_str());
		}
	}

	if(candidates.paths.size() >= 1) {
		arraySTD_c<const char *> ptrs;
		ptrs.resize(candidates.paths.size());
		for(u32 i = 0; i < candidates.paths.size(); i++) {
			ptrs[i] = candidates.paths[i].c_str();
		}
		g_img->prefetchImages(ptrs.getArray(), ptrs.size());
	}
}
void MAT_FreeAllMaterials() {
	if(g_img) {
		g_img->prefetchImages(0, 0);
	}
	for(u32 i = 0; i < materials.size(); i++) {
		mtrIMPL_c *m = materials[i];
		delete m;
		materials[i] = 0;
	}
	materials.clear();
}
void MAT_FreeCachedMaterialsTest() {
	MAT_ClearMaterialTextIndex();
	for(u32 i = 0; i < matFiles.size(); i++) {
		matFile_s *mf = matFiles[i];
		delete mf;
		matFiles[i] = 0;
	}
	matFiles.clear();
}

static void MAT_RefreshSingleMaterial_f() {
	if(g_core->Argc() < 2) {
		g_core->Print("usage: \"mat_refreshSingleMaterial <matName>\"\n");
		return;
	}
	const char *matName = g_core->Argv(1);
	MAT_ReloadSingleMaterial(matName);
}
static void MAT_RefreshMaterialSourceFile_f() {
	if(g_core->Argc() < 2) {
		g_core->Print("usage: \"mat_refreshMaterialSourceFile <mtrFileName>\"\n");
		return;
	}
	const char *mtrFileName = g_core->Argv(1);
	MAT_ReloadMaterialFileSource(mtrFileName);
}
static void MAT_PrintMaterialSourceFileName_f() {
	if(g_core->Argc() < 2) {
		g_core->Print("usage: \"mat_printMaterialSourceFileName <matName>\"\n");
		return;
	}
	const char *mtrFileName = g_core->Argv(1);
	MAT_PrintMaterialSourceFileName(mtrFileName);
}
static void MAT_PrintLoadedMaterialNames_f() {
	g_core->Print("%i materials loaded\n",materials.size());
	for(u32 i = 0; i < materials.size(); i++) {
		mtrIMPL_c *mat = materials[i];
		g_core->Print("%i/%i - %s from %s\n",i,materials.size()
			,mat->getName(),mat->getSourceFileName());
	}
	g_core->Print("%i materials loaded\n",materials.size());
}
static void MAT_PrintLoadedMaterialFileNames_f() {
	g_core->Print("%i matFiles loaded\n",matFiles.size());
	for(u32 i = 0; i < matFiles.size(); i++) {
		matFile_s *mat = matFiles[i];
		g_core->Print("%i/%i - %s\n",i,materials.size()
			,mat->fname.c_str());
	}
	g_core->Print("%i materials loaded\n",materials.size());
}
static void MAT_PreviewMaterialText_f() {
	if(g_core->Argc() < 2) {
		g_core->Print("usage: \"mat_previewMaterialText <matName> <text>\"\n");
		return;
	}
	const char *matName = g_core->Argv(1);
	g_core->Print("Previewing new text of material %s\n",matName);
	const char *txt = g_core->ArgsFrom(2);
	g_core->Print("Text %s\n",txt);
	//MAT_SetMaterialText(matName,txt);
	MAT_ReloadSingleMaterial(matName,txt);
}

static aCmd_c mat_refreshSingleMaterial_f("mat_refreshSingleMaterial",MAT_RefreshSingleMaterial_f);
static aCmd_c mat_refreshMaterialSourceFile_f("mat_refreshMaterialSourceFile",MAT_RefreshMaterialSourceFile_f);
static aCmd_c mat_printMaterialSourceFileName("mat_printMaterialSourceFileName",MAT_PrintMaterialSourceFileName_f);
static aCmd_c mat_printLoadedMaterialNames("mat_printLoadedMaterialNames",MAT_PrintLoadedMaterialNames_f);
static aCmd_c mat_printLoadedMaterialFileNames("mat_printLoadedMaterialFileNames",MAT_PrintLoadedMaterialFileNames_f);
static aCmd_c mat_previewMaterialText("mat_previewMaterialText",MAT_PreviewMaterialText_f);

