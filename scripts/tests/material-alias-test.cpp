// Compile the production texture-registration implementation with small
// image/backend doubles; no OpenGL context or image decoder is needed.
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include <shared/textureWrapMode.h>
#include <api/textureAPI.h>

#define __RB_API_H__
#define __IMGAPI_H__
#define __COREAPI_H__
#define QIO_STARTUP_PROFILE_H
#define QIO_PROFILE_SCOPE(name, clock)
#define QIO_PROFILE_CALL(name, clock, expression) do { expression; } while(0)
static bool QioProfileEnabled() { return false; }
static bool TestAliasesCleared();
static const char *va(const char *format, ...) {
	static char text[1024];
	va_list args;
	va_start(args,format);
	vsprintf(text,format,args);
	va_end(args);
	return text;
}
struct TestBackend {
	unsigned int uploads, frees, nextHandle;
	std::vector<unsigned int> freedHandles;
	TestBackend() : uploads(0), frees(0), nextHandle(0) {}
	void uploadTextureRGBA(textureAPI_i *out, const byte *, u32 w, u32 h) {
		++uploads;
		out->setInternalHandleU32(++nextHandle);
		out->setWidth(w);
		out->setHeight(h);
	}
	void uploadLightmap(textureAPI_i *out, const byte *data, u32 w, u32 h, bool) {
		uploadTextureRGBA(out,data,w,h);
	}
	void freeTextureData(textureAPI_i *texture) {
		assert(TestAliasesCleared());
		u32 handle = texture->getInternalHandleU32();
		for(size_t i = 0; i < freedHandles.size(); ++i) {
			assert(freedHandles[i] != handle);
		}
		freedHandles.push_back(handle);
		++frees;
	}
	bool readTextureDataRGBA(textureAPI_i *, byte *) { return true; }
	bool setTextureDataRGBA(textureAPI_i *, byte *) { return true; }
} testBackend;
static TestBackend *rb = &testBackend;
struct TestImages {
	unsigned int loads, frees;
	bool missingAvailable;
	byte defaultPixels[4];
	char resolved[256];
	TestImages() : loads(0), frees(0), missingAvailable(false) {}
	void getDefaultImage(byte **data, u32 *w, u32 *h) {
		*data = defaultPixels;
		*w = *h = 1;
	}
	const char *loadImage(const char *name, byte **data, u32 *w, u32 *h) {
		++loads;
		*data = 0;
		if(!_stricmp(name,"textures/missing.tga") && !missingAvailable) {
			return 0;
		}
		strcpy(resolved,name);
		if(!_stricmp(name,"textures/fire.tga") || !_stricmp(name,"textures/fire.jpg")) {
			strcpy(resolved,"textures/fire.png");
		}
		*data = new byte[4];
		*w = *h = 1;
		return resolved;
	}
	void freeImageData(byte *data) {
		assert(data != defaultPixels);
		delete[] data;
		++frees;
	}
} testImages;
static TestImages *g_img = &testImages;
struct TestCore {
	void Print(const char *, ...) {}
	void RedWarning(const char *, ...) {}
} testCore;
static TestCore *g_core = &testCore;

#include <materialSystem/mat_textures.cpp>

static bool TestAliasesCleared() { return mat_textureAliases.size() == 0; }

