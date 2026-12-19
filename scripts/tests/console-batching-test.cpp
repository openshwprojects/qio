// Native edit-control regression fixture; implementation is extracted by the runner.
#include <windows.h>
#include <assert.h>
#include <ctype.h>
#include <stdio.h>
#include <string>
#include <string.h>

typedef int s32;
typedef unsigned int u32;
// QIO_CONSOLE_CONSTANTS
#define QIO_PROFILE_SCOPE(a,b)


static bool testVisible = true, testMinimized = false, testTimerFailure = false;
static DWORD testTick;
static bool TestIsWindowVisible(HWND) { return testVisible; }
static bool TestIsIconic(HWND) { return testMinimized; }
static DWORD TestGetTickCount() { return testTick; }
static UINT_PTR TestSetTimer(HWND wnd, UINT_PTR id, UINT ms, TIMERPROC callback) {
    return testTimerFailure ? 0 : SetTimer(wnd, id, ms, callback);
}
#define IsWindowVisible TestIsWindowVisible
#define IsIconic TestIsIconic
#define GetTickCount TestGetTickCount
#define SetTimer TestSetTimer

struct TestConsole {
    HWND handWnd, handWndBuffer;
    unsigned int leadingCanary;
    char pendingText[SYSCON_TEXT_LIMIT + 1];
    unsigned int trailingCanary;
    u32 pendingChars, totalChars;
    DWORD lastFlushTime;
    bool flushTimerActive;
} s_wcond;
// QIO_CONSOLE_IMPLEMENTATION

#undef IsWindowVisible
#undef IsIconic
#undef GetTickCount
#undef SetTimer

static LRESULT CALLBACK TestWindowProc(HWND wnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_TIMER && w == SYSCON_FLUSH_TIMER) {
        if (Conbuf_IsVisible()) Conbuf_Flush();
        else Conbuf_StopFlushTimer();
        return 0;
    }
    return DefWindowProc(wnd, msg, w, l);
}
static std::string Text() {
    char text[SYSCON_TEXT_LIMIT + 1];
    GetWindowText(s_wcond.handWndBuffer, text, sizeof(text));
    assert(s_wcond.totalChars == strlen(text));
    assert(s_wcond.pendingChars <= SYSCON_TEXT_LIMIT);
    assert(strlen(s_wcond.pendingText) == s_wcond.pendingChars);
    assert(s_wcond.leadingCanary == 0x12345678);
    assert(s_wcond.trailingCanary == 0x87654321);
    return text;
}
static void Reset() {
    testVisible = true; testMinimized = false; testTimerFailure = false; testTick = 0;
    Conbuf_Clear();
}
int main() {
    WNDCLASS wc = {0};
    wc.lpfnWndProc = TestWindowProc;
    wc.hInstance = GetModuleHandle(NULL);
    wc.lpszClassName = "QioConsoleBatchTest";
    assert(RegisterClass(&wc));
    s_wcond.handWnd = CreateWindow(wc.lpszClassName, "", 0, 0,0,320,240, NULL,NULL,wc.hInstance,NULL);
    assert(s_wcond.handWnd);
    s_wcond.handWndBuffer = CreateWindow("edit", "", WS_CHILD|WS_VISIBLE|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,
        0,0,300,200,s_wcond.handWnd,NULL,wc.hInstance,NULL);
    assert(s_wcond.handWndBuffer);
    SendMessage(s_wcond.handWndBuffer, EM_LIMITTEXT, SYSCON_TEXT_LIMIT, 0);
    s_wcond.leadingCanary=0x12345678; s_wcond.trailingCanary=0x87654321;

    Reset();
    Conbuf_AppendText("^1hello\n");
    assert(Text().empty() && s_wcond.pendingChars == 7 && s_wcond.flushTimerActive);
    Sleep(75);
    MSG msg;
    while (PeekMessage(&msg, NULL, 0,0, PM_REMOVE)) DispatchMessage(&msg);
    assert(Text() == "hello\r\n" && !s_wcond.flushTimerActive);
    puts("PASS sparse final line reaches real edit control through timer");

    Reset();
    std::string expected;
    for (int i=0;i<1000;++i) {
        char line[32]; sprintf(line,"line-%04d\n",i);
        Conbuf_AppendText(line);
        expected += std::string(line,9)+"\r\n";
    }
    assert(Text().empty());
    Conbuf_Flush();
    assert(Text()==expected);
    SendMessage(s_wcond.handWndBuffer, EM_SETSEL, 0, -1);
    Conbuf_AppendText("last\n"); Conbuf_Flush();
    assert(Text()==expected+"last\r\n");
    puts("PASS 1000 queued lines retain order, appending ignores prior selection");

    Reset(); testVisible=false;
    Conbuf_AppendText(std::string(BUFFER_CONSOLE_SIZE-1,'\n').c_str());
    assert(s_wcond.pendingChars==32766 && !s_wcond.flushTimerActive && Text().empty());
    Conbuf_AppendText("x"); assert(s_wcond.pendingChars==32767);
    Conbuf_AppendText("y"); assert(Text().size()==32767 && s_wcond.pendingChars==1);
    Conbuf_Flush(); assert(Text()=="y");
    puts("PASS maximum newline expansion and capacity flush stay within bounds");

    Reset(); testVisible=false;
    Conbuf_AppendText("hidden line\n");
    assert(!s_wcond.flushTimerActive && Text().empty());
    testVisible=true; Conbuf_Flush(); assert(Text()=="hidden line\r\n");
    assert(!IsWindowVisible(s_wcond.handWnd));
    puts("PASS hidden output retained for show without revealing hidden native parent");

    Reset(); testMinimized=true;
    Conbuf_AppendText("minimized line\n");
    assert(!s_wcond.flushTimerActive && Text().empty());
    testMinimized=false; Conbuf_Flush(); assert(Text()=="minimized line\r\n");
    puts("PASS minimized output retained for restore");

    Reset(); Conbuf_AppendText("discard queued"); Conbuf_Clear();
    assert(Text().empty() && !s_wcond.flushTimerActive);
    Conbuf_AppendText("after clear"); Conbuf_Flush(); assert(Text()=="after clear");
    puts("PASS clear drops pending output and resets history accounting");

    Reset(); Conbuf_AppendText("first"); testTick=51; Conbuf_AppendText("second");
    assert(Text()=="firstsecond" && !s_wcond.flushTimerActive);
    puts("PASS append-side time limit refreshes startup without a message pump");

    Reset(); s_wcond.lastFlushTime=0xfffffff0; testTick=0x30;
    Conbuf_AppendText("wrapped"); assert(Text()=="wrapped");
    puts("PASS timer comparison survives DWORD wrap");

    Reset(); testTimerFailure=true;
    Conbuf_AppendText("timer failure"); assert(Text()=="timer failure");
    puts("PASS timer-allocation failure falls back to immediate output");

    Reset(); testVisible=false;
    std::string oversized(40000,'a'); oversized += "tail";
    Conbuf_AppendText(oversized.c_str()); Conbuf_Flush();
    assert(Text().size()==16383 && Text().substr(16379)=="tail");
    puts("PASS oversized individual messages keep their original bounded-tail behavior");

    DestroyWindow(s_wcond.handWnd);
    puts("All console batching checks passed.");
    return 0;
}
