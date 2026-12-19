// Tests the production archive index with the bundled ZIP reader and checksum.
// The runner inserts those production functions; this file supplies fixtures.
#include <assert.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include <zlib.h>
#include <common/unzip.h>

typedef unsigned char byte;
typedef unsigned int uint32_t;
#define PATH_SEP '\\'
#define ERR_FATAL 0
#define QIO_PROFILE_SCOPE(name, clock)
// QIO_PK3_CONSTANTS
// QIO_PK3_TYPES

static int fs_checksumFeed;
static int LittleLong(int value) { return value; } // Windows x86 test runner.
static void Q_strncpyz(char *dest, const char *src, int size) {
	assert(size > 0);
	strncpy(dest,src,size - 1);
	dest[size - 1] = 0;
}
static char *Q_strlwr(char *text) {
	for(char *c = text; *c; ++c) { *c = (char)tolower((unsigned char)*c); }
	return text;
}
struct TestFatal {};
static char lastFatalMessage[1024];
static void Com_Error(int, const char *format, ...) {
	va_list args;
	va_start(args,format);
	_vsnprintf(lastFatalMessage,sizeof(lastFatalMessage),format,args);
	va_end(args);
	lastFatalMessage[sizeof(lastFatalMessage) - 1] = 0;
	throw TestFatal();
}

// QIO_PK3_CHECKSUM

static unsigned int infoCalls, firstCalls, nextCalls;
static int CountInfo(unzFile file, unz_file_info *info, char *name, uLong nameSize,
	void *extra, uLong extraSize, char *comment, uLong commentSize) {
	++infoCalls;
	return unzGetCurrentFileInfo(file,info,name,nameSize,extra,extraSize,comment,commentSize);
}
static int CountFirst(unzFile file) { ++firstCalls; return unzGoToFirstFile(file); }
static int CountNext(unzFile file) { ++nextCalls; return unzGoToNextFile(file); }
static unsigned int allocationCalls, failAllocationCall, liveAllocations, liveArchives;
static void *CountMalloc(size_t size) {
	++allocationCalls;
	if(failAllocationCall && allocationCalls == failAllocationCall) { return 0; }
	void *result = malloc(size);
	if(result) { ++liveAllocations; }
	return result;
}
static void CountFree(void *memory) {
	if(memory) { assert(liveAllocations); --liveAllocations; }
	free(memory);
}
static unzFile CountOpen(const char *path) {
	unzFile result = unzOpen(path);
	if(result) { ++liveArchives; }
	return result;
}
static int CountClose(unzFile file) {
	assert(liveArchives);
	--liveArchives;
	return unzClose(file);
}
#define unzGetCurrentFileInfo CountInfo
#define unzGoToFirstFile CountFirst
#define unzGoToNextFile CountNext
#define unzOpen CountOpen
#define unzClose CountClose
#define malloc CountMalloc
#define free CountFree
// QIO_PK3_IMPLEMENTATION
#undef unzGetCurrentFileInfo
#undef unzGoToFirstFile
#undef unzGoToNextFile
#undef unzOpen
#undef unzClose
#undef malloc
#undef free

