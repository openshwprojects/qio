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
// mohScript.h - Medal of Honor: Allied Assault "Morpheus" .scr level scripts
#ifndef __MOHSCRIPT_H__
#define __MOHSCRIPT_H__

// loads maps/<mapName>.scr (if present) and starts its main thread;
// call after the map entities are spawned ("level waittill prespawn" continues here)
void G_MohScript_Init(const char *mapName);
// prints the unsupported command summary and frees all threads and scripts
void G_MohScript_Shutdown();
// runs script threads (called once per game frame)
void G_MohScript_RunFrame();
// first player spawn continues "level waittill spawn"
void G_MohScript_OnPlayerSpawn(class BaseEntity *player);
// entity event ("trigger", "death", ...) for threads in "$ent waittill <event>"
void G_MohScript_EntityEvent(class BaseEntity *ent, const char *eventName);
// map keys "#name" (number) and "$name" (string) become script variables of the entity ("self.name")
void G_MohScript_SetEntityKey(class BaseEntity *ent, const char *key, const char *value);

#endif // __MOHSCRIPT_H__
