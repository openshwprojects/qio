// Compiles the cache initialization and lookup extracted from rf_bsp.cpp.
// Registration is a deterministic double; pointer results and first-use order
// are compared against the previous register-on-every-surface behavior.
#include <assert.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <shared/array.h>

struct mtrAPI_i { std::string name; };
struct q3BSPMaterial_s { char shader[64]; int flags, contents; };
struct q3Surface_s { int materialNum; };
struct lump_s { u32 fileLen; };

struct TestMaterials {
	std::map<std::string, mtrAPI_i> objects;
	std::vector<std::string> calls, firstUse;
	std::set<std::string> seen;
	mtrAPI_i *registerMaterial(const char *name) {
		calls.push_back(name);
		std::string key = name;
		std::transform(key.begin(),key.end(),key.begin(),tolower);
		if(seen.insert(key).second) firstUse.push_back(key);
		objects[key].name = key;
		return &objects[key];
	}
	void resetCalls() { calls.clear(); firstUse.clear(); seen.clear(); }
};
static TestMaterials testMaterials;
static TestMaterials *g_ms = &testMaterials;

static std::vector<mtrAPI_i*> RunCached(const byte *materials, u32 count,
	u32 sizeofMat, const std::vector<int> &indexes) {
	const lump_s ml = { count * sizeofMat };
// QIO_BSP_MATERIAL_CACHE_INITIALIZATION
	std::vector<mtrAPI_i*> output;
	for(size_t i = 0; i < indexes.size(); ++i) {
		const q3Surface_s surface = { indexes[i] };
		const q3Surface_s *sf = &surface;
// QIO_BSP_MATERIAL_CACHE_LOOKUP
		output.push_back(mat);
	}
	return output;
}

static void Verify(const char *label, const byte *materials, u32 count,
	u32 stride, const std::vector<int> &indexes) {
	testMaterials.resetCalls();
	std::vector<mtrAPI_i*> expected;
	std::vector<std::string> expectedCalls;
	std::set<int> usedSlots;
	for(size_t i = 0; i < indexes.size(); ++i) {
		const char *name = (const char *)(materials + stride * indexes[i]);
		expected.push_back(g_ms->registerMaterial(name));
		if(u32(indexes[i]) >= count || usedSlots.insert(indexes[i]).second)
			expectedCalls.push_back(name);
	}
	const std::vector<std::string> expectedFirstUse = testMaterials.firstUse;
	testMaterials.resetCalls();
	assert(RunCached(materials,count,stride,indexes) == expected);
	assert(testMaterials.calls == expectedCalls);
	assert(testMaterials.firstUse == expectedFirstUse);
	// A new load must register its own slots again; no pointers escape the cache.
	testMaterials.resetCalls();
	assert(RunCached(materials,count,stride,indexes) == expected);
	assert(testMaterials.calls == expectedCalls);
	assert(testMaterials.firstUse == expectedFirstUse);
	printf("PASS %s: %u surfaces, %u registration calls\n",label,
		(unsigned)indexes.size(),(unsigned)expectedCalls.size());
}

static void Synthetic() {
	const int sequence[] = { 2, 0, 2, 1, 0, 3, 1, 2, 3 };
	const std::vector<int> indexes(sequence,sequence + 9);
	const u32 strides[] = { 72, 76, 140 };
	for(size_t j = 0; j < 3; ++j) {
		std::vector<byte> records(strides[j] * 5,0);
		strcpy((char *)&records[0],"textures/first");
		strcpy((char *)&records[strides[j]],"textures/second");
		strcpy((char *)&records[strides[j]*2],"textures/third");
		strcpy((char *)&records[strides[j]*3],"TEXTURES/FIRST");
		strcpy((char *)&records[strides[j]*4],"unused");
		Verify("synthetic stride/alias/order",&records[0],5,strides[j],indexes);
		Verify("empty surface list",&records[0],5,strides[j],std::vector<int>());
		// Safely padded storage exercises the existing registration fallback for
		// out-of-range slots without allowing the new cache to index out of bounds.
		const int fallback[] = { 1, 1, 2, 1 };
		Verify("out-of-range fallback",&records[strides[j]],1,strides[j],
			std::vector<int>(fallback,fallback + 4));
	}
}

static void MapFixture(const char *path) {
	FILE *file = fopen(path,"rb");
	assert(file);
	char magic[8];
	u32 counts[2];
	assert(fread(magic,1,8,file) == 8 && !memcmp(magic,"QIOMAT1\0",8));
	assert(fread(counts,sizeof(u32),2,file) == 2 && counts[0]);
	std::vector<byte> materials(counts[0]*72);
	std::vector<int> indexes(counts[1]);
	assert(fread(&materials[0],72,counts[0],file) == counts[0]);
	if(counts[1]) assert(fread(&indexes[0],sizeof(int),counts[1],file) == counts[1]);
	assert(fgetc(file) == EOF);
	fclose(file);
	Verify(path,&materials[0],counts[0],72,indexes);
}

int main(int argc, char **argv) {
	Synthetic();
	for(int i = 1; i < argc; ++i) MapFixture(argv[i]);
	return 0;
}
