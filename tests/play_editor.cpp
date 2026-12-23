// play_editor - a robot plays Etchez through its real screen (the Windows desktop build of the same plugin and skin).
//   python tests/play_editor.py        builds this, plays one game with mouse messages, saves pictures to build/play/
// It clicks GAME, drags the pen from dot to dot, waits for the end card, presses KEEP PLAYING, SHAKE and a TUNE key.
#define main snap_main
#include "../../../tools/desktop_snap/desktop_snap.cpp"
#undef main
#include <cmath>
#include <ctime>

static AEffect* E = nullptr; static HWND W = nullptr; static std::string DIR_; static CLSID PNG; static int bad = 0, reports = 0;
static VstTimeInfo T{};
static VstIntPtr cb(AEffect* e, VstInt32 op, VstInt32 i, VstIntPtr, void*, float v)
{
    if (op == audioMasterVersion) return 2400;
    if (op == audioMasterSizeWindow) return 1;
    if (op == audioMasterAutomate) { ++reports; if (e) e->setParameter(e, i, v); }
    if (op == audioMasterGetTime) { T.sampleRate = 48000; T.tempo = 170; T.flags = kVstTempoValid | kVstPpqPosValid; return (VstIntPtr)&T; }
    return 0;
}
static double peak = 0;
static void audio(double secs)
{
    static float l[256], r[256]; float* o[2] = { l, r };
    for (int k = (int)(secs * 48000 / 256); k > 0; --k) { E->processReplacing(E, nullptr, o, 256); for (float x : l) peak = std::max(peak, (double)std::fabs(x)); }
}
static int val(int i, int hi) { return (int)std::lround(E->getParameter(E, i) * hi); }
static void mouse(UINT m, int x, int y) { SendMessageW(W, m, m == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(x, y)); }
static void click(int x, int y) { mouse(WM_LBUTTONDOWN, x, y); audio(0.03); mouse(WM_LBUTTONUP, x, y); audio(0.05); }
static void shot(const char* n) { audio(0.05); pump(150); gp::Bitmap* b = grab(W, 1280, 692); b->Save(widen(DIR_ + "/" + n + ".png").c_str(), &PNG, nullptr); delete b; }
static void check(bool ok, const char* s, double v) { std::printf("  [%s] %s (%g)\n", ok ? "PASS" : "FAIL", s, v); bad += !ok; }

enum { X = 1, Y = 2, KEY = 5, STATE = 24, RUN = 25, COMBO = 28, SCORE = 30, SPOT = 62, TILE = 127, STOPPED = 896 };
static int px(int i) { return 168 + 15 * (2 + 5 * (i % 13)); }
static int py(int i) { return 124 + 15 * (2 + 5 * (i / 13)); }
static int score() { int s = 0; for (int i = 0; i < 4; ++i) { const int d = val(SCORE + i, 10); s = s * 10 + (d == 10 ? 0 : d); } return s; }
static int ink() { int n = 0; for (int i = 0; i < 768; ++i) n += (val(TILE + i, 511) & 255) != 0; return n; }

