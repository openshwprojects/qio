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
// mohScript.cpp - MoHAA .scr level scripts: loading, game hooks, sound aliases, statistics
#include "g_local.h"
#include "mohScript.h"
#include "mohScriptLocal.h"
#include "classes/BaseEntity.h"
#include <api/coreAPI.h>
#include <api/vfsAPI.h>
#include <shared/autoCvar.h>
#include <shared/autoCmd.h>
#include <algorithm>

static aCvar_c g_scr_disable("g_scr_disable", "0");
// 1 = thread start/end, events, first use of each unsupported command; 2 = every unsupported call
static aCvar_c g_scr_verbose("g_scr_verbose", "0");
static aCvar_c g_scr_maxInstructions("g_scr_maxInstructions", "20000");

static std::vector<mohScriptFile_c*> moh_scripts;
static std::map<std::string, int> moh_scriptIndex; // name -> index in moh_scripts, -1 if loading failed
static std::map<std::string, int> moh_unknownCommands;
static std::map<std::string, std::string> moh_soundAliases;
static std::map<std::string, int> moh_soundDurations;
static bool moh_bActive = false;
static bool moh_bSpawnSent = false;

void MOH_ToLower(std::string &s) {
	for(size_t i = 0; i < s.size(); i++) {
		char c = s[i];
		if(c >= 'A' && c <= 'Z')
			s[i] = c - 'A' + 'a';
	}
}
int MOH_Verbose() {
	return g_scr_verbose.getInt();
}
int MOH_MaxInstructions() {
	int i = g_scr_maxInstructions.getInt();
	if(i < 100)
		i = 100;
	return i;
}

static std::string MOH_NormalizeScriptName(const char *fileName) {
	std::string s = fileName;
	for(size_t i = 0; i < s.size(); i++) {
		if(s[i] == '\\')
			s[i] = '/';
	}
	while(s.size() && s[0] == '/')
		s.erase(0, 1);
	MOH_ToLower(s);
	if(s.find('.') == std::string::npos)
		s += ".scr";
	return s;
}

static void MOH_PrintLines(const char *prefix, const std::string &text) {
	size_t start = 0;
	while(start < text.size()) {
		size_t end = text.find('\n', start);
		if(end == std::string::npos)
			end = text.size();
		g_core->Print("%s%s\n", prefix, text.substr(start, end - start).c_str());
		start = end + 1;
	}
}

mohScriptFile_c *MOH_LoadScript(const char *fileName) {
	std::string name = MOH_NormalizeScriptName(fileName);
	std::map<std::string, int>::iterator it = moh_scriptIndex.find(name);
	if(it != moh_scriptIndex.end()) {
		if(it->second < 0)
			return 0;
		return moh_scripts[it->second];
	}
	void *buf = 0;
	long len = g_vfs->FS_ReadFile(name.c_str(), &buf);
	if(len <= 0 || buf == 0) {
		g_core->RedWarning("MoHScript: can't find script %s\n", name.c_str());
		moh_scriptIndex[name] = -1;
		return 0;
	}
	std::string text((const char*)buf, len);
	g_vfs->FS_FreeFile(buf);
	mohScriptFile_c *s = new mohScriptFile_c;
	s->name = name;
	s->index = (int)moh_scripts.size();
	std::string err;
	bool bOK = MOH_CompileScript(s, text.c_str(), err);
	if(err.size()) {
		g_core->RedWarning("MoHScript: problems in %s:\n", name.c_str());
		MOH_PrintLines("  ", err);
	}
	if(bOK == false) {
		delete s;
		moh_scriptIndex[name] = -1;
		return 0;
	}
	moh_scripts.push_back(s);
	moh_scriptIndex[name] = s->index;
	g_core->Print("MoHScript: loaded %s (%i labels, %i code words)\n", name.c_str(), (int)s->labels.size(), (int)s->code.size());
	return s;
}
mohScriptFile_c *MOH_GetScriptByIndex(int index) {
	if(index < 0 || index >= (int)moh_scripts.size())
		return 0;
	return moh_scripts[index];
}

int MOH_CountUnknown(const char *what) {
	return ++moh_unknownCommands[what];
}

