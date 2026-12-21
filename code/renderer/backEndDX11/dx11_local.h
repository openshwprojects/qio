/*
============================================================================
Copyright (C) 2026 Qio Project

This file is part of Qio source code.
============================================================================
*/
// dx11_local.h - DirectX 11 backend local declarations (zero D3DX11 dependency)
#ifndef __DX11_LOCAL_H__
#define __DX11_LOCAL_H__

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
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

extern ID3D11Device *g_d3d11Dev;
extern ID3D11DeviceContext *g_d3d11Ctx;
extern D3D_FEATURE_LEVEL g_d3d11FeatureLevel;
extern vfsAPI_s *g_vfs;
extern coreAPI_s *g_core;

extern const D3D11_INPUT_ELEMENT_DESC g_dx11Vert3DLayout[];
extern const u32 g_dx11Vert3DLayoutCount;

extern const D3D11_INPUT_ELEMENT_DESC g_dx11Vert2DLayout[];
extern const u32 g_dx11Vert2DLayoutCount;

extern const D3D11_INPUT_ELEMENT_DESC g_dx11VertShadowLayout[];
extern const u32 g_dx11VertShadowLayoutCount;

#endif // __DX11_LOCAL_H__