int main(int, char** a)
{
    DIR_ = a[2]; CreateDirectoryW(widen(DIR_).c_str(), nullptr);
    gp::GdiplusStartupInput gin; ULONG_PTR tok = 0; gp::GdiplusStartup(&tok, &gin, nullptr); pngClsid(&PNG);
    HMODULE lib = LoadLibraryW(widen(a[1]).c_str());
    auto fn = (AEffect* (*)(audioMasterCallback))GetProcAddress(lib, "VSTPluginMain");
    E = fn(cb);
    E->dispatcher(E, effOpen, 0, 0, nullptr, 0); E->dispatcher(E, effSetSampleRate, 0, 0, nullptr, 48000.0f);
    E->dispatcher(E, effSetBlockSize, 0, 256, nullptr, 0); E->dispatcher(E, effMainsChanged, 0, 1, nullptr, 0);
    WNDCLASSW wc = {}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"play"; RegisterClassW(&wc);
    HWND top = CreateWindowExW(WS_EX_TOOLWINDOW, L"play", L"", WS_POPUP, -6000, -6000, 1280, 692, nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(top, SW_SHOWNOACTIVATE); E->dispatcher(E, effEditOpen, 0, 0, top, 0); W = GetWindow(top, GW_CHILD);
    pump(300); audio(2.5);

    click(406, 548); audio(0.3);
    check(val(STATE, 3) == 1, "GAME starts a game", val(STATE, 3));
    check(ink() == 0, "on a clean screen", ink());
    double x = 640, y = 300; mouse(WM_LBUTTONDOWN, (int)x, (int)y); int caught = 0, best = 0, mid = 0;
    for (int step = 0; step < 6000 && val(STATE, 3) == 1; ++step)
    {
        int to = -1; double gap = 1e9;
        for (int i = 0; i < 65; ++i) { const int f = val(SPOT + i, 11); if (f == 1 || f == 2) { const double d = std::hypot(px(i) - x, py(i) - y); if (d < gap) { gap = d; to = i; } } }
        if (to >= 0) { const double k = std::min(1.0, 9.0 / std::max(gap, 1.0)); x += (px(to) - x) * k; y += (py(to) - y) * k; mouse(WM_MOUSEMOVE, (int)std::lround(x), (int)std::lround(y)); }
        audio(0.02);
        const int s = score(); if (s > best) { ++caught; best = s; }
        if (caught >= 12 && !mid) { mid = 1; shot("1_game"); }
    }
    mouse(WM_LBUTTONUP, (int)x, (int)y);
    check(val(STATE, 3) == 3, "the game ends by itself", val(STATE, 3));
    check(caught >= 12, "the robot caught dots", caught); check(best > 100, "and scored", best); check(peak > 0.05 && peak < 0.99, "with sound", peak);
    audio(1.0); shot("2_end");
    click(340 + 430, 162 + 200); audio(0.4);
    check(val(STATE, 3) == 2, "KEEP PLAYING goes on with the drawing", val(STATE, 3)); check(ink() > 40, "which is still there", ink());
    audio(3); shot("3_keep");
    const int run = val(RUN, 1); click(562, 548); audio(0.3); check(val(RUN, 1) != run, "PLAY stops and starts", val(RUN, 1)); click(562, 548); audio(2);
    click(718, 548); audio(0.3); peak = 0; audio(3); check(val(STOPPED, 1) == 1 && peak < 1e-6, "STOP silences everything", peak); shot("3b_stop");
    click(562, 548); audio(2); check(peak > 0.01 && val(STOPPED, 1) == 0, "PLAY brings it back", peak);
    const VstInt32 kTab = ('M' << 24) | ('P' << 16) | ('t' << 8) | 'b';
    E->dispatcher(E, effVendorSpecific, kTab, 1, nullptr, 0); pump(150);
    click(79 + 94 * 9 + 40, 545); check(val(KEY, 11) == 9, "a tap on A sets the key", val(KEY, 11)); shot("4_key");
    E->dispatcher(E, effVendorSpecific, kTab, 2, nullptr, 0); pump(150); shot("5_scores");
    E->dispatcher(E, effVendorSpecific, kTab, 0, nullptr, 0); pump(150);
    // the two white knobs draw as well
    click(874, 548); audio(1.5); check(ink() == 0, "SHAKE wipes the screen", ink());
    mouse(WM_LBUTTONDOWN, 97, 546); for (int i = 0; i < 60; ++i) { mouse(WM_MOUSEMOVE, 97 - i, 546); audio(0.02); } mouse(WM_LBUTTONUP, 37, 546);
    mouse(WM_LBUTTONDOWN, 1183, 546); for (int i = 0; i < 60; ++i) { mouse(WM_MOUSEMOVE, 1183, 546 - i); audio(0.02); } mouse(WM_LBUTTONUP, 1183, 486);
    audio(0.5); check(ink() > 6, "the big knobs draw", ink()); shot("6_knobs");
    E->dispatcher(E, effEditClose, 0, 0, nullptr, 0); DestroyWindow(top); E->dispatcher(E, effClose, 0, 0, nullptr, 0);
    std::printf("%s\n", bad ? "FAILED" : "played"); return bad;
}