static bool MOH_CompareCounts(const std::pair<int, std::string> &a, const std::pair<int, std::string> &b) {
	if(a.first != b.first)
		return a.first > b.first;
	return a.second < b.second;
}
static void MOH_PrintUnknownSummary() {
	std::vector<std::pair<int, std::string> > list;
	int total = 0;
	for(std::map<std::string, int>::iterator it = moh_unknownCommands.begin(); it != moh_unknownCommands.end(); ++it) {
		list.push_back(std::pair<int, std::string>(it->second, it->first));
		total += it->second;
	}
	std::sort(list.begin(), list.end(), MOH_CompareCounts);
	g_core->Print("MoHScript: unsupported commands: %i distinct, %i calls\n", (int)list.size(), total);
	for(size_t i = 0; i < list.size(); i++)
		g_core->Print("  %6i  %s\n", list[i].first, list[i].second.c_str());
	MOHVM_PrintMissingTargetNames();
}
static void MOH_UnknownCommands_f() {
	if(moh_bActive == false) {
		g_core->Print("MoHScript: no level script running\n");
		return;
	}
	MOH_PrintUnknownSummary();
}
static void MOH_Threads_f() {
	if(moh_bActive == false) {
		g_core->Print("MoHScript: no level script running\n");
		return;
	}
	MOHVM_PrintThreads();
}
static aCmd_c scr_unknownCommandsCmd("scr_unknownCommands", MOH_UnknownCommands_f);
static aCmd_c scr_threadsCmd("scr_threads", MOH_Threads_f);

//
// sounds: MoHAA plays aliases defined in ubersound/*.scr ("alias <name> <file> soundparms ...")
//
static void MOH_LoadSoundAliases(const char *fileName) {
	void *buf = 0;
	long len = g_vfs->FS_ReadFile(fileName, &buf);
	if(len <= 0 || buf == 0)
		return;
	std::string text((const char*)buf, len);
	g_vfs->FS_FreeFile(buf);
	int count = 0;
	size_t start = 0;
	while(start < text.size()) {
		size_t end = text.find('\n', start);
		if(end == std::string::npos)
			end = text.size();
		std::string line = text.substr(start, end - start);
		start = end + 1;
		// tokens: alias name file
		std::vector<std::string> toks;
		size_t p = 0;
		while(p < line.size() && toks.size() < 3) {
			while(p < line.size() && (line[p] == ' ' || line[p] == '\t' || line[p] == '\r'))
				p++;
			if(p >= line.size())
				break;
			if(line[p] == '/' && p + 1 < line.size() && line[p + 1] == '/')
				break;
			std::string tok;
			if(line[p] == '"') {
				p++;
				while(p < line.size() && line[p] != '"')
					tok += line[p++];
				p++;
			} else {
				while(p < line.size() && line[p] != ' ' && line[p] != '\t' && line[p] != '\r')
					tok += line[p++];
			}
			toks.push_back(tok);
		}
		if(toks.size() < 3)
			continue;
		MOH_ToLower(toks[0]);
		if(toks[0] != "alias" && toks[0] != "aliascache")
			continue;
		MOH_ToLower(toks[1]);
		if(moh_soundAliases.find(toks[1]) == moh_soundAliases.end()) {
			moh_soundAliases[toks[1]] = toks[2];
			count++;
		}
	}
	g_core->Print("MoHScript: %i sound aliases from %s\n", count, fileName);
}
const char *MOH_ResolveSound(const char *aliasOrFile) {
	if(aliasOrFile == 0 || aliasOrFile[0] == 0)
		return 0;
	if(strchr(aliasOrFile, '.'))
		return aliasOrFile;
	std::string l = aliasOrFile;
	MOH_ToLower(l);
	std::map<std::string, std::string>::iterator it = moh_soundAliases.find(l);
	if(it == moh_soundAliases.end()) {
		// random variants are numbered ("name1", "name2", ...)
		it = moh_soundAliases.find(l + "1");
		if(it == moh_soundAliases.end())
			return 0;
	}
	return it->second.c_str();
}
static u32 MOH_ReadLE32(const unsigned char *p) {
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((u32)p[3] << 24);
}
int MOH_GetSoundDurationMs(const char *fileName) {
	std::string key = fileName;
	MOH_ToLower(key);
	std::map<std::string, int>::iterator it = moh_soundDurations.find(key);
	if(it != moh_soundDurations.end())
		return it->second;
	int ms = 0;
	fileHandle_t f = 0;
	int fileLen = g_vfs->FS_FOpenFile(fileName, &f, FS_READ);
	if(f && fileLen > 12) {
		unsigned char header[4096];
		int len = fileLen < (int)sizeof(header) ? fileLen : (int)sizeof(header);
		len = g_vfs->FS_Read(header, len, f);
		if(len > 12 && !memcmp(header, "RIFF", 4) && !memcmp(header + 8, "WAVE", 4)) {
			u32 byteRate = 0;
			u32 dataSize = 0;
			int pos = 12;
			while(pos + 8 <= len) {
				u32 chunkSize = MOH_ReadLE32(header + pos + 4);
				if(!memcmp(header + pos, "fmt ", 4) && pos + 20 <= len) {
					byteRate = MOH_ReadLE32(header + pos + 16);
				} else if(!memcmp(header + pos, "data", 4)) {
					dataSize = chunkSize;
					break;
				}
				pos += 8 + chunkSize + (chunkSize & 1);
			}
			if(byteRate)
				ms = (int)((double)dataSize * 1000.0 / (double)byteRate);
		}
	}
	if(f)
		g_vfs->FS_FCloseFile(f);
	moh_soundDurations[key] = ms;
	return ms;
}

