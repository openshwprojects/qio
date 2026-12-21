#ifndef __SKEL_LOCAL_H__
#define __SKEL_LOCAL_H__

#include <shared/typedefs.h>
#include <shared/skelUtils.h>
#include <shared/array.h>
#include <shared/str.h>

class skelSurfIMPL_c;
struct mdsHeader_t;

u32 SK_RegisterString(const char *s);
const char *SK_GetString(u32 idx);

bool SK_ParseSkinSurfaceMap(const char *modelFileName, arraySTD_c<str> &outSurfNames, arraySTD_c<str> &outMatNames);
void SK_ApplyDefaultSkinMaterials(const char *modelFileName, arraySTD_c<skelSurfIMPL_c> &surfs);
void SK_PrecalcSurfaceTBN(arraySTD_c<skelSurfIMPL_c> &surfs, const boneOrArray_c &baseFrameABS, bool keepExistingLocalNormals);
bool MDS_ValidateHeaderAndBuildBoneDefs(const byte *fileData, u32 fileLen, const char *fname, const mdsHeader_t *&outHeader, boneDefArray_c &outBones);
bool MDS_BuildFrameBonesABS(const mdsHeader_t *h, u32 fileLen, u32 frameNum, const boneDefArray_c &bones, boneOrArray_c &outFrameABS);

#endif // __SKEL_LOCAL_H__