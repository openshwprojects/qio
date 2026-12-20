// Compare the engine's DevIL byte output without linking either DevIL import library.
// DLL loading, file reads, and output comparisons are excluded from decode timings.
#include <windows.h>
#include <IL/il.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <algorithm>
#include <string>
#include <vector>

static void fail(const char *message) {
    fprintf(stderr, "%s (Windows error %lu)\n", message, GetLastError());
    exit(2);
}

template<class T> static T symbol(HMODULE module, const char *name) {
    FARPROC address = GetProcAddress(module, name);
    if (!address) { fprintf(stderr, "Missing export: %s\n", name); exit(2); }
    return reinterpret_cast<T>(address);
}

struct Api {
    void (ILAPIENTRY *init)();
    void (ILAPIENTRY *shutdown)();
    ILboolean (ILAPIENTRY *origin)(ILenum);
    ILboolean (ILAPIENTRY *enable)(ILenum);
    ILboolean (ILAPIENTRY *type)(ILenum);
    void (ILAPIENTRY *generate)(ILsizei, ILuint *);
    void (ILAPIENTRY *bind)(ILuint);
    void (ILAPIENTRY *remove)(ILsizei, const ILuint *);
    ILboolean (ILAPIENTRY *load)(ILenum, const void *, ILuint);
    ILboolean (ILAPIENTRY *convert)(ILenum, ILenum);
    ILint (ILAPIENTRY *integer)(ILenum);
    ILubyte *(ILAPIENTRY *data)();
    ILenum (ILAPIENTRY *error)();
    explicit Api(HMODULE module) {
        // VC2008 has no decltype: use the pointer expression for template deduction.
#define LOAD(member, name) loadSymbol(member, module, name)
        LOAD(init, "ilInit"); LOAD(shutdown, "ilShutDown");
        LOAD(origin, "ilOriginFunc"); LOAD(enable, "ilEnable"); LOAD(type, "ilTypeFunc");
        LOAD(generate, "ilGenImages"); LOAD(bind, "ilBindImage"); LOAD(remove, "ilDeleteImages");
        LOAD(load, "ilLoadL"); LOAD(convert, "ilConvertImage"); LOAD(integer, "ilGetInteger");
        LOAD(data, "ilGetData"); LOAD(error, "ilGetError");
#undef LOAD
    }
    template<class T> static void loadSymbol(T &pointer, HMODULE module, const char *name) {
        pointer = symbol<T>(module, name);
    }
};

static double wallMilliseconds() {
    LARGE_INTEGER ticks, frequency;
    QueryPerformanceCounter(&ticks); QueryPerformanceFrequency(&frequency);
    return 1000.0 * ticks.QuadPart / frequency.QuadPart;
}
static double cpuMilliseconds() {
    FILETIME creation, exitTime, kernel, user;
    if (!GetProcessTimes(GetCurrentProcess(), &creation, &exitTime, &kernel, &user))
        fail("GetProcessTimes failed");
    ULARGE_INTEGER k, u;
    k.LowPart = kernel.dwLowDateTime; k.HighPart = kernel.dwHighDateTime;
    u.LowPart = user.dwLowDateTime; u.HighPart = user.dwHighDateTime;
    return (k.QuadPart + u.QuadPart) / 10000.0;
}
static double median(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    size_t middle = values.size() / 2;
    return values.size() % 2 ? values[middle] : (values[middle - 1] + values[middle]) / 2;
}
static std::vector<unsigned char> readBytes(const wchar_t *path) {
    FILE *file = _wfopen(path, L"rb");
    if (!file) fail("Cannot open input");
    if (_fseeki64(file, 0, SEEK_END)) fail("Cannot seek input");
    __int64 size = _ftelli64(file);
    if (size < 0 || size > 512 * 1024 * 1024) fail("Input must be at most 512 MiB");
    rewind(file);
    std::vector<unsigned char> bytes(static_cast<size_t>(size));
    if (!bytes.empty() && fread(&bytes[0], 1, bytes.size(), file) != bytes.size()) fail("Cannot read input");
    fclose(file);
    return bytes;
}
static std::wstring outputPath(const wchar_t *directory, unsigned int index) {
    wchar_t suffix[32];
    swprintf_s(suffix, L"\\%06u.pixels", index);
    return std::wstring(directory) + suffix;
}
static ILenum imageType(const wchar_t *path) {
    const wchar_t *extension = wcsrchr(path, L'.');
    if (!extension) fail("Fixture has no extension");
    if (!_wcsicmp(extension, L".png")) return IL_PNG;
    if (!_wcsicmp(extension, L".jpg") || !_wcsicmp(extension, L".jpeg")) return IL_JPG;
    if (!_wcsicmp(extension, L".tga")) return IL_TGA;
    if (!_wcsicmp(extension, L".dds")) return IL_DDS;
    if (!_wcsicmp(extension, L".bmp")) return IL_BMP;
    if (!_wcsicmp(extension, L".jp2")) return IL_JP2;
    if (!_wcsicmp(extension, L".tif") || !_wcsicmp(extension, L".tiff")) return IL_TIF;
    if (!_wcsicmp(extension, L".mng") || !_wcsicmp(extension, L".jng")) return IL_MNG;
    fail("Unsupported fixture extension");
    return 0;
}

