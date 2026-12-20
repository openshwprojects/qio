// Production loading-screen class is extracted by test-loading-screen.ps1.
// Rendering, logging and time are deterministic doubles; strings and API are real.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include <shared/str.h>
#include <shared/str.cpp>
#include <api/loadingScreenMgrAPI.h>

// QIO_LOADING_SCREEN_CONSTANTS
#define QIO_PROFILE_SCOPE(name, clock)

#define CHECK(condition) do { if(!(condition)) { \
    fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#condition); exit(1); \
} } while(0)

struct TestDrawCall {
    u32 x, y;
    std::string text;
    TestDrawCall(u32 nx, u32 ny, const char *s) : x(nx), y(ny), text(s) {}
};
typedef std::vector<TestDrawCall> TestFrame;
static std::vector<TestFrame> testFrames;
static std::vector<std::string> testLog;
static loadingScreenMgrAPI_i *testManager;
static u32 testTick, testDrawDuration;
static int Sys_Milliseconds() { return (int)testTick; }
static void Com_Printf(const char *format, ...) {
    char text[MAXPRINTMSG + 32];
    va_list args;
    va_start(args,format);
    Q_vsnprintf(text,sizeof(text),format,args);
    va_end(args);
    testLog.push_back(text);
}
struct TestRenderer {
    void drawString(u32 x, u32 y, const char *text) {
        CHECK(!testFrames.empty());
        testFrames.back().push_back(TestDrawCall(x,y,text));
    }
} testRenderer;
static TestRenderer *rf = &testRenderer;
static void SCR_UpdateScreen() {
    CHECK(testManager && !testManager->isEmpty());
    testFrames.push_back(TestFrame());
    testManager->addDrawCalls();
    testTick += testDrawDuration;
}

// QIO_LOADING_SCREEN_IMPLEMENTATION

static void Begin(loadingScreenMgrAPI_i *manager, u32 tick = 0, u32 duration = 0) {
    testFrames.clear();
    testLog.clear();
    testManager = manager;
    testTick = tick;
    testDrawDuration = duration;
    CHECK(manager->isEmpty());
}
static void CheckLine(size_t frame, size_t line, u32 y, const std::string &text) {
    CHECK(frame < testFrames.size());
    CHECK(line < testFrames[frame].size());
    const TestDrawCall &draw = testFrames[frame][line];
    CHECK(draw.x == 16 && draw.y == y && draw.text == text);
}