int main() {
	textureAPI_i *repeat = MAT_RegisterTexture("textures/fire.tga",TWM_REPEAT);
	assert(!_stricmp(repeat->getName(),"textures/fire.png"));
	assert(MAT_RegisterTexture("textures/fire.tga",TWM_REPEAT) == repeat);
	assert(MAT_RegisterTexture("TEXTURES/FIRE.TGA",TWM_REPEAT) == repeat);
	assert(MAT_RegisterTexture("textures/fire.png",TWM_REPEAT) == repeat);
	assert(testImages.loads == 1 && testBackend.uploads == 1);
	assert(MAT_RegisterTexture("textures/fire.jpg",TWM_REPEAT) == repeat);
	assert(testImages.loads == 2 && testImages.frees == 2 && testBackend.uploads == 1);
	assert(MAT_RegisterTexture("textures/fire.jpg",TWM_REPEAT) == repeat);
	assert(testImages.loads == 2);

	textureAPI_i *clamp = MAT_RegisterTexture("textures/fire.tga",TWM_CLAMP);
	textureAPI_i *edge = MAT_RegisterTexture("textures/fire.png",TWM_CLAMP_TO_EDGE);
	assert(repeat != clamp && repeat != edge && clamp != edge);
	assert(repeat->getWrapMode() == TWM_REPEAT);
	assert(clamp->getWrapMode() == TWM_CLAMP);
	assert(edge->getWrapMode() == TWM_CLAMP_TO_EDGE);
	assert(testBackend.uploads == 3);
	assert(MAT_RegisterTexture("textures/fire.png",TWM_CLAMP) == clamp);
	assert(MAT_RegisterTexture("textures/fire.tga",TWM_REPEAT) == repeat);
	assert(MAT_RegisterTexture("textures/fire.tga",TWM_CLAMP_TO_EDGE) == edge);
	unsigned int loads = testImages.loads;
	assert(MAT_RegisterTexture("textures/fire.tga",TWM_CLAMP_TO_EDGE) == edge);
	assert(testImages.loads == loads && testBackend.uploads == 3);
	byte pixels[4] = { 0, 0, 0, 255 };
	assert(MAT_CreateTexture("textures/fire.png",pixels,1,1,4) == repeat);

	// Canonical lookup must respect wrap mode even if CLAMP was registered first.
	textureAPI_i *clampFirst = MAT_RegisterTexture("textures/generated.png",TWM_CLAMP);
	textureAPI_i *created = MAT_CreateTexture("textures/generated.png",pixels,1,1,4);
	assert(created != clampFirst && created->getWrapMode() == TWM_REPEAT);
	assert(MAT_RegisterTexture("textures/generated.png",TWM_CLAMP) == clampFirst);
	assert(MAT_RegisterTexture("textures/generated.png",TWM_REPEAT) == created);
	assert(MAT_CreateTexture("textures/generated.png",pixels,1,1,4) == created);

	// Failure does not create an alias: retries still consult the image module.
	loads = testImages.loads;
	textureAPI_i *fallback = MAT_RegisterTexture("textures/missing.tga",TWM_REPEAT);
	assert(MAT_RegisterTexture("textures/missing.tga",TWM_REPEAT) == fallback);
	assert(testImages.loads == loads + 2);
	testImages.missingAvailable = true;
	assert(MAT_RegisterTexture("textures/missing.tga",TWM_REPEAT) != fallback);
	assert(testImages.loads == loads + 3);
	assert(!strcmp(repeat->getName(),"textures/fire.png"));

	g_img = 0;
	assert(MAT_RegisterTexture("textures/later.png",TWM_REPEAT) == fallback);
	g_img = &testImages;
	assert(MAT_RegisterTexture("textures/later.png",TWM_REPEAT) != fallback);

	// The hash deliberately ignores extensions; distinct real files stay distinct.
	textureAPI_i *actualTga = MAT_RegisterTexture("textures/different.tga",TWM_REPEAT);
	textureAPI_i *actualPng = MAT_RegisterTexture("textures/different.png",TWM_REPEAT);
	assert(actualTga != actualPng);
	assert(MAT_RegisterTexture("textures/different.tga",TWM_REPEAT) == actualTga);
	assert(MAT_RegisterTexture("textures/different.png",TWM_REPEAT) == actualPng);

	u32 oldHandle = repeat->getInternalHandleU32();
	MAT_FreeAllTextures();
	assert(mat_textures.size() == 0 && TestAliasesCleared() && mat_defaultTexture == 0);
	assert(testBackend.frees == testBackend.uploads);
	loads = testImages.loads;
	textureAPI_i *reloaded = MAT_RegisterTexture("textures/fire.tga",TWM_REPEAT);
	assert(testImages.loads == loads + 1);
	assert(reloaded->getInternalHandleU32() != oldHandle);
	assert(MAT_RegisterTexture("textures/fire.png",TWM_REPEAT) == reloaded);
	MAT_FreeAllTextures();
	MAT_FreeAllTextures();
	assert(testBackend.frees == testBackend.uploads);
	puts("material aliases: PASS (reuse, canonical names, wrap separation, retry, lifetime)");
	return 0;
}