static int decode(const wchar_t *dll, const wchar_t *manifest, const wchar_t *directory, int iterations) {
    // The full path and altered search path keep dependent DLL resolution local to
    // each tested SDK. Baseline and candidate always execute in separate processes.
    HMODULE module = LoadLibraryExW(dll, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module) fail("Cannot load requested DevIL DLL");
    Api api(module);
    api.init();
    if (!api.origin(IL_ORIGIN_UPPER_LEFT) || !api.enable(IL_ORIGIN_SET) ||
        !api.enable(IL_TYPE_SET) || !api.type(IL_UNSIGNED_BYTE)) fail("DevIL initialization failed");
    FILE *list = _wfopen(manifest, L"rt, ccs=UTF-8");
    if (!list) fail("Cannot open manifest");
    std::wstring csvPath = std::wstring(directory) + L"\\metadata.csv";
    FILE *csv = _wfopen(csvPath.c_str(), L"wb");
    if (!csv) fail("Cannot write metadata");
    fprintf(csv, "index,version,status,error,width,height,source_bpp,source_format,source_type,output_format,output_type,origin,bytes,median_wall_ms,median_cpu_ms\n");
    wchar_t path[32768];
    unsigned int index = 0;
    while (fgetws(path, sizeof(path) / sizeof(path[0]), list)) {
        path[wcscspn(path, L"\r\n")] = 0;
        if (!path[0]) continue;
        std::vector<unsigned char> input = readBytes(path);
        ILenum format = imageType(path);
        std::vector<double> wall, cpu;
        std::vector<unsigned char> reference;
        ILint width = 0, height = 0, bpp = 0, sourceFormat = 0, sourceType = 0;
        ILint outputFormat = 0, outputType = 0, origin = 0;
        bool accepted = true;
        ILenum error = 0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            double c0 = cpuMilliseconds(), t0 = wallMilliseconds();
            ILuint image = 0;
            api.generate(1, &image); api.bind(image);
            if (!api.load(format, input.empty() ? NULL : &input[0], static_cast<ILuint>(input.size()))) {
                accepted = false; error = api.error();
                api.bind(0); api.remove(1, &image);
                wall.push_back(wallMilliseconds() - t0); cpu.push_back(cpuMilliseconds() - c0);
                break;
            }
            width = api.integer(IL_IMAGE_WIDTH); height = api.integer(IL_IMAGE_HEIGHT);
            bpp = api.integer(IL_IMAGE_BPP); sourceFormat = api.integer(IL_IMAGE_FORMAT);
            sourceType = api.integer(IL_IMAGE_TYPE);
            // Deliberately mirror img_devil.cpp: four-channel images are copied
            // unchanged, even if the decoder reports BGRA rather than RGBA.
            if (bpp != 4 && !api.convert(IL_RGBA, IL_UNSIGNED_BYTE)) fail("RGBA conversion failed");
            outputFormat = api.integer(IL_IMAGE_FORMAT); outputType = api.integer(IL_IMAGE_TYPE);
            origin = api.integer(IL_IMAGE_ORIGIN);
            unsigned __int64 size64 = static_cast<unsigned __int64>(width) * height * 4;
            if (width <= 0 || height <= 0 || size64 > 512 * 1024 * 1024 || !api.data())
                fail("Invalid decoded image dimensions or data");
            std::vector<unsigned char> pixels(static_cast<size_t>(size64));
            memcpy(&pixels[0], api.data(), pixels.size());
            api.bind(0); api.remove(1, &image);
            wall.push_back(wallMilliseconds() - t0); cpu.push_back(cpuMilliseconds() - c0);
            if (!iteration) reference.swap(pixels);
            else if (reference != pixels) fail("Repeated decode produced different output");
        }
        std::wstring destination = outputPath(directory, index);
        FILE *pixels = _wfopen(destination.c_str(), L"wb");
        if (!pixels) fail("Cannot write pixel output");
        if (!reference.empty() && fwrite(&reference[0], 1, reference.size(), pixels) != reference.size()) fail("Cannot write all pixels");
        fclose(pixels);
        fprintf(csv, "%u,%d,%s,%u,%d,%d,%d,%d,%d,%d,%d,%d,%u,%.3f,%.3f\n", index,
            api.integer(IL_VERSION_NUM), accepted ? "decoded" : "rejected", error, width, height, bpp, sourceFormat, sourceType,
            outputFormat, outputType, origin, static_cast<unsigned int>(reference.size()), median(wall), median(cpu));
        fflush(csv); ++index;
    }
    fclose(csv); fclose(list);
    api.shutdown(); FreeLibrary(module);
    printf("Decoded %u fixture(s) in a separate process.\n", index);
    return 0;
}