struct Entry {
	std::string name, data;
	bool deflated;
	uLong crc, localOffset, directoryOffset, compressedSize;
	Entry(const std::string &n, const std::string &d, bool deflate = false)
		: name(n), data(d), deflated(deflate) {}
};
static void Put16(FILE *f, unsigned int value) {
	fputc(value & 255,f);
	fputc((value >> 8) & 255,f);
}
static void Put32(FILE *f, uLong value) {
	Put16(f,(unsigned int)(value & 65535));
	Put16(f,(unsigned int)(value >> 16));
}
static void PutString(FILE *f, const std::string &value) {
	assert(fwrite(value.data(),1,value.size(),f) == value.size());
}
static void WriteZip(const char *path, std::vector<Entry> &entries) {
	FILE *f = fopen(path,"wb");
	assert(f);
	// Nonzero EOCD offset also exercises a valid empty archive with this reader.
	fputs("QIO TEST",f);
	const unsigned int extraSize = 4;
	for(size_t i = 0; i < entries.size(); ++i) {
		Entry &entry = entries[i];
		assert(entry.data.size() < 65536 && entry.name.size() < 65536);
		entry.localOffset = (uLong)ftell(f);
		entry.crc = crc32(0,(const Bytef*)entry.data.data(),(uInt)entry.data.size());
		entry.compressedSize = (uLong)entry.data.size() + (entry.deflated ? 5 : 0);
		Put32(f,0x04034b50);
		Put16(f,20); Put16(f,0); Put16(f,entry.deflated ? 8 : 0);
		Put16(f,0); Put16(f,0); Put32(f,entry.crc);
		Put32(f,entry.compressedSize); Put32(f,(uLong)entry.data.size());
		Put16(f,(unsigned int)entry.name.size()); Put16(f,extraSize);
		PutString(f,entry.name); Put16(f,0xbeef); Put16(f,0);
		if(entry.deflated) {
			// One final uncompressed DEFLATE block, read by real zlib below.
			fputc(1,f); Put16(f,(unsigned int)entry.data.size());
			Put16(f,(unsigned int)entry.data.size() ^ 65535);
		}
		PutString(f,entry.data);
	}
	uLong directoryStart = (uLong)ftell(f);
	for(size_t i = 0; i < entries.size(); ++i) {
		Entry &entry = entries[i];
		entry.directoryOffset = (uLong)ftell(f);
		Put32(f,0x02014b50); Put16(f,20); Put16(f,20); Put16(f,0);
		Put16(f,entry.deflated ? 8 : 0); Put16(f,0); Put16(f,0);
		Put32(f,entry.crc); Put32(f,entry.compressedSize);
		Put32(f,(uLong)entry.data.size()); Put16(f,(unsigned int)entry.name.size());
		Put16(f,extraSize); Put16(f,3); Put16(f,0); Put16(f,0); Put32(f,0);
		Put32(f,entry.localOffset); PutString(f,entry.name);
		Put16(f,0xbeef); Put16(f,0); fputs("cmt",f);
	}
	uLong directorySize = (uLong)ftell(f) - directoryStart;
	Put32(f,0x06054b50); Put16(f,0); Put16(f,0);
	Put16(f,(unsigned int)entries.size()); Put16(f,(unsigned int)entries.size());
	Put32(f,directorySize); Put32(f,directoryStart); Put16(f,0);
	assert(!ferror(f));
	fclose(f);
}
static std::string Lower(const std::string &value) {
	std::string result = value;
	for(size_t i = 0; i < result.size(); ++i) { result[i] = (char)tolower((unsigned char)result[i]); }
	return result;
}
static void CheckIndex(const char *path, const std::vector<Entry> &entries, int feed) {
	fs_checksumFeed = feed;
	infoCalls = firstCalls = nextCalls = 0;
	pack_t *pack = FS_LoadZipFile(path,"fixture.pk3");
	assert(pack && pack->numfiles == (int)entries.size());
	assert(!strcmp(pack->pakFilename,path) && !strcmp(pack->pakBasename,"fixture"));
	assert(firstCalls == 1 && infoCalls == entries.size() && nextCalls == entries.size());
	std::vector<int> crcWords;
	crcWords.push_back(LittleLong(feed));
	for(size_t i = 0; i < entries.size(); ++i) {
		const Entry &expected = entries[i];
		fileInPack_t &actual = pack->buildBuffer[i];
		assert(Lower(expected.name) == actual.name);
		assert(actual.pos == expected.directoryOffset);
		assert(actual.len == expected.data.size());
		if(i) {
			assert(actual.name == pack->buildBuffer[i - 1].name + strlen(pack->buildBuffer[i - 1].name) + 1);
		}
		if(!expected.data.empty()) { crcWords.push_back(LittleLong(expected.crc)); }
		// Use the saved directory offset to read actual stored and deflated data.
		assert(unzSetOffset(pack->handle,actual.pos) == UNZ_OK);
		assert(unzOpenCurrentFile(pack->handle) == UNZ_OK);
		std::vector<char> decoded(expected.data.size() + 1);
		assert(unzReadCurrentFile(pack->handle,&decoded[0],(unsigned int)decoded.size()) == (int)expected.data.size());
		assert(!memcmp(&decoded[0],expected.data.data(),expected.data.size()));
		assert(unzCloseCurrentFile(pack->handle) == UNZ_OK); // validates stored CRC.
	}
	// Check every chain, not just distinct names: later duplicates must win.
	for(int bucket = 0; bucket < pack->hashSize; ++bucket) {
		fileInPack_t *actual = pack->hashTable[bucket];
		for(int i = (int)entries.size() - 1; i >= 0; --i) {
			if(FS_HashFileName(Lower(entries[i].name).c_str(),pack->hashSize) == bucket) {
				assert(actual == &pack->buildBuffer[i]);
				actual = actual->next;
			}
		}
		assert(!actual);
	}
	const void *nonemptyWords = crcWords.size() > 1 ? &crcWords[1] : &crcWords[0];
	int checksum = LittleLong(Com_BlockChecksum(nonemptyWords,(int)(crcWords.size() - 1) * sizeof(int)));
	int pureChecksum = LittleLong(Com_BlockChecksum(&crcWords[0],(int)crcWords.size() * sizeof(int)));
	assert(pack->checksum == checksum && pack->pure_checksum == pureChecksum);
	FS_FreePak(pack);
	assert(!liveAllocations && !liveArchives);
}
int main() {
	std::vector<Entry> entries;
	entries.push_back(Entry("Textures/FIRE.TGA","first"));
	entries.push_back(Entry("empty.dat",""));
	entries.push_back(Entry("textures/",""));
	entries.push_back(Entry("textures/fire.tga","last wins",true));
	entries.push_back(Entry("a.b",std::string("a\0b",3)));
	entries.push_back(Entry("a.c","collision",true));
	entries.push_back(Entry(std::string(MAX_QPATH,'x'),"max accepted path"));
	WriteZip("mixed.pk3",entries);
	CheckIndex("mixed.pk3",entries,0);
	CheckIndex("mixed.pk3",entries,0x12345678);
	CheckIndex("mixed.pk3",entries,-1);
	std::vector<Entry> empty;
	WriteZip("empty.pk3",empty);
	CheckIndex("empty.pk3",empty,0);
	CheckIndex("empty.pk3",empty,0x12345678);
	assert(!FS_LoadZipFile("does-not-exist.pk3","missing"));
	assert(!liveAllocations && !liveArchives);
	// Each allocation failure must release all prior memory and the ZIP handle.
	for(unsigned int failure = 1; failure <= 4; ++failure) {
		allocationCalls = 0;
		failAllocationCall = failure;
		assert(!FS_LoadZipFile("mixed.pk3","fixture"));
		assert(allocationCalls >= failure);
		assert(!liveAllocations && !liveArchives);
	}
	failAllocationCall = 0;
	std::vector<Entry> tooLong;
	tooLong.push_back(Entry(std::string(MAX_QPATH + 32,'z'),"too long"));
	WriteZip("oversized-name.pk3",tooLong);
	bool fatal = false;
	try { FS_LoadZipFile("oversized-name.pk3","oversized"); }
	catch(const TestFatal &) { fatal = true; }
	assert(fatal && strstr(lastFatalMessage,"filename length > MAX_QPATH"));
	assert(!liveAllocations && !liveArchives);
	WriteZip("broken-directory.pk3",entries);
	FILE *broken = fopen("broken-directory.pk3","r+b");
	assert(broken && !fseek(broken,entries[1].directoryOffset,SEEK_SET));
	fputc(0,broken); // Bad central-directory signature after one valid entry.
	fclose(broken);
	assert(!FS_LoadZipFile("broken-directory.pk3","broken"));
	assert(!liveAllocations && !liveArchives);
	puts("PK3 index: PASS (one traversal, entry order, duplicate precedence, offsets, lengths, checksums, empty archive, allocation cleanup, oversized filename, corrupt directory)");
	return 0;
}
