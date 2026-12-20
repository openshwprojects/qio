// Compile production texture registration and image-script parsing with small
// image/backend doubles; no OpenGL context or image decoder is needed.
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include <shared/textureWrapMode.h>
#include <api/textureAPI.h>

#define __RB_API_H__
#define __IMGAPI_H__
#define __COREAPI_H__
#define __VFSAPI_H__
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
	std::vector< std::vector<byte> > uploadedPixels;
	TestBackend() : uploads(0), frees(0), nextHandle(0) {}
	void uploadTextureRGBA(textureAPI_i *out, const byte *data, u32 w, u32 h) {
		++uploads;
		uploadedPixels.push_back(std::vector<byte>(data,data + w*h*4));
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
	bool readTextureDataRGBA(textureAPI_i *texture, byte *data) {
		const std::vector<byte> &pixels = uploadedPixels[texture->getInternalHandleU32()-1];
		memcpy(data,&pixels[0],pixels.size());
		return true;
	}
	bool setTextureDataRGBA(textureAPI_i *, byte *) { return true; }
} testBackend;
static TestBackend *rb = &testBackend;
struct TestImages {
	unsigned int loads, frees;
	bool missingAvailable;
	byte defaultPixels[4];
	char resolved[256];
	std::vector<std::string> loadNames;
	TestImages() : loads(0), frees(0), missingAvailable(false) {
		memset(defaultPixels,255,sizeof(defaultPixels));
	}
	void getDefaultImage(byte **data, u32 *w, u32 *h) {
		*data = defaultPixels;
		*w = *h = 1;
	}
	const char *loadImage(const char *name, byte **data, u32 *w, u32 *h) {
		++loads;
		loadNames.push_back(name);
		*data = 0;
		if((!_stricmp(name,"textures/missing.tga") || !_stricmp(name,"textures/missing-script.tga")) && !missingAvailable) {
			return 0;
		}
		if(!_stricmp(name,"textures/office(32")) {
			return 0;
		}
		strcpy(resolved,name);
		if(!_stricmp(name,"textures/fire.tga") || !_stricmp(name,"textures/fire.jpg")) {
			strcpy(resolved,"textures/fire.png");
		}
		*data = new byte[4];
		const byte firstPixels[4] = { 10, 20, 30, 40 };
		const byte secondPixels[4] = { 1, 2, 3, 4 };
		const byte normalPixels[4] = { 128, 128, 255, 255 };
		memcpy(*data,firstPixels,4);
		if(!_stricmp(name,"textures/second.tga")) {
			memcpy(*data,secondPixels,4);
		} else if(!_stricmp(name,"textures/normal.tga")) {
			memcpy(*data,normalPixels,4);
		}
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
struct TestVFS {
	int FS_ReadFile(const char *, void **data) { *data = 0; return -1; }
	void FS_FreeFile(void *data) { free(data); }
} testVFS;
static TestVFS *g_vfs = &testVFS;

#include <materialSystem/mat_textures.cpp>
#include <shared/parser.cpp>
#include <math/vec3.cpp>
#include <materialSystem/mat_texturesScript.cpp>

static bool TestAliasesCleared() { return mat_textureAliases.size() == 0; }

static textureAPI_i *TestParseImage(const char *source, const char *suffix = " nextStage") {
	parser_c parser(source);
	textureAPI_i *result = MAT_ParseImageScript(parser);
	assert(result);
	// Hits and misses must leave the following material directive untouched.
	assert(!strcmp(parser.getCurDataPtr(),suffix));
	return result;
}
static void TestPixels(textureAPI_i *texture, byte r, byte g, byte b, byte a) {
	assert(texture->getWidth() == 1 && texture->getHeight() == 1);
	byte actual[4];
	texture->readTextureDataRGBA(actual);
	const byte expected[4] = { r, g, b, a };
	assert(!memcmp(actual,expected,sizeof(expected)));
}
static void TestImageScriptCache() {
	unsigned int loads = testImages.loads;
	unsigned int uploads = testBackend.uploads;
	textureAPI_i *plain = TestParseImage("textures/sky.jpg nextStage");
	for(unsigned int i = 1; i < 8; ++i) {
		assert(TestParseImage("textures/sky.jpg nextStage") == plain);
	}
	assert(testImages.loads == loads+1 && testBackend.uploads == uploads+1);
	assert(TestParseImage("TEXTURES/SKY.JPG nextStage") == plain);
	assert(testImages.loads == loads+1);
	TestPixels(plain,10,20,30,40);
	// Delimiters are intentionally not consumed by a top-level literal.
	assert(TestParseImage("textures/sky.jpg,nextStage",",nextStage") == plain);
	assert(TestParseImage("textures/sky.jpg)nextStage",")nextStage") == plain);
	assert(testImages.loads == loads+1);

	// The texture name is the original source span, including leading comments
	// and whitespace. The early lookup must use exactly the same key as creation.
	const char *spacedSource = " \t/* image */ textures/spaced.jpg nextStage";
	textureAPI_i *spaced = TestParseImage(spacedSource);
	assert(!strcmp(spaced->getName()," \t/* image */ textures/spaced.jpg"));
	loads = testImages.loads;
	assert(TestParseImage(spacedSource) == spaced);
	assert(testImages.loads == loads);
	assert(TestParseImage("textures/spaced.jpg nextStage") != spaced);

	// Quoted literals retain their registration path and extension aliases.
	textureAPI_i *resolved = MAT_RegisterTexture("textures/fire.tga",TWM_REPEAT);
	loads = testImages.loads;
	assert(TestParseImage("textures/fire.tga nextStage") == resolved);
	assert(TestParseImage("textures/fire.png nextStage") == resolved);
	assert(TestParseImage("\"textures/fire.tga\" nextStage") == resolved);
	assert(testImages.loads == loads);
	textureAPI_i *quotedColor = TestParseImage("\"(1 1 1)\" nextStage");
	loads = testImages.loads;
	assert(TestParseImage("\"(1 1 1)\" nextStage") == quotedColor);
	assert(testImages.loads == loads);

	textureAPI_i *clamped = MAT_RegisterTexture("textures/script-wrap.jpg",TWM_CLAMP);
	loads = testImages.loads;
	textureAPI_i *repeated = TestParseImage("textures/script-wrap.jpg nextStage");
	assert(repeated != clamped && repeated->getWrapMode() == TWM_REPEAT);
	assert(testImages.loads == loads+1);
	assert(TestParseImage("textures/script-wrap.jpg nextStage") == repeated);
	assert(testImages.loads == loads+1);
	assert(MAT_RegisterTexture("textures/script-wrap.jpg",TWM_CLAMP) == clamped);

	// Cache entries for operands must never suppress image data needed by a
	// transform. Verify actual output bytes from the production operations.
	textureAPI_i *first = TestParseImage("textures/first.tga nextStage");
	TestParseImage("textures/second.tga nextStage");
	loads = testImages.loads;
	textureAPI_i *composite = TestParseImage("add(invertColor(textures/first.tga),makeintensity(textures/second.tga)) nextStage");
	assert(testImages.loads == loads+2);
	TestPixels(composite,246,236,226,41);
	TestPixels(first,10,20,30,40);
	assert(TestParseImage("add(invertColor(textures/first.tga),makeintensity(textures/second.tga)) nextStage") == composite);
	assert(testImages.loads == loads+4);
	TestPixels(TestParseImage("makealpha(invert(textures/first.tga)) nextStage"),255,255,255,235);
	TestPixels(TestParseImage("heightmap(textures/first.tga,6) nextStage"),128,128,255,255);
	TestPixels(TestParseImage("addnormals(textures/normal.tga,textures/normal.tga) nextStage"),128,128,255,255);

	// Failed literals are not negatively cached: a later successful load wins.
	testImages.missingAvailable = false;
	loads = testImages.loads;
	textureAPI_i *fallback = TestParseImage("textures/missing-script.tga nextStage");
	assert(TestParseImage("textures/missing-script.tga nextStage") == fallback);
	assert(testImages.loads == loads+4); // image-script attempt and registration fallback
	testImages.missingAvailable = true;
	textureAPI_i *available = TestParseImage("textures/missing-script.tga nextStage");
	assert(available != fallback && testImages.loads == loads+5);
	assert(TestParseImage("textures/missing-script.tga nextStage") == available);
	assert(testImages.loads == loads+5);

	// The existing unquoted filename-parenthesis fallback must still consume
	// the rest of the filename, then reuse the full filename's cached texture.
	loads = testImages.loads;
	textureAPI_i *office = TestParseImage("textures/office(32).tga nextStage");
	assert(!strcmp(office->getName(),"textures/office(32).tga"));
	assert(testImages.loads == loads+2);
	assert(testImages.loadNames[loads] == "textures/office(32");
	assert(testImages.loadNames[loads+1] == "textures/office(32).tga");
	assert(TestParseImage("textures/office(32).tga nextStage") == office);
	assert(testImages.loads == loads+3);
	assert(TestParseImage("\"textures/office(32).tga\" nextStage") == office);
	assert(testImages.loads == loads+3);

	u32 oldHandle = plain->getInternalHandleU32();
	MAT_FreeAllTextures();
	assert(TestAliasesCleared() && testBackend.frees == testBackend.uploads);
	loads = testImages.loads;
	textureAPI_i *reloaded = TestParseImage("textures/sky.jpg nextStage");
	assert(reloaded->getInternalHandleU32() != oldHandle);
	assert(testImages.loads == loads+1);
	assert(TestParseImage("textures/sky.jpg nextStage") == reloaded);
	assert(testImages.loads == loads+1);
	MAT_FreeAllTextures();
	assert(testBackend.frees == testBackend.uploads);
	puts("image scripts: PASS (one decode, exact parser suffix/key, transforms, aliases, wrap, retry, fallback, lifetime)");
}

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
	TestImageScriptCache();
	return 0;
}