static int compare(const wchar_t *baseline, const wchar_t *candidate, unsigned int count) {
    puts("index,baseline_bytes,candidate_bytes,different_bytes,maximum_delta,first_difference");
    for (unsigned int index = 0; index < count; ++index) {
        std::vector<unsigned char> left = readBytes(outputPath(baseline, index).c_str());
        std::vector<unsigned char> right = readBytes(outputPath(candidate, index).c_str());
        size_t common = (std::min)(left.size(), right.size());
        unsigned int differences = static_cast<unsigned int>((std::max)(left.size(), right.size()) - common);
        int maximumDelta = 0, firstDifference = differences ? static_cast<int>(common) : -1;
        if (common && memcmp(&left[0], &right[0], common)) {
            for (size_t position = 0; position < common; ++position) {
                int delta = abs(static_cast<int>(left[position]) - right[position]);
                if (delta) {
                    ++differences; maximumDelta = (std::max)(maximumDelta, delta);
                    if (firstDifference < 0 || position < static_cast<size_t>(firstDifference))
                        firstDifference = static_cast<int>(position);
                }
            }
        }
        printf("%u,%u,%u,%u,%d,%d\n", index, static_cast<unsigned int>(left.size()),
            static_cast<unsigned int>(right.size()), differences, maximumDelta, firstDifference);
    }
    return 0;
}

int wmain(int argc, wchar_t **argv) {
    if (argc == 6 && !wcscmp(argv[1], L"--decode")) {
        int iterations = _wtoi(argv[5]);
        if (iterations < 1 || iterations > 50) fail("Iterations must be 1..50");
        return decode(argv[2], argv[3], argv[4], iterations);
    }
    if (argc == 5 && !wcscmp(argv[1], L"--compare"))
        return compare(argv[2], argv[3], static_cast<unsigned int>(_wtoi(argv[4])));
    fprintf(stderr, "Usage: devil-decode-check --decode DLL manifest output-directory iterations\n"
        "       devil-decode-check --compare baseline-directory candidate-directory count\n");
    return 2;
}