//
// game hooks
//
static void MOH_FreeScripts() {
	for(size_t i = 0; i < moh_scripts.size(); i++)
		delete moh_scripts[i];
	moh_scripts.clear();
	moh_scriptIndex.clear();
	moh_unknownCommands.clear();
	moh_soundAliases.clear();
	moh_soundDurations.clear();
	moh_bActive = false;
	moh_bSpawnSent = false;
}
static void MOH_FreeAll() {
	MOHVM_Shutdown();
	MOH_FreeScripts();
}

void G_MohScript_Init(const char *mapName) {
	// entity variables from map keys are kept (they are set before this)
	MOH_FreeScripts();
	if(g_scr_disable.getInt())
		return;
	std::string fileName = "maps/";
	fileName += mapName;
	fileName += ".scr";
	if(g_vfs->FS_FileExists(fileName.c_str()) == false)
		return;
	MOHVM_Init();
	MOH_LoadSoundAliases("ubersound/ubersound.scr");
	MOH_LoadSoundAliases("ubersound/uberdialog.scr");
	mohScriptFile_c *s = MOH_LoadScript(fileName.c_str());
	if(s == 0)
		return;
	moh_bActive = true;
	g_core->Print("MoHScript: starting main thread of %s\n", s->name.c_str());
	mohValue_c self;
	MOHVM_StartThread(s, 0, self, 0, 0, "");
	// map entities are spawned already
	g_core->Print("MoHScript: level prespawn (%i threads)\n", MOHVM_GetNumThreads());
	MOHVM_LevelEvent("prespawn");
	MOHVM_RunReady();
	g_core->Print("MoHScript: init done, %i threads waiting\n", MOHVM_GetNumThreads());
}
void G_MohScript_Shutdown() {
	if(moh_bActive) {
		g_core->Print("MoHScript: shutdown, %i threads still waiting\n", MOHVM_GetNumThreads());
		MOH_PrintUnknownSummary();
	}
	MOH_FreeAll();
}
void G_MohScript_RunFrame() {
	if(moh_bActive == false)
		return;
	MOHVM_RunFrame();
}
void G_MohScript_OnPlayerSpawn(BaseEntity *player) {
	if(moh_bActive == false || moh_bSpawnSent)
		return;
	moh_bSpawnSent = true;
	// waiting threads continue on the next frame
	g_core->Print("MoHScript: level spawn (player %i spawned)\n", player ? (int)player->getEntNum() : -1);
	MOHVM_LevelEvent("spawn");
}
void G_MohScript_EntityEvent(BaseEntity *ent, const char *eventName) {
	if(moh_bActive == false || ent == 0)
		return;
	MOHVM_EntityEvent(ent, eventName);
	if(!_stricmp(eventName, "trigger") && moh_scripts.size()) {
		// "setthread" key of triggers: run that label of the level script with the trigger as self
		mohValue_c label;
		if(MOHVM_GetEntityVar(ent, "setthread", label) && label.toString().size()) {
			mohScriptFile_c *levelScript = moh_scripts[0];
			int pos = levelScript->findLabel(label.toString().c_str());
			if(pos < 0) {
				g_core->RedWarning("MoHScript: setthread label '%s' not found in %s\n", label.toString().c_str(), levelScript->name.c_str());
			} else {
				mohValue_c self;
				self.setEntity(ent);
				MOHVM_QueueThread(levelScript, pos, self, label.toString().c_str());
			}
		}
	}
}
void G_MohScript_SetEntityKey(BaseEntity *ent, const char *key, const char *value) {
	// called while map entities spawn, before G_MohScript_Init
	if(ent == 0 || key == 0 || key[0] == 0 || key[1] == 0 || value == 0)
		return;
	mohValue_c v;
	if(key[0] == '#') {
		if(strchr(value, '.'))
			v.setFloat((float)atof(value));
		else
			v.setInt(atoi(value));
	} else {
		v.setString(value);
	}
	MOHVM_SetEntityVar(ent, key + 1, v);
}