int main() {
    CHECK(LOADINGSCREEN_REDRAW_INTERVAL == 100);
    {
        clLoadingScreenMgrIMPL_c manager;
        loadingScreenMgrAPI_i *api = &manager;
        Begin(api);
        api->addLoadingString("first\n");
        CHECK(testFrames.size() == 1 && !api->isEmpty());
        CheckLine(0,0,16,"first");
        for(int i = 0; i < 1000; ++i) {
            testTick = i / 10;
            api->addLoadingString("line-%04d\n",i);
            CHECK(testFrames.size() == 1);
        }
        testTick = 99;
        api->addLoadingString("before deadline\n");
        CHECK(testFrames.size() == 1);
        testTick = 100;
        api->addLoadingString("at deadline\n");
        CHECK(testFrames.size() == 2);
        CHECK(testFrames[1].size() == 1003 && testLog.size() == 1003);
        CheckLine(1,0,16,"first");
        CHECK(testLog[0] == "LoadingString: first\n\n");
        for(int i = 0; i < 1000; ++i) {
            char line[32];
            sprintf(line,"line-%04d",i);
            CheckLine(1,i+1,16+(i+1)*SMALLCHAR_HEIGHT,line);
            CHECK(testLog[i+1] == std::string("LoadingString: ") + line + "\n\n");
        }
        CheckLine(1,1001,16+1001*SMALLCHAR_HEIGHT,"before deadline");
        CheckLine(1,1002,16+1002*SMALLCHAR_HEIGHT,"at deadline");
        puts("PASS immediate first draw, 1000-message burst, exact 100 ms boundary and complete ordered text/log output");
    }
    {
        clLoadingScreenMgrIMPL_c manager;
        loadingScreenMgrAPI_i *api = &manager;
        Begin(api,1000,250);
        api->addLoadingString("slow first\n");
        CHECK(testTick == 1250 && testFrames.size() == 1);
        api->addLoadingString("immediately after swap\n");
        CHECK(testFrames.size() == 1);
        testTick = 1349;
        api->addLoadingString("99 ms after swap\n");
        CHECK(testFrames.size() == 1);
        testTick = 1350;
        api->addLoadingString("100 ms after swap\n");
        CHECK(testFrames.size() == 2 && testTick == 1600);
        api->addLoadingString("after second swap\n");
        CHECK(testFrames.size() == 2);
        api->clear();
        CHECK(testFrames.size() == 3 && testTick == 1850 && api->isEmpty());
        CHECK(testFrames[2].size() == 5);
        CheckLine(2,4,16+4*SMALLCHAR_HEIGHT,"after second swap");
        puts("PASS slow rendering starts the interval at draw completion and pending output survives until clear");
    }
    {
        clLoadingScreenMgrIMPL_c manager;
        loadingScreenMgrAPI_i *api = &manager;
        Begin(api);
        api->clear();
        CHECK(testFrames.empty());
        api->addLoadingString("first\n");
        testTick = 1;
        api->addLoadingString("pending\n");
        CHECK(testFrames.size() == 1);
        api->clear();
        CHECK(testFrames.size() == 2 && api->isEmpty());
        CHECK(testFrames[1].size() == 2);
        CheckLine(1,1,16+SMALLCHAR_HEIGHT,"pending");
        api->clear();
        CHECK(testFrames.size() == 2);
        api->addLoadingString("new load\n");
        CHECK(testFrames.size() == 3 && testFrames[2].size() == 1);
        CheckLine(2,0,16,"new load");
        api->clear();
        CHECK(testFrames.size() == 3 && api->isEmpty());
        puts("PASS clear flushes once, clears content, avoids duplicate draws and resets first-draw timing");
    }
    {
        clLoadingScreenMgrIMPL_c manager;
        loadingScreenMgrAPI_i *api = &manager;
        Begin(api,0xfffffff0u);
        api->addLoadingString("before wrap\n");
        testTick = 0x53;
        api->addLoadingString("wrapped 99 ms\n");
        CHECK(testFrames.size() == 1);
        testTick = 0x54;
        api->addLoadingString("wrapped 100 ms\n");
        CHECK(testFrames.size() == 2 && testFrames[1].size() == 3);
        puts("PASS unsigned clock wrap preserves the 99/100 ms boundary");
    }
    {
        clLoadingScreenMgrIMPL_c manager;
        loadingScreenMgrAPI_i *api = &manager;
        Begin(api,0x7ffffff0u);
        api->addLoadingString("signed boundary\n");
        testTick = 0x80000053u;
        api->addLoadingString("99 ms\n");
        CHECK(testFrames.size() == 1);
        testTick = 0x80000054u;
        api->addLoadingString("100 ms\n");
        CHECK(testFrames.size() == 2);
        puts("PASS signed system-clock boundary uses unsigned elapsed arithmetic");
    }
    {
        clLoadingScreenMgrIMPL_c manager;
        loadingScreenMgrAPI_i *api = &manager;
        Begin(api);
        api->addLoadingString("top\n\nbottom");
        CHECK(testFrames[0].size() == 2);
        CheckLine(0,0,16,"top");
        CheckLine(0,1,16+2*SMALLCHAR_HEIGHT,"bottom");
        api->addLoadingString(" %d\n",42);
        api->clear();
        CHECK(testFrames.size() == 2 && testFrames[1].size() == 2);
        CheckLine(1,0,16,"top");
        CheckLine(1,1,16+2*SMALLCHAR_HEIGHT,"bottom 42");
        CHECK(testLog.size() == 2 && testLog[1] == "LoadingString:  42\n\n");
        puts("PASS multiline rendering preserves blank-line spacing, partial lines and formatted text");
    }
    puts("All loading-screen coalescing checks passed.");
    return 0;
}
