/*
============================================================================
Copyright (C) 2012-2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// dx10_local.h - DirectX 10 backend local declarations (zero D3DX10 dependency)
#ifndef __DX10_LOCAL_H__
#define __DX10_LOCAL_H__

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d10.h>
#include <dxgi.h>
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

extern ID3D10Device *g_d3d10Dev;
extern vfsAPI_s *g_vfs;
extern coreAPI_s *g_core;

extern const D3D10_INPUT_ELEMENT_DESC g_dx10Vert3DLayout[];
extern const u32 g_dx10Vert3DLayoutCount;

extern const D3D10_INPUT_ELEMENT_DESC g_dx10Vert2DLayout[];
extern const u32 g_dx10Vert2DLayoutCount;

extern const D3D10_INPUT_ELEMENT_DESC g_dx10VertShadowLayout[];
extern const u32 g_dx10VertShadowLayoutCount;

#endif // __DX10_LOCAL_H__
