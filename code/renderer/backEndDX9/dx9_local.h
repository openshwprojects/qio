/*
============================================================================
Copyright (C) 2012-2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// dx9_local.h - DirectX 9 backend local declarations (zero D3DX dependency)
#ifndef __DX9_LOCAL_H__
#define __DX9_LOCAL_H__

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif

#include <shared/array.h>
#include <shared/str.h>
#include <api/coreAPI.h>
#include <api/vfsAPI.h>

extern IDirect3D9 *pD3D;
extern IDirect3DDevice9 *pDev;
extern vfsAPI_s *g_vfs;
extern coreAPI_s *g_core;

#endif // __DX9_LOCAL_H__
