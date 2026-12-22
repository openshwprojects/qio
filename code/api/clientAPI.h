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
// clientAPI.h - client core API

#ifndef __CLIENTAPI_H__
#define __CLIENTAPI_H__

#include "iFaceBase.h"

#define CLIENT_API_IDENTSTR "ClientAPI0001"

struct clAPI_s : public iFaceBase_i {
	void (*GetGameState)( struct gameState_s *gamestate );
	void (*GetCurrentSnapshotNumber)( int *snapshotNumber, int *serverTime );
	bool (*GetSnapshot)( int snapshotNumber, struct snapshot_t *snapshot );
	bool (*GetServerCommand)( int serverCommandNumber );
	int (*GetCurrentCmdNumber)();
	bool (*GetUserCmd)( int cmdNumber, struct userCmd_s *ucmd );
	// input & key-binding access
	bool (*Key_IsDown)(int keyCode);
	const char *(*Key_KeynumToString)(int keynum);
	const char *(*Key_GetBinding)(int keynum);
	void (*Key_SetBinding)(int keynum, const char *binding);
	bool (*IsInGame)();
};

extern clAPI_s *g_client;

#endif // __CLIENTAPI_H__
