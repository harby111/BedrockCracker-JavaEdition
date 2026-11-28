// Nether Bedrock Cracker - native Win32 GUI (v2 redesign)
//
// Pure Win32 / GDI, no external frameworks. Targets Windows 7 SP1 and newer
// (x86 and x64). The GUI is a front-end for the command-line engine and talks
// to it through pipes: it never touches the search algorithm itself.
//
// Highlights
//  - Dark "Nether" theme, fully owner-drawn buttons, segmented controls, tabs,
//    toggle switch and progress bar; DPI aware (system DPI).
//  - Bedrock positions are edited directly in the window (paste / open / drag
//    & drop) with live validation that mirrors the engine's own rules.
//  - Live, automatic candidate estimate while you edit the positions.
//  - Progress bar with elapsed time and ETA, colour-coded activity log.
//  - Results tab: every seed found, one click to copy.
//  - Settings and the last positions are remembered between runs.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WINVER
#define WINVER 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <richedit.h>
#include <shellapi.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cwchar>
#include <cwctype>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// Palette
// ---------------------------------------------------------------------------
namespace col {
const COLORREF bg        = RGB(0x15, 0x11, 0x10);
const COLORREF header    = RGB(0x1B, 0x15, 0x14);
const COLORREF card      = RGB(0x1F, 0x19, 0x18);
const COLORREF cardEdge  = RGB(0x34, 0x2A, 0x28);
const COLORREF field     = RGB(0x13, 0x0E, 0x0D);
const COLORREF fieldEdge = RGB(0x44, 0x37, 0x34);
const COLORREF text      = RGB(0xF0, 0xE9, 0xE6);
const COLORREF muted     = RGB(0xA3, 0x96, 0x92);
const COLORREF dim       = RGB(0x6F, 0x64, 0x61);
const COLORREF accent    = RGB(0xFF, 0x7A, 0x1A);
const COLORREF accentHi  = RGB(0xFF, 0x95, 0x45);
const COLORREF accentLo  = RGB(0xD6, 0x60, 0x0B);
const COLORREF accentDim = RGB(0x5C, 0x34, 0x14);
const COLORREF onAccent  = RGB(0x1C, 0x0E, 0x04);
const COLORREF btn       = RGB(0x2D, 0x24, 0x22);
const COLORREF btnHi     = RGB(0x3B, 0x2F, 0x2C);
const COLORREF btnLo     = RGB(0x25, 0x1D, 0x1C);
const COLORREF danger    = RGB(0xEE, 0x55, 0x58);
const COLORREF dangerBg  = RGB(0x3E, 0x20, 0x22);
const COLORREF dangerHi  = RGB(0x55, 0x2A, 0x2D);
const COLORREF ok        = RGB(0x4C, 0xC8, 0x82);
const COLORREF warn      = RGB(0xF5, 0xB8, 0x3D);
const COLORREF disabledBg= RGB(0x26, 0x1F, 0x1E);
}  // namespace col

// ---------------------------------------------------------------------------
// Ids
// ---------------------------------------------------------------------------
enum {
    ID_EDITOR = 1001, ID_BTN_OPEN, ID_BTN_PASTE, ID_BTN_EXAMPLE, ID_BTN_CLEAR,
    ID_THREADS, ID_THREADS_DEC, ID_THREADS_INC,
    ID_MODE_VANILLA, ID_MODE_PAPER, ID_OUT_WORLD, ID_OUT_STRUCT,
    ID_MAXRES, ID_SEEDS, ID_BTN_SEEDS, ID_BTN_SEEDS_CLEAR, ID_SAVE, ID_BTN_SAVE,
    ID_LOWPRIO, ID_GPU,
    ID_BTN_ESTIMATE, ID_BTN_RUN, ID_BTN_STOP, ID_BTN_SELFTEST,
    ID_TAB_LOG, ID_TAB_RESULTS, ID_LOG, ID_LIST,
    ID_BTN_COPYSEL, ID_BTN_COPYALL, ID_BTN_OPENFILE, ID_BTN_COPYLOG, ID_BTN_CLEARLOG
};
enum { TM_POLL = 1, TM_VALIDATE = 2, TM_TOAST = 3 };
enum Kind { K_PRIMARY, K_SECONDARY, K_DANGER, K_GHOST, K_SEG, K_TAB, K_TOGGLE, K_STEP };

struct BtnDef { int id; const wchar_t* text; Kind kind; };
const BtnDef kButtons[] = {
    {ID_BTN_OPEN,      L"Open\u2026",       K_SECONDARY},
    {ID_BTN_PASTE,     L"Paste",            K_SECONDARY},
    {ID_BTN_EXAMPLE,   L"Example",          K_SECONDARY},
    {ID_BTN_CLEAR,     L"Clear",            K_SECONDARY},
    {ID_THREADS_DEC,   L"\u2212",           K_STEP},
    {ID_THREADS_INC,   L"+",                K_STEP},
    {ID_MODE_VANILLA,  L"Vanilla",          K_SEG},
    {ID_MODE_PAPER,    L"Paper (old)",      K_SEG},
    {ID_OUT_WORLD,     L"World seed",       K_SEG},
    {ID_OUT_STRUCT,    L"Structure seed",   K_SEG},
    {ID_BTN_SEEDS,     L"Browse\u2026",     K_SECONDARY},
    {ID_BTN_SEEDS_CLEAR, L"\u00D7",         K_STEP},
    {ID_BTN_SAVE,      L"Browse\u2026",     K_SECONDARY},
    {ID_LOWPRIO,       L"Low CPU priority (keeps the PC responsive)", K_TOGGLE},
    {ID_GPU,           L"Use GPU (OpenCL, experimental)", K_TOGGLE},
    {ID_BTN_ESTIMATE,  L"Estimate",         K_SECONDARY},
    {ID_BTN_RUN,       L"Start search",     K_PRIMARY},
    {ID_BTN_STOP,      L"Stop",             K_DANGER},
    {ID_BTN_SELFTEST,  L"Self-test",        K_GHOST},
    {ID_TAB_LOG,       L"Activity log",     K_TAB},
    {ID_TAB_RESULTS,   L"Results",          K_TAB},
    {ID_BTN_COPYSEL,   L"Copy selected",    K_SECONDARY},
    {ID_BTN_COPYALL,   L"Copy all",         K_SECONDARY},
    {ID_BTN_OPENFILE,  L"Open file",        K_SECONDARY},
    {ID_BTN_COPYLOG,   L"Copy log",         K_SECONDARY},
    {ID_BTN_CLEARLOG,  L"Clear log",        K_SECONDARY},
};

// ---------------------------------------------------------------------------
// Global state
// ---------------------------------------------------------------------------
enum class Phase { Idle, Running, Done, Stopped, Error };
enum EstState { EST_NONE, EST_OK, EST_NOCLI, EST_FAIL };

struct Child {
    HANDLE process = NULL;
    HANDLE output = NULL;
    HANDLE input = NULL;
    bool askedConfirm = false;
    std::wstring pending;
};

struct PosInfo {
    int total = 0, roof = 0, floor = 0, bedrock = 0, other = 0, errors = 0;
    int firstErrLine = 0;
    std::wstring firstErr;
};

struct Geo {
    RECT header, pill, coords, opts, action, bottom;
    RECT coordsTitle, editorFrame, summary, estimate;
    RECT optsTitle, fThreads, fMax, fSeeds, fSave;
    RECT hintThreads, hintMax;
    RECT progArea, progLine, progMeta, progTrack;
    RECT tabsRow, content, toast;
    int rowY[8];
    int labelX;
};

int g_dpi = 96;
HWND g_wnd = NULL;
HWND g_editor, g_threads, g_maxres, g_seeds, g_save, g_log, g_list;
HFONT g_fUi, g_fBold, g_fSmall, g_fTitle, g_fMono;
HBRUSH g_brField;
Geo g;

int g_hot = 0;
int g_mode = 0, g_outMode = 0, g_tab = 0;
bool g_lowPrio = true, g_useGpu = false, g_busy = false, g_inPoll = false, g_stopRequested = false;
Phase g_phase = Phase::Idle;
Child g_child;
WNDPROC g_btnProc = NULL, g_editProc = NULL;
const wchar_t* g_richClass = L"RICHEDIT50W";

std::wstring g_exeDir, g_cliPath, g_cfgDir, g_iniPath, g_posPath, g_runDir;
std::wstring g_resultPath, g_toast;
PosInfo g_info;
EstState g_estState = EST_NONE;
uint64_t g_estCount = 0;

double g_progress = 0.0;
bool g_haveProgress = false;
uint64_t g_liveResults = 0;
ULONGLONG g_startTick = 0, g_endTick = 0, g_lastResultsTick = 0;
bool g_seedListMode = false;

std::vector<std::wstring> g_results;
uint64_t g_resultTotal = 0;
ULONGLONG g_resultOffset = 0;
std::string g_resultPartial;
const size_t kMaxShown = 100000;

int S(int v) { return MulDiv(v, g_dpi, 96); }
RECT R(int l, int t, int r, int b) { RECT x; x.left = l; x.top = t; x.right = r; x.bottom = b; return x; }
int RW(const RECT& r) { return r.right - r.left; }
int RH(const RECT& r) { return r.bottom - r.top; }

// ---------------------------------------------------------------------------
// String / file helpers
// ---------------------------------------------------------------------------
std::wstring WindowText(HWND h) {
    int n = GetWindowTextLengthW(h);
    std::wstring v(static_cast<size_t>(n) + 1, L'\0');
    GetWindowTextW(h, &v[0], n + 1);
    v.resize(static_cast<size_t>(n));
    return v;
}
void SetText(HWND h, const std::wstring& s) { SetWindowTextW(h, s.c_str()); }

std::wstring Trim(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && iswspace(s[a])) ++a;
    while (b > a && iswspace(s[b - 1])) --b;
    return s.substr(a, b - a);
}

std::wstring Utf8ToWide(const char* data, int length) {
    if (!data || length <= 0) return std::wstring();
    UINT cp = CP_UTF8;
    int n = MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, data, length, NULL, 0);
    if (n <= 0) { cp = CP_ACP; n = MultiByteToWideChar(cp, 0, data, length, NULL, 0); }
    if (n <= 0) return std::wstring();
    std::wstring r(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(cp, cp == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0, data, length, &r[0], n);
    return r;
}
std::string WideToUtf8(const std::wstring& s) {
    if (s.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), NULL, 0, NULL, NULL);
    std::string r(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &r[0], n, NULL, NULL);
    return r;
}
std::wstring ToCrLf(const std::wstring& s) {
    std::wstring r;
    r.reserve(s.size() + s.size() / 8);
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\r') continue;
        if (s[i] == L'\n') r += L"\r\n"; else r += s[i];
    }
    return r;
}
std::wstring Quote(const std::wstring& v) {
    std::wstring r = L"\"";
    for (wchar_t c : v) { if (c == L'"') r += L'\\'; r += c; }
    r += L"\"";
    return r;
}
std::wstring FormatCount(uint64_t v) {
    std::wstring s = std::to_wstring(v);
    for (int i = static_cast<int>(s.size()) - 3; i > 0; i -= 3) s.insert(static_cast<size_t>(i), L",");
    return s;
}
std::wstring FormatDuration(double sec) {
    if (sec < 0) sec = 0;
    unsigned long long s = static_cast<unsigned long long>(sec);
    unsigned long long d = s / 86400ULL, h = (s % 86400ULL) / 3600ULL, m = (s % 3600ULL) / 60ULL, x = s % 60ULL;
    std::wostringstream o;
    o << std::setfill(L'0');
    if (d > 0) o << d << L"d " << h << L"h";
    else if (h > 0) o << h << L":" << std::setw(2) << m << L":" << std::setw(2) << x;
    else o << std::setw(2) << m << L":" << std::setw(2) << x;
    return o.str();
}

bool FileExists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
bool DirExists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
std::wstring DirOf(const std::wstring& p) {
    size_t s = p.find_last_of(L"\\/");
    return s == std::wstring::npos ? std::wstring() : p.substr(0, s);
}
std::wstring NameOf(const std::wstring& p) {
    size_t s = p.find_last_of(L"\\/");
    return s == std::wstring::npos ? p : p.substr(s + 1);
}
std::wstring ModuleDir() {
    wchar_t path[MAX_PATH] = {};
    DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return L".";
    std::wstring r(path, n);
    size_t s = r.find_last_of(L"\\/");
    return s == std::wstring::npos ? std::wstring(L".") : r.substr(0, s);
}

bool ReadFileBytes(const std::wstring& path, std::string& out, size_t maxBytes) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size = {};
    GetFileSizeEx(f, &size);
    if (static_cast<unsigned long long>(size.QuadPart) > maxBytes) { CloseHandle(f); return false; }
    out.resize(static_cast<size_t>(size.QuadPart));
    DWORD got = 0;
    bool ok = out.empty() || (ReadFile(f, &out[0], static_cast<DWORD>(out.size()), &got, NULL) != 0);
    CloseHandle(f);
    if (ok) out.resize(got);
    return ok;
}
bool WriteFileBytes(const std::wstring& path, const std::string& data) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    bool ok = data.empty() || (WriteFile(f, data.data(), static_cast<DWORD>(data.size()), &put, NULL) != 0);
    CloseHandle(f);
    return ok;
}

// The CLI engine receives its arguments through the ANSI command line, so any
// path we hand to it must survive a round trip through the system code page.
bool AnsiSafe(const std::wstring& s) {
    if (s.empty()) return true;
    BOOL used = FALSE;
    int n = WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, s.c_str(), -1, NULL, 0, NULL, &used);
    return n > 0 && !used;
}
std::wstring CliPath(const std::wstring& existing) {
    if (AnsiSafe(existing)) return existing;
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD n = GetShortPathNameW(existing.c_str(), buf, MAX_PATH * 2);
    if (n && n < MAX_PATH * 2 && AnsiSafe(buf)) return buf;
    return std::wstring();
}
std::wstring MakeAbsolute(std::wstring p) {
    p = Trim(p);
    if (p.size() >= 2 && p.front() == L'"' && p.back() == L'"') p = p.substr(1, p.size() - 2);
    bool absolute = (p.size() >= 2 && p[1] == L':') || (p.size() >= 2 && p[0] == L'\\' && p[1] == L'\\');
    return absolute ? p : g_exeDir + L"\\" + p;
}
const std::wstring& SafeRunDir() {
    if (!g_runDir.empty()) return g_runDir;
    wchar_t tmp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmp);
    std::wstring t = tmp;
    while (!t.empty() && (t.back() == L'\\' || t.back() == L'/')) t.pop_back();
    const std::wstring candidates[3] = {g_cfgDir, g_exeDir, t};
    for (const std::wstring& c : candidates) {
        if (c.empty() || !DirExists(c)) continue;
        std::wstring safe = CliPath(c);
        if (!safe.empty()) { g_runDir = safe; break; }
    }
    return g_runDir;
}

bool SetClipboardText(const std::wstring& s) {
    if (!OpenClipboard(g_wnd)) return false;
    EmptyClipboard();
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (s.size() + 1) * sizeof(wchar_t));
    bool ok = false;
    if (h) {
        wchar_t* p = static_cast<wchar_t*>(GlobalLock(h));
        if (p) { memcpy(p, s.c_str(), (s.size() + 1) * sizeof(wchar_t)); GlobalUnlock(h); ok = SetClipboardData(CF_UNICODETEXT, h) != NULL; }
        if (!ok) GlobalFree(h);
    }
    CloseClipboard();
    return ok;
}

// ---------------------------------------------------------------------------
// Positions analysis - mirrors the engine's loadBlocks() rules
// ---------------------------------------------------------------------------
bool ParseInt(const std::wstring& t, long long& v) {
    if (t.empty()) return false;
    wchar_t* e = NULL;
    errno = 0;
    v = wcstoll(t.c_str(), &e, 10);
    return e && *e == L'\0' && errno == 0;
}

PosInfo AnalyzePositions(const std::wstring& text) {
    PosInfo info;
    int lineNo = 0;
    size_t pos = 0;
    auto fail = [&](const wchar_t* msg) {
        if (info.errors == 0) { info.firstErrLine = lineNo; info.firstErr = msg; }
        ++info.errors;
    };
    while (pos <= text.size()) {
        size_t nl = text.find(L'\n', pos);
        std::wstring line = text.substr(pos, nl == std::wstring::npos ? std::wstring::npos : nl - pos);
        pos = nl == std::wstring::npos ? text.size() + 1 : nl + 1;
        ++lineNo;
        line = Trim(line);
        if (line.empty() || line[0] == L'#') continue;
        std::vector<std::wstring> tok;
        size_t i = 0;
        while (i < line.size()) {
            while (i < line.size() && iswspace(line[i])) ++i;
            size_t j = i;
            while (j < line.size() && !iswspace(line[j])) ++j;
            if (j > i) tok.push_back(line.substr(i, j - i));
            i = j;
        }
        long long x = 0, y = 0, z = 0;
        if (tok.size() < 3 || !ParseInt(tok[0], x) || !ParseInt(tok[1], y) || !ParseInt(tok[2], z)) {
            fail(L"Expected three whole numbers: X Y Z"); continue;
        }
        if (x < -30000000LL || x > 30000000LL || z < -30000000LL || z > 30000000LL) {
            fail(L"X/Z outside Minecraft limits"); continue;
        }
        if (!((y >= 1 && y <= 4) || (y >= 123 && y <= 126))) {
            fail(L"Y must be 1\u20134 (floor) or 123\u2013126 (roof)"); continue;
        }
        bool bedrock = true;
        if (tok.size() >= 4) {
            std::wstring t = tok[3];
            for (wchar_t& c : t) c = static_cast<wchar_t>(towlower(c));
            if (t == L"other") bedrock = false;
            else if (t != L"bedrock") { fail(L"Type must be Bedrock or Other"); continue; }
        }
        ++info.total;
        if (y > 5) ++info.roof; else ++info.floor;
        if (bedrock) ++info.bedrock; else ++info.other;
    }
    if (info.total > 200 && info.errors == 0) {
        info.errors = 1; info.firstErrLine = 0; info.firstErr = L"Maximum is 200 positions";
    }
    return info;
}

const wchar_t* kEditorTemplate =
    L"# Paste the Nether bedrock positions you observed, one per line:\r\n"
    L"#   X Y Z Bedrock     (or: X Y Z Other  for a block that is NOT bedrock)\r\n"
    L"# Y must be 1-4 (Nether floor) or 123-126 (Nether roof).\r\n"
    L"# Tip: positions on BOTH the roof and the floor shrink the search a lot.\r\n";

const wchar_t* kExampleText =
    L"# Example: 24 positions that lead to world seed 765906787396911863\r\n"
    L"# Roof (Y 123-126)\r\n"
    L"18 123 -117 Other\r\n18 123 -118 Other\r\n18 123 -119 Other\r\n"
    L"33 126 -99 Other\r\n35 126 -99 Other\r\n38 126 -99 Other\r\n"
    L"19 123 -117 Bedrock\r\n19 123 -118 Bedrock\r\n19 123 -119 Bedrock\r\n"
    L"25 126 -112 Bedrock\r\n25 126 -113 Bedrock\r\n25 126 -114 Bedrock\r\n"
    L"# Floor (Y 1-4)\r\n"
    L"11 1 -111 Other\r\n11 1 -110 Other\r\n11 1 -109 Other\r\n"
    L"14 4 -97 Other\r\n14 4 -96 Other\r\n14 4 -94 Other\r\n"
    L"10 1 -111 Bedrock\r\n10 1 -110 Bedrock\r\n10 1 -109 Bedrock\r\n"
    L"11 4 -97 Bedrock\r\n11 4 -96 Bedrock\r\n11 4 -94 Bedrock\r\n";

// ---------------------------------------------------------------------------
// Log + results
// ---------------------------------------------------------------------------
void AppendLog(const std::wstring& text, COLORREF color) {
    if (!g_log || text.empty()) return;
    if (GetWindowTextLengthW(g_log) > 400000) {
        SendMessageW(g_log, EM_SETSEL, 0, 200000);
        SendMessageW(g_log, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(L""));
    }
    SendMessageW(g_log, EM_SETSEL, static_cast<WPARAM>(-1), static_cast<LPARAM>(-1));
    CHARFORMATW cf = {};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_COLOR;
    cf.crTextColor = color;
    SendMessageW(g_log, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&cf));
    SendMessageW(g_log, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(text.c_str()));
    SendMessageW(g_log, WM_VSCROLL, SB_BOTTOM, 0);
}
void LogLine(const std::wstring& t, COLORREF c) { AppendLog(t + L"\r\n", c); }
void LogGui(const std::wstring& t) { LogLine(L"[GUI] " + t, col::accent); }

void UpdateResultsTab() {
    std::wstring label = L"Results";
    if (g_resultTotal > 0) label += L" (" + FormatCount(g_resultTotal) + L")";
    HWND b = GetDlgItem(g_wnd, ID_TAB_RESULTS);
    if (WindowText(b) != label) { SetText(b, label); InvalidateRect(b, NULL, FALSE); }
}
void ResetResults() {
    g_results.clear();
    g_resultTotal = 0;
    g_resultOffset = 0;
    g_resultPartial.clear();
    ListView_SetItemCountEx(g_list, 0, 0);
    UpdateResultsTab();
}
void ConsumeResultLine(std::string line) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
    size_t a = 0;
    while (a < line.size() && (line[a] == ' ' || line[a] == '\t')) ++a;
    if (a >= line.size()) return;
    ++g_resultTotal;
    if (g_results.size() < kMaxShown) g_results.push_back(Utf8ToWide(line.c_str() + a, static_cast<int>(line.size() - a)));
}
// Reads whatever the engine appended to the results file since last time.
void LoadResultsIncrement(bool final) {
    if (g_resultPath.empty()) return;
    HANDLE f = CreateFileW(g_resultPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER pos;
    pos.QuadPart = static_cast<LONGLONG>(g_resultOffset);
    SetFilePointerEx(f, pos, NULL, FILE_BEGIN);
    char buf[65536];
    DWORD got = 0;
    int guard = 0;
    while (guard++ < 64 && ReadFile(f, buf, sizeof(buf), &got, NULL) && got > 0) {
        g_resultOffset += got;
        g_resultPartial.append(buf, got);
        size_t start = 0, nl;
        while ((nl = g_resultPartial.find('\n', start)) != std::string::npos) {
            ConsumeResultLine(g_resultPartial.substr(start, nl - start));
            start = nl + 1;
        }
        g_resultPartial.erase(0, start);
    }
    CloseHandle(f);
    if (final && !g_resultPartial.empty()) { ConsumeResultLine(g_resultPartial); g_resultPartial.clear(); }
    ListView_SetItemCountEx(g_list, static_cast<int>(g_results.size()), LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
    UpdateResultsTab();
}

void SetToast(const std::wstring& t) {
    g_toast = t;
    SetTimer(g_wnd, TM_TOAST, 2500, NULL);
    InvalidateRect(g_wnd, &g.toast, FALSE);
}

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------
std::wstring IniGet(const wchar_t* key, const wchar_t* def) {
    wchar_t buf[4096] = {};
    GetPrivateProfileStringW(L"Settings", key, def, buf, 4096, g_iniPath.c_str());
    return buf;
}
void IniSet(const wchar_t* key, const std::wstring& v) {
    WritePrivateProfileStringW(L"Settings", key, v.c_str(), g_iniPath.c_str());
}
void InitPaths() {
    g_exeDir = ModuleDir();
    wchar_t appdata[MAX_PATH] = {};
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    std::wstring dir;
    if (n && n < MAX_PATH) {
        dir = std::wstring(appdata) + L"\\NetherBedrockCracker";
        CreateDirectoryW(dir.c_str(), NULL);
        if (!DirExists(dir)) dir.clear();
    }
    g_cfgDir = dir.empty() ? g_exeDir : dir;
    g_iniPath = g_cfgDir + L"\\settings.ini";
    g_posPath = g_cfgDir + L"\\positions.txt";
#ifdef _WIN64
    g_cliPath = g_exeDir + L"\\BedrockCracker-Windows-x64.exe";
#else
    g_cliPath = g_exeDir + L"\\BedrockCracker-Windows-x86.exe";
#endif
    if (!FileExists(g_cliPath)) {
        std::wstring fb = g_exeDir + L"\\BedrockCracker.exe";
        if (FileExists(fb)) g_cliPath = fb;
    }
}
bool CliExists() { return FileExists(g_cliPath); }

// ---------------------------------------------------------------------------
// Running the engine
// ---------------------------------------------------------------------------
// Runs the CLI synchronously and captures its output (used for estimate/self-test).
bool RunCapture(const std::wstring& args, std::wstring& out, DWORD timeoutMs, DWORD* exitCode) {
    out.clear();
    std::wstring cli = CliPath(g_cliPath);
    if (cli.empty()) return false;
    SECURITY_ATTRIBUTES sa = {};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE rd = NULL, wr = NULL;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return false;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul != INVALID_HANDLE_VALUE ? nul : NULL;
    si.hStdOutput = wr;
    si.hStdError = wr;
    PROCESS_INFORMATION pi = {};
    std::wstring cmd = Quote(cli) + L" " + args;
    std::vector<wchar_t> mut(cmd.begin(), cmd.end());
    mut.push_back(L'\0');
    BOOL created = CreateProcessW(cli.c_str(), &mut[0], NULL, NULL, TRUE, CREATE_NO_WINDOW,
                                  NULL, g_exeDir.c_str(), &si, &pi);
    CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!created) { CloseHandle(rd); return false; }
    CloseHandle(pi.hThread);

    std::string raw;
    ULONGLONG t0 = GetTickCount64();
    for (;;) {
        DWORD avail = 0;
        while (PeekNamedPipe(rd, NULL, 0, NULL, &avail, NULL) && avail > 0) {
            char buf[4096];
            DWORD got = 0;
            if (!ReadFile(rd, buf, std::min<DWORD>(avail, sizeof(buf)), &got, NULL) || !got) break;
            raw.append(buf, got);
        }
        if (WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0) {
            while (PeekNamedPipe(rd, NULL, 0, NULL, &avail, NULL) && avail > 0) {
                char buf[4096];
                DWORD got = 0;
                if (!ReadFile(rd, buf, std::min<DWORD>(avail, sizeof(buf)), &got, NULL) || !got) break;
                raw.append(buf, got);
            }
            break;
        }
        if (GetTickCount64() - t0 > timeoutMs) { TerminateProcess(pi.hProcess, 1); break; }
        Sleep(5);
    }
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    if (exitCode) *exitCode = code;
    CloseHandle(pi.hProcess);
    CloseHandle(rd);
    out = Utf8ToWide(raw.data(), static_cast<int>(raw.size()));
    return true;
}

// Logs captured CLI text line by line with sensible colours.
COLORREF ClassifyLine(const std::wstring& l) {
    if (l.compare(0, 6, L"Error:") == 0) return col::danger;
    if (l.find(L"WARNING") != std::wstring::npos || l.find(L"cancelled") != std::wstring::npos) return col::warn;
    if (l.compare(0, 7, L"Results") == 0 || l.compare(0, 10, L"Self-test ") == 0 || l.compare(0, 8, L"Saved to") == 0) return col::ok;
    return col::muted;
}
bool ParseEstimateLine(const std::wstring& text, uint64_t& value) {
    size_t p = text.find(L"Naive estimated candidates");
    if (p == std::wstring::npos) return false;
    size_t colon = text.find(L':', p);
    if (colon == std::wstring::npos) return false;
    uint64_t v = 0;
    bool any = false;
    for (size_t i = colon + 1; i < text.size() && text[i] != L'\n' && text[i] != L'\r'; ++i) {
        if (iswdigit(text[i])) { v = v * 10 + static_cast<uint64_t>(text[i] - L'0'); any = true; }
        else if (text[i] != L',' && text[i] != L' ' && any) break;
    }
    value = v;
    return any;
}

bool WritePositionsFile(const std::wstring& name, std::wstring& pathOut) {
    const std::wstring& dir = SafeRunDir();
    if (dir.empty()) return false;
    pathOut = dir + L"\\" + name;
    return WriteFileBytes(pathOut, WideToUtf8(ToCrLf(WindowText(g_editor))));
}

void RefreshEstimate(bool logIt) {
    g_estState = EST_NONE;
    if (g_info.errors > 0 || g_info.total == 0) { InvalidateRect(g_wnd, &g.estimate, FALSE); return; }
    if (!CliExists()) { g_estState = EST_NOCLI; InvalidateRect(g_wnd, &g.estimate, FALSE); return; }
    std::wstring file;
    if (!WritePositionsFile(L"estimate_positions.txt", file)) { g_estState = EST_FAIL; InvalidateRect(g_wnd, &g.estimate, FALSE); return; }
    std::wstring args = L"--blocks " + Quote(file) + L" --mode " + (g_mode == 1 ? L"paper" : L"normal") + L" --estimate";
    std::wstring out;
    DWORD code = 1;
    if (logIt) LogGui(L"Estimating search size\u2026");
    if (RunCapture(args, out, 5000, &code) && code == 0 && ParseEstimateLine(out, g_estCount)) g_estState = EST_OK;
    else g_estState = EST_FAIL;
    if (logIt) {
        size_t pos = 0;
        while (pos < out.size()) {
            size_t e = out.find_first_of(L"\r\n", pos);
            std::wstring line = out.substr(pos, e == std::wstring::npos ? std::wstring::npos : e - pos);
            pos = e == std::wstring::npos ? out.size() : e + 1;
            if (!Trim(line).empty()) LogLine(line, ClassifyLine(line));
        }
        if (g_estState == EST_FAIL && out.empty()) LogLine(L"The engine did not answer.", col::danger);
    }
    InvalidateRect(g_wnd, &g.estimate, FALSE);
}

void SetPhase(Phase p) {
    g_phase = p;
    InvalidateRect(g_wnd, &g.pill, FALSE);
    InvalidateRect(g_wnd, &g.progArea, FALSE);
}

void SetBusy(bool busy) {
    g_busy = busy;
    const int ids[] = {ID_BTN_OPEN, ID_BTN_PASTE, ID_BTN_EXAMPLE, ID_BTN_CLEAR, ID_THREADS_DEC, ID_THREADS_INC,
                       ID_MODE_VANILLA, ID_MODE_PAPER, ID_OUT_WORLD, ID_OUT_STRUCT, ID_BTN_SEEDS,
                       ID_BTN_SEEDS_CLEAR, ID_BTN_SAVE, ID_LOWPRIO, ID_GPU, ID_BTN_ESTIMATE, ID_BTN_RUN, ID_BTN_SELFTEST};
    for (int id : ids) EnableWindow(GetDlgItem(g_wnd, id), !busy);
    EnableWindow(GetDlgItem(g_wnd, ID_BTN_STOP), busy);
    HWND edits[] = {g_editor, g_threads, g_maxres, g_seeds, g_save};
    for (HWND e : edits) SendMessageW(e, EM_SETREADONLY, busy, 0);
    InvalidateRect(g_wnd, NULL, FALSE);
}

void CloseChild() {
    if (g_child.process) CloseHandle(g_child.process);
    if (g_child.output) CloseHandle(g_child.output);
    if (g_child.input) CloseHandle(g_child.input);
    g_child = Child();
}

void ParseProgress(const std::wstring& s) {
    size_t p = s.rfind(L"Progress ");
    if (p == std::wstring::npos) return;
    p += 9;
    wchar_t* end = NULL;
    double v = wcstod(s.c_str() + p, &end);
    if (end == s.c_str() + p || v < 0.0 || v > 100.0) return;
    g_progress = v;
    g_haveProgress = true;
    size_t r = s.find(L"results ", p);
    if (r != std::wstring::npos) g_liveResults = wcstoull(s.c_str() + r + 8, NULL, 10);
    std::wostringstream t;
    t << std::fixed << std::setprecision(1) << v << L"% \u2013 Nether Bedrock Cracker";
    SetText(g_wnd, t.str());
}

void ProcessSegment(const std::wstring& raw) {
    std::wstring seg = Trim(raw);
    if (seg.empty()) return;
    if (seg.compare(0, 9, L"Progress ") == 0) { ParseProgress(seg); return; }
    uint64_t est = 0;
    if (ParseEstimateLine(seg, est)) { g_estCount = est; g_estState = EST_OK; InvalidateRect(g_wnd, &g.estimate, FALSE); }
    LogLine(seg, ClassifyLine(seg));
}

void AskLargeSearch() {
    g_child.askedConfirm = true;
    int ans = MessageBoxW(g_wnd,
        L"The estimated search is very large and may take a very long time.\n\n"
        L"Do you want to continue with the full 48-bit search?",
        L"Confirm large search", MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2);
    DWORD w = 0;
    if (ans == IDYES) { if (g_child.input) WriteFile(g_child.input, "y\n", 2, &w, NULL); }
    else {
        if (g_child.input) WriteFile(g_child.input, "\n", 1, &w, NULL);
        g_stopRequested = true;
        LogLine(L"Search cancelled.", col::warn);
    }
}

void HandleOutput(const char* bytes, int len) {
    g_child.pending += Utf8ToWide(bytes, len);
    for (;;) {
        size_t e = g_child.pending.find_first_of(L"\r\n");
        if (e == std::wstring::npos) break;
        std::wstring seg = g_child.pending.substr(0, e);
        g_child.pending.erase(0, e + 1);
        ProcessSegment(seg);
    }
    // The newest progress line has no terminator yet: show it right away anyway.
    if (g_child.pending.compare(0, 9, L"Progress ") == 0) ParseProgress(g_child.pending);
    if (!g_child.askedConfirm && g_child.pending.find(L"[y/N]") != std::wstring::npos) {
        LogLine(Trim(g_child.pending), col::warn);
        g_child.pending.clear();
        AskLargeSearch();
    }
}

void DrainPipe() {
    for (;;) {
        DWORD avail = 0;
        if (!g_child.output || !PeekNamedPipe(g_child.output, NULL, 0, NULL, &avail, NULL) || avail == 0) break;
        char buf[4096];
        DWORD got = 0;
        if (!ReadFile(g_child.output, buf, std::min<DWORD>(avail, sizeof(buf)), &got, NULL) || got == 0) break;
        HandleOutput(buf, static_cast<int>(got));
    }
}

void FinishChild() {
    DWORD code = 1;
    if (g_child.process) GetExitCodeProcess(g_child.process, &code);
    if (!g_child.pending.empty()) { ProcessSegment(g_child.pending); g_child.pending.clear(); }
    CloseChild();
    KillTimer(g_wnd, TM_POLL);
    g_endTick = GetTickCount64();
    LoadResultsIncrement(true);
    SetBusy(false);
    SetText(g_wnd, L"Nether Bedrock Cracker");
    if (g_stopRequested) {
        SetPhase(Phase::Stopped);
        LogGui(L"Stopped. The engine saves results in batches, so the very last few may be missing.");
    } else if (code == 0) {
        g_progress = 100.0; g_haveProgress = !g_seedListMode;
        SetPhase(Phase::Done);
        LogGui(L"Finished: " + FormatCount(g_resultTotal) + L" result(s) in " +
               FormatDuration(static_cast<double>(g_endTick - g_startTick) / 1000.0) + L".");
        if (g_resultTotal > 0) { g_tab = 1; }
    } else {
        SetPhase(Phase::Error);
        LogGui(L"The engine exited with an error. See the messages above.");
    }
    FlashWindow(g_wnd, FALSE);
    if (GetForegroundWindow() != g_wnd) {
        FLASHWINFO fi = {};
        fi.cbSize = sizeof(fi); fi.hwnd = g_wnd; fi.dwFlags = FLASHW_ALL | FLASHW_TIMERNOFG; fi.uCount = 3;
        FlashWindowEx(&fi);
    }
    SendMessageW(g_wnd, WM_APP + 1, 0, 0);  // apply tab + relayout buttons
}

void PollChild() {
    if (!g_child.process || g_inPoll) return;
    g_inPoll = true;
    DrainPipe();
    if (g_child.process && WaitForSingleObject(g_child.process, 0) == WAIT_OBJECT_0) {
        DrainPipe();
        FinishChild();
    } else if (g_child.process) {
        ULONGLONG now = GetTickCount64();
        if (!g_resultPath.empty() && now - g_lastResultsTick > 1000) {
            g_lastResultsTick = now;
            LoadResultsIncrement(false);
        }
        InvalidateRect(g_wnd, &g.progArea, FALSE);
    }
    g_inPoll = false;
}

std::wstring PickOutputPath(const std::wstring& typed, bool& changed) {
    changed = false;
    std::wstring want = MakeAbsolute(typed.empty() ? std::wstring(L"results.txt") : typed);
    std::wstring dir = DirOf(want), name = NameOf(want);
    if (!dir.empty() && !DirExists(dir)) CreateDirectoryW(dir.c_str(), NULL);
    if (!dir.empty() && DirExists(dir) && AnsiSafe(name)) {
        std::wstring d = CliPath(dir);
        if (!d.empty()) return d + L"\\" + name;
    }
    changed = true;
    const std::wstring& run = SafeRunDir();
    return run.empty() ? std::wstring() : run + L"\\results.txt";
}

bool ValidateOrWarn() {
    g_info = AnalyzePositions(ToCrLf(WindowText(g_editor)));
    if (g_info.total == 0 && g_info.errors == 0) {
        MessageBoxW(g_wnd, L"Add some bedrock positions first (paste them, open a file, or click Example).",
                    L"No positions", MB_ICONINFORMATION | MB_OK);
        SetFocus(g_editor);
        return false;
    }
    if (g_info.errors > 0) {
        std::wstring m = L"The positions contain an error";
        if (g_info.firstErrLine > 0) m += L" on line " + std::to_wstring(g_info.firstErrLine);
        m += L":\n\n" + g_info.firstErr;
        MessageBoxW(g_wnd, m.c_str(), L"Fix the positions", MB_ICONEXCLAMATION | MB_OK);
        SetFocus(g_editor);
        return false;
    }
    return true;
}

bool StartSearch() {
    if (g_child.process) return false;
    if (!CliExists()) {
        MessageBoxW(g_wnd, L"The search engine was not found next to the GUI.\n\n"
                    L"Keep BedrockCracker-Windows-x64.exe (or -x86.exe) in the same folder as this program.",
                    L"Engine missing", MB_ICONERROR | MB_OK);
        return false;
    }
    if (!ValidateOrWarn()) return false;
    std::wstring cli = CliPath(g_cliPath);
    std::wstring posFile;
    if (cli.empty() || !WritePositionsFile(L"run_positions.txt", posFile)) {
        MessageBoxW(g_wnd, L"Could not prepare a working folder for the engine.", L"Launch error", MB_ICONERROR | MB_OK);
        return false;
    }

    std::wstring seeds = Trim(WindowText(g_seeds));
    std::wstring seedsCli;
    if (!seeds.empty()) {
        seeds = MakeAbsolute(seeds);
        if (!FileExists(seeds)) {
            MessageBoxW(g_wnd, L"The selected seed-list file does not exist.", L"Invalid seed list", MB_ICONEXCLAMATION | MB_OK);
            return false;
        }
        seedsCli = CliPath(seeds);
        if (seedsCli.empty()) {
            MessageBoxW(g_wnd, L"The seed-list path contains characters the engine cannot read.\n"
                        L"Move the file to a folder with a plain English path.", L"Invalid seed list", MB_ICONEXCLAMATION | MB_OK);
            return false;
        }
    }

    bool changed = false;
    std::wstring outPath = PickOutputPath(Trim(WindowText(g_save)), changed);
    if (outPath.empty()) {
        MessageBoxW(g_wnd, L"Could not create the results file location.", L"Launch error", MB_ICONERROR | MB_OK);
        return false;
    }
    if (changed) {
        SetText(g_save, outPath);
        LogLine(L"The chosen output path has characters the engine cannot write; saving to: " + outPath, col::warn);
    }

    RefreshEstimate(false);
    bool pass_yes = false;
    if (seedsCli.empty() && g_estState == EST_OK) {
        if (g_estCount >= 1000000000ULL) {
            std::wstring m = L"This search has about " + FormatCount(g_estCount) +
                L" candidates and may run for a very long time and produce a huge results file.\n\n"
                L"Adding more bedrock positions (especially on both roof and floor) shrinks it a lot.\n\n"
                L"Start the full 48-bit search anyway?";
            if (MessageBoxW(g_wnd, m.c_str(), L"Very large search", MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) != IDYES)
                return false;
        }
        pass_yes = true;
    }

    std::wstring threads = Trim(WindowText(g_threads));
    if (threads.empty()) threads = L"0";
    std::wstring maxr = Trim(WindowText(g_maxres));
    if (maxr.empty()) maxr = L"0";

    std::wstring cmd = Quote(cli) + L" --blocks " + Quote(posFile) + L" --threads " + threads +
        L" --mode " + (g_mode == 1 ? L"paper" : L"normal") +
        L" --output " + (g_outMode == 1 ? L"structure" : L"world") +
        L" --save " + Quote(outPath);
    if (!seedsCli.empty()) cmd += L" --seed-list " + Quote(seedsCli);
    if (maxr != L"0") cmd += L" --max-results " + maxr;
    if (pass_yes) cmd += L" --yes";
    if (g_useGpu && seedsCli.empty()) cmd += L" --gpu";

    SECURITY_ATTRIBUTES sa = {};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE outR = NULL, outW = NULL, inR = NULL, inW = NULL;
    if (!CreatePipe(&outR, &outW, &sa, 0) || !SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0) ||
        !CreatePipe(&inR, &inW, &sa, 0) || !SetHandleInformation(inW, HANDLE_FLAG_INHERIT, 0)) {
        if (outR) CloseHandle(outR);
        if (outW) CloseHandle(outW);
        if (inR) CloseHandle(inR);
        if (inW) CloseHandle(inW);
        MessageBoxW(g_wnd, L"Could not create the pipes used to talk to the engine.", L"Launch error", MB_ICONERROR | MB_OK);
        return false;
    }
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = inR;
    si.hStdOutput = outW;
    si.hStdError = outW;
    PROCESS_INFORMATION pi = {};
    std::vector<wchar_t> mut(cmd.begin(), cmd.end());
    mut.push_back(L'\0');
    DWORD flags = CREATE_NO_WINDOW | (g_lowPrio ? BELOW_NORMAL_PRIORITY_CLASS : 0);
    BOOL ok = CreateProcessW(cli.c_str(), &mut[0], NULL, NULL, TRUE, flags, NULL, g_exeDir.c_str(), &si, &pi);
    CloseHandle(outW);
    CloseHandle(inR);
    if (!ok) {
        CloseHandle(outR);
        CloseHandle(inW);
        std::wstring m = L"Could not start the engine (Windows error " + std::to_wstring(GetLastError()) + L").";
        MessageBoxW(g_wnd, m.c_str(), L"Launch error", MB_ICONERROR | MB_OK);
        return false;
    }
    CloseHandle(pi.hThread);
    g_child = Child();
    g_child.process = pi.hProcess;
    g_child.output = outR;
    g_child.input = inW;

    g_resultPath = outPath;
    ResetResults();
    // Truncate stale results so we never show an old run.
    g_stopRequested = false;
    g_seedListMode = !seedsCli.empty();
    g_progress = 0.0;
    g_haveProgress = false;
    g_liveResults = 0;
    g_startTick = GetTickCount64();
    g_endTick = 0;
    g_lastResultsTick = g_startTick;
    g_tab = 0;
    SetBusy(true);
    SetPhase(Phase::Running);
    LogGui(std::wstring(g_seedListMode ? L"Checking the seed list" : L"Starting the 48-bit search") +
           L" (" + std::to_wstring(g_info.total) + L" positions)\u2026");
    SetTimer(g_wnd, TM_POLL, 50, NULL);
    SendMessageW(g_wnd, WM_APP + 1, 0, 0);
    return true;
}

void StopSearch() {
    if (!g_child.process) return;
    g_stopRequested = true;
    TerminateProcess(g_child.process, 1);
    LogGui(L"Stopping\u2026");
}

// ---------------------------------------------------------------------------
// Drawing helpers
// ---------------------------------------------------------------------------
void FillRoundRect(HDC dc, const RECT& r, int radius, COLORREF fill, COLORREF border) {
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HBRUSH br = CreateSolidBrush(fill);
    HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, br);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius * 2, radius * 2);
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(pen);
    DeleteObject(br);
}
void FillSolid(HDC dc, const RECT& r, COLORREF c) {
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, &r, b);
    DeleteObject(b);
}
void DrawTxt(HDC dc, const std::wstring& s, RECT r, HFONT f, COLORREF c, UINT fmt) {
    HGDIOBJ old = SelectObject(dc, f);
    SetTextColor(dc, c);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, s.c_str(), -1, &r, fmt | DT_NOPREFIX);
    SelectObject(dc, old);
}
const UINT kLeft = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
const UINT kRight = DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
const UINT kCenter = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;

void Dot(HDC dc, int cx, int cy, int rad, COLORREF c) {
    HBRUSH b = CreateSolidBrush(c);
    HPEN p = CreatePen(PS_SOLID, 1, c);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, p);
    Ellipse(dc, cx - rad, cy - rad, cx + rad + 1, cy + rad + 1);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
    DeleteObject(p);
}

// A little pixel-art "bedrock" tile, used as logo and as application icon.
void DrawLogo(HDC dc, int x, int y, int size) {
    static const COLORREF tiles[4] = {RGB(0x2F, 0x28, 0x26), RGB(0x3E, 0x36, 0x33), RGB(0x24, 0x1E, 0x1D), RGB(0x4B, 0x42, 0x3E)};
    static const int map[16] = {1, 0, 2, 3,  0, 3, 1, 2,  2, 1, 0, 3,  4, 4, 4, 4};  // 4 = lava
    RECT box = R(x, y, x + size, y + size);
    FillRoundRect(dc, box, std::max(2, size / 6), RGB(0x1A, 0x14, 0x13), RGB(0x55, 0x46, 0x42));
    int pad = std::max(2, size / 8), cell = (size - 2 * pad) / 4;
    for (int i = 0; i < 16; ++i) {
        int cx = x + pad + (i % 4) * cell, cy = y + pad + (i / 4) * cell;
        COLORREF c = map[i] == 4 ? ((i % 2) ? col::accent : col::accentLo) : tiles[map[i]];
        RECT r = R(cx, cy, cx + cell - (cell > 6 ? 1 : 0), cy + cell - (cell > 6 ? 1 : 0));
        FillSolid(dc, r, c);
    }
}
HICON MakeIcon(int size) {
    HDC screen = GetDC(NULL);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP color = CreateCompatibleBitmap(screen, size, size);
    HBITMAP mask = CreateBitmap(size, size, 1, 1, NULL);
    HGDIOBJ old = SelectObject(mem, color);
    RECT all = R(0, 0, size, size);
    FillSolid(mem, all, RGB(0x1A, 0x14, 0x13));
    DrawLogo(mem, 0, 0, size);
    SelectObject(mem, mask);
    FillSolid(mem, all, RGB(0, 0, 0));
    SelectObject(mem, old);
    ICONINFO ii = {};
    ii.fIcon = TRUE;
    ii.hbmColor = color;
    ii.hbmMask = mask;
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(color);
    DeleteObject(mask);
    DeleteDC(mem);
    ReleaseDC(NULL, screen);
    return icon;
}

// ---------------------------------------------------------------------------
// Owner-drawn buttons
// ---------------------------------------------------------------------------
Kind KindOf(int id) {
    for (const BtnDef& b : kButtons) if (b.id == id) return b.kind;
    return K_SECONDARY;
}
bool IsSelected(int id) {
    switch (id) {
    case ID_MODE_VANILLA: return g_mode == 0;
    case ID_MODE_PAPER: return g_mode == 1;
    case ID_OUT_WORLD: return g_outMode == 0;
    case ID_OUT_STRUCT: return g_outMode == 1;
    case ID_TAB_LOG: return g_tab == 0;
    case ID_TAB_RESULTS: return g_tab == 1;
    case ID_LOWPRIO: return g_lowPrio;
    case ID_GPU: return g_useGpu;
    }
    return false;
}
COLORREF Backdrop(int id) {
    switch (id) {
    case ID_BTN_SELFTEST: return col::header;
    case ID_TAB_LOG: case ID_TAB_RESULTS: case ID_BTN_COPYSEL: case ID_BTN_COPYALL:
    case ID_BTN_OPENFILE: case ID_BTN_COPYLOG: case ID_BTN_CLEARLOG: return col::bg;
    }
    return col::card;
}

void DrawButton(const DRAWITEMSTRUCT* d) {
    const int id = static_cast<int>(d->CtlID);
    const Kind kind = KindOf(id);
    const bool disabled = (d->itemState & ODS_DISABLED) != 0;
    const bool pressed = (d->itemState & ODS_SELECTED) != 0;
    const bool hot = (g_hot == id) && !disabled;
    const bool focus = (d->itemState & ODS_FOCUS) != 0;
    const bool sel = IsSelected(id);
    const int w = RW(d->rcItem), h = RH(d->rcItem);
    wchar_t buf[128] = {};
    GetWindowTextW(d->hwndItem, buf, 128);

    HDC mem = CreateCompatibleDC(d->hDC);
    HBITMAP bmp = CreateCompatibleBitmap(d->hDC, w, h);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    RECT all = R(0, 0, w, h);
    FillSolid(mem, all, Backdrop(id));
    const int rad = S(6);
    HFONT font = g_fUi;
    COLORREF fg = col::text;

    switch (kind) {
    case K_PRIMARY: {
        COLORREF fill = disabled ? col::disabledBg : pressed ? col::accentLo : hot ? col::accentHi : col::accent;
        fg = disabled ? col::dim : col::onAccent;
        FillRoundRect(mem, all, rad, fill, disabled ? col::cardEdge : fill);
        font = g_fBold;
        break;
    }
    case K_DANGER: {
        COLORREF fill = disabled ? col::disabledBg : pressed ? col::dangerBg : hot ? col::dangerHi : col::dangerBg;
        fg = disabled ? col::dim : col::danger;
        FillRoundRect(mem, all, rad, fill, disabled ? col::cardEdge : col::danger);
        font = g_fBold;
        break;
    }
    case K_SECONDARY: case K_STEP: {
        COLORREF fill = disabled ? col::disabledBg : pressed ? col::btnLo : hot ? col::btnHi : col::btn;
        fg = disabled ? col::dim : col::text;
        FillRoundRect(mem, all, rad, fill, focus ? col::accent : col::fieldEdge);
        if (kind == K_STEP) font = g_fBold;
        break;
    }
    case K_GHOST: {
        fg = disabled ? col::dim : hot ? col::text : col::muted;
        if (hot || pressed) FillRoundRect(mem, all, rad, col::btn, col::fieldEdge);
        else if (focus) FillRoundRect(mem, all, rad, col::header, col::accent);
        break;
    }
    case K_SEG: {
        COLORREF fill = sel ? (disabled ? col::accentDim : col::accent) : (hot ? col::btnHi : col::field);
        COLORREF border = sel ? fill : (focus ? col::accent : col::fieldEdge);
        fg = sel ? (disabled ? col::muted : col::onAccent) : (disabled ? col::dim : col::muted);
        if (hot && !sel) fg = col::text;
        if (pressed && !sel) fill = col::btnLo;
        FillRoundRect(mem, all, rad, fill, border);
        if (sel) font = g_fBold;
        break;
    }
    case K_TAB: {
        fg = sel ? col::text : hot ? col::text : col::muted;
        font = sel ? g_fBold : g_fUi;
        if (sel) {
            RECT line = R(S(4), h - S(3), w - S(4), h - S(1));
            FillSolid(mem, line, col::accent);
        }
        break;
    }
    case K_TOGGLE: {
        const int tw = S(34), th = S(18);
        RECT track = R(0, (h - th) / 2, tw, (h - th) / 2 + th);
        COLORREF tc = sel ? (disabled ? col::accentDim : col::accent) : col::btn;
        FillRoundRect(mem, track, th / 2, tc, sel ? tc : col::fieldEdge);
        int kd = th - S(6);
        int kx = sel ? tw - kd - S(3) : S(3);
        Dot(mem, kx + kd / 2, track.top + th / 2, kd / 2, disabled ? col::muted : (sel ? col::onAccent : col::muted));
        RECT tr = R(tw + S(10), 0, w, h);
        DrawTxt(mem, buf, tr, g_fUi, disabled ? col::dim : (hot ? col::text : col::muted), kLeft);
        if (focus) {
            RECT fr = R(0, 0, w, h);
            HPEN p = CreatePen(PS_DOT, 1, col::accent);
            HGDIOBJ op = SelectObject(mem, p), ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
            Rectangle(mem, fr.left, fr.top, fr.right, fr.bottom);
            SelectObject(mem, op);
            SelectObject(mem, ob);
            DeleteObject(p);
        }
        BitBlt(d->hDC, d->rcItem.left, d->rcItem.top, w, h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldBmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        return;
    }
    }

    // Icon (play / stop) next to the label for the two big action buttons.
    int iconW = 0;
    if (id == ID_BTN_RUN || id == ID_BTN_STOP) iconW = S(12) + S(8);
    HGDIOBJ of = SelectObject(mem, font);
    SIZE ext = {};
    GetTextExtentPoint32W(mem, buf, static_cast<int>(wcslen(buf)), &ext);
    SelectObject(mem, of);
    int total = iconW + ext.cx;
    int x0 = (w - total) / 2;
    if (iconW) {
        int ic = S(12), iy = (h - ic) / 2;
        HBRUSH b = CreateSolidBrush(fg);
        HPEN p = CreatePen(PS_SOLID, 1, fg);
        HGDIOBJ ob = SelectObject(mem, b), op = SelectObject(mem, p);
        if (id == ID_BTN_RUN) {
            POINT tri[3] = {{x0, iy}, {x0, iy + ic}, {x0 + ic, iy + ic / 2}};
            Polygon(mem, tri, 3);
        } else {
            Rectangle(mem, x0, iy, x0 + ic, iy + ic);
        }
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(b);
        DeleteObject(p);
    }
    RECT tr = R(x0 + iconW, 0, w, h);
    DrawTxt(mem, buf, tr, font, fg, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    if (pressed && kind != K_TAB) { /* subtle press feedback handled by colour */ }

    BitBlt(d->hDC, d->rcItem.left, d->rcItem.top, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

LRESULT CALLBACK ButtonProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    const int id = GetDlgCtrlID(h);
    switch (m) {
    case WM_MOUSEMOVE:
        if (g_hot != id) {
            int old = g_hot;
            g_hot = id;
            TRACKMOUSEEVENT t = {};
            t.cbSize = sizeof(t); t.dwFlags = TME_LEAVE; t.hwndTrack = h;
            TrackMouseEvent(&t);
            InvalidateRect(h, NULL, FALSE);
            if (old) { HWND o = GetDlgItem(g_wnd, old); if (o) InvalidateRect(o, NULL, FALSE); }
        }
        break;
    case WM_MOUSELEAVE:
        if (g_hot == id) { g_hot = 0; InvalidateRect(h, NULL, FALSE); }
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_SETCURSOR:
        if (IsWindowEnabled(h)) { SetCursor(LoadCursorW(NULL, IDC_HAND)); return TRUE; }
        break;
    }
    return CallWindowProcW(g_btnProc, h, m, w, l);
}

// Edit controls: add Ctrl+A (select all) which the classic EDIT class lacks.
LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_KEYDOWN && w == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
        SendMessageW(h, EM_SETSEL, 0, static_cast<LPARAM>(-1));
        return 0;
    }
    if (m == WM_CHAR && w == 1) return 0;
    return CallWindowProcW(g_editProc, h, m, w, l);
}

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------
void Place(int id, int x, int y, int w, int h) {
    HWND c = GetDlgItem(g_wnd, id);
    if (c) SetWindowPos(c, NULL, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}
void PlaceEdit(HWND e, const RECT& frame, int padX, bool multiline) {
    int x = frame.left + padX, w = RW(frame) - 2 * padX;
    if (multiline) {
        int pad = S(8);
        SetWindowPos(e, NULL, x, frame.top + pad, w, RH(frame) - 2 * pad, SWP_NOZORDER | SWP_NOACTIVATE);
        return;
    }
    HDC dc = GetDC(g_wnd);
    HGDIOBJ old = SelectObject(dc, g_fUi);
    TEXTMETRICW tm = {};
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, old);
    ReleaseDC(g_wnd, dc);
    int th = tm.tmHeight + 1;
    SetWindowPos(e, NULL, x, frame.top + (RH(frame) - th) / 2, w, th, SWP_NOZORDER | SWP_NOACTIVATE);
}

void ApplyTab() {
    const bool log = (g_tab == 0);
    ShowWindow(g_log, log ? SW_SHOW : SW_HIDE);
    ShowWindow(g_list, log ? SW_HIDE : SW_SHOW);
    const int logTools[] = {ID_BTN_COPYLOG, ID_BTN_CLEARLOG};
    const int resTools[] = {ID_BTN_COPYSEL, ID_BTN_COPYALL, ID_BTN_OPENFILE};
    for (int id : logTools) ShowWindow(GetDlgItem(g_wnd, id), log ? SW_SHOW : SW_HIDE);
    for (int id : resTools) ShowWindow(GetDlgItem(g_wnd, id), log ? SW_HIDE : SW_SHOW);
    InvalidateRect(GetDlgItem(g_wnd, ID_TAB_LOG), NULL, FALSE);
    InvalidateRect(GetDlgItem(g_wnd, ID_TAB_RESULTS), NULL, FALSE);
    InvalidateRect(g_wnd, NULL, FALSE);
}

void Layout(int w, int h) {
    if (w <= 0 || h <= 0) return;
    const int M = S(20), G = S(12), P = S(16);
    const int headerH = S(64);

    g.header = R(0, 0, w, headerH);
    const int pillW = S(132), pillH = S(28);
    g.pill = R(w - M - pillW, (headerH - pillH) / 2, w - M, (headerH + pillH) / 2);
    Place(ID_BTN_SELFTEST, g.pill.left - S(10) - S(92), (headerH - S(28)) / 2, S(92), S(28));

    const int topY = headerH + G, topH = S(280);
    const int avail = w - 2 * M - G;
    const int leftW = avail * 52 / 100;
    g.coords = R(M, topY, M + leftW, topY + topH);
    g.opts = R(g.coords.right + G, topY, w - M, topY + topH);
    g.action = R(M, g.coords.bottom + G, w - M, g.coords.bottom + G + S(60));
    g.bottom = R(M, g.action.bottom + G, w - M, h - M);

    // --- coordinates card
    {
        int cx = g.coords.left + P, cr = g.coords.right - P, cy = g.coords.top + P;
        g.coordsTitle = R(cx, cy, cx + S(170), cy + S(26));
        const int ids[4] = {ID_BTN_CLEAR, ID_BTN_EXAMPLE, ID_BTN_PASTE, ID_BTN_OPEN};
        const int ws[4] = {S(56), S(72), S(58), S(66)};
        int x = cr;
        for (int i = 0; i < 4; ++i) { x -= ws[i]; Place(ids[i], x, cy, ws[i], S(26)); x -= S(6); }
        int ey = cy + S(34);
        int footer = S(46);
        g.editorFrame = R(cx, ey, cr, g.coords.bottom - P - footer - S(6));
        g.summary = R(cx, g.editorFrame.bottom + S(6), cr, g.editorFrame.bottom + S(6) + S(21));
        g.estimate = R(cx, g.summary.bottom + S(1), cr, g.summary.bottom + S(1) + S(21));
        PlaceEdit(g_editor, g.editorFrame, S(10), true);
    }
    // --- options card
    {
        int ox = g.opts.left + P, orr = g.opts.right - P, oy = g.opts.top + P;
        g.optsTitle = R(ox, oy, ox + S(170), oy + S(22));
        const int rowStep = S(28), rowH = S(24), row0 = oy + S(30);
        g.labelX = ox;
        for (int i = 0; i < 8; ++i) g.rowY[i] = row0 + i * rowStep;
        const int fx = ox + S(122);
        int y = g.rowY[0];
        Place(ID_THREADS_DEC, fx, y, S(26), rowH);
        g.fThreads = R(fx + S(30), y, fx + S(30) + S(64), y + rowH);
        PlaceEdit(g_threads, g.fThreads, S(10), false);
        Place(ID_THREADS_INC, g.fThreads.right + S(4), y, S(26), rowH);
        g.hintThreads = R(g.fThreads.right + S(38), y, orr, y + rowH);

        y = g.rowY[1];
        Place(ID_MODE_VANILLA, fx, y, S(92), rowH);
        Place(ID_MODE_PAPER, fx + S(98), y, S(104), rowH);
        y = g.rowY[2];
        Place(ID_OUT_WORLD, fx, y, S(92), rowH);
        Place(ID_OUT_STRUCT, fx + S(98), y, S(112), rowH);

        y = g.rowY[3];
        g.fMax = R(fx, y, fx + S(110), y + rowH);
        PlaceEdit(g_maxres, g.fMax, S(10), false);
        g.hintMax = R(g.fMax.right + S(10), y, orr, y + rowH);

        y = g.rowY[4];
        Place(ID_BTN_SEEDS_CLEAR, orr - S(26), y, S(26), rowH);
        Place(ID_BTN_SEEDS, orr - S(26) - S(6) - S(74), y, S(74), rowH);
        g.fSeeds = R(fx, y, orr - S(26) - S(6) - S(74) - S(6), y + rowH);
        PlaceEdit(g_seeds, g.fSeeds, S(10), false);

        y = g.rowY[5];
        Place(ID_BTN_SAVE, orr - S(74), y, S(74), rowH);
        g.fSave = R(fx, y, orr - S(74) - S(6), y + rowH);
        PlaceEdit(g_save, g.fSave, S(10), false);

        Place(ID_LOWPRIO, ox, g.rowY[6], orr - ox, rowH);
        Place(ID_GPU, ox, g.rowY[7], orr - ox, rowH);
    }
    // --- action bar
    {
        int ay = g.action.top + S(11), bh = S(38), x = g.action.left + P;
        Place(ID_BTN_ESTIMATE, x, ay, S(100), bh);
        Place(ID_BTN_RUN, x + S(108), ay, S(150), bh);
        Place(ID_BTN_STOP, x + S(266), ay, S(92), bh);
        int px = x + S(366) + S(14);
        g.progArea = R(px, g.action.top + S(8), g.action.right - P, g.action.bottom - S(8));
        g.progLine = R(g.progArea.left, g.progArea.top, g.progArea.right, g.progArea.top + S(22));
        g.progMeta = g.progLine;
        g.progTrack = R(g.progArea.left, g.progArea.top + S(30), g.progArea.right, g.progArea.top + S(30) + S(10));
    }
    // --- bottom panel
    {
        int l = g.bottom.left, r = g.bottom.right, t = g.bottom.top;
        g.tabsRow = R(l, t, r, t + S(32));
        Place(ID_TAB_LOG, l, t, S(112), S(32));
        Place(ID_TAB_RESULTS, l + S(114), t, S(150), S(32));
        int x = r;
        const int logTools[2] = {ID_BTN_CLEARLOG, ID_BTN_COPYLOG};
        const int logW[2] = {S(82), S(82)};
        for (int i = 0; i < 2; ++i) { x -= logW[i]; Place(logTools[i], x, t + S(3), logW[i], S(26)); x -= S(6); }
        x = r;
        const int resTools[3] = {ID_BTN_OPENFILE, ID_BTN_COPYALL, ID_BTN_COPYSEL};
        const int resW[3] = {S(84), S(80), S(112)};
        for (int i = 0; i < 3; ++i) { x -= resW[i]; Place(resTools[i], x, t + S(3), resW[i], S(26)); x -= S(6); }
        g.toast = R(l + S(280), t, x - S(4), t + S(32));
        g.content = R(l, t + S(36), r, g.bottom.bottom);
        PlaceEdit(g_log, g.content, S(10), true);
        SetWindowPos(g_list, NULL, g.content.left + 1, g.content.top + 1, RW(g.content) - 2, RH(g.content) - 2,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        ListView_SetColumnWidth(g_list, 0, S(84));
        ListView_SetColumnWidth(g_list, 1, std::max(S(100), RW(g.content) - S(84) - S(24)));
    }
    InvalidateRect(g_wnd, NULL, FALSE);
}

// ---------------------------------------------------------------------------
// Painting
// ---------------------------------------------------------------------------
void DrawCard(HDC dc, const RECT& r) { FillRoundRect(dc, r, S(8), col::card, col::cardEdge); }
void DrawField(HDC dc, const RECT& r, HWND edit) {
    bool focused = edit && GetFocus() == edit;
    FillRoundRect(dc, r, S(6), col::field, focused ? col::accent : col::fieldEdge);
}

void PaintWindow(HDC dc, const RECT& client) {
    FillSolid(dc, client, col::bg);

    // Header
    FillSolid(dc, g.header, col::header);
    RECT line = R(0, g.header.bottom - 1, RW(client), g.header.bottom);
    FillSolid(dc, line, col::cardEdge);
    int logo = S(40);
    DrawLogo(dc, S(20), (RH(g.header) - logo) / 2, logo);
    DrawTxt(dc, L"Nether Bedrock Cracker", R(S(70), S(8), S(520), S(36)), g_fTitle, col::text, kLeft);
    DrawTxt(dc, L"Find a Nether world seed from the bedrock pattern of its roof and floor",
            R(S(71), S(35), S(700), S(54)), g_fSmall, col::muted, kLeft);

    // Status pill
    {
        COLORREF c = col::muted;
        const wchar_t* t = L"Ready";
        switch (g_phase) {
        case Phase::Running: c = col::accent; t = L"Searching"; break;
        case Phase::Done: c = col::ok; t = L"Completed"; break;
        case Phase::Stopped: c = col::warn; t = L"Stopped"; break;
        case Phase::Error: c = col::danger; t = L"Error"; break;
        default: break;
        }
        FillRoundRect(dc, g.pill, RH(g.pill) / 2, col::field, c);
        Dot(dc, g.pill.left + S(15), (g.pill.top + g.pill.bottom) / 2, S(4), c);
        RECT tr = R(g.pill.left + S(28), g.pill.top, g.pill.right - S(8), g.pill.bottom);
        DrawTxt(dc, t, tr, g_fBold, col::text, kLeft);
    }

    // Coordinates card
    DrawCard(dc, g.coords);
    DrawTxt(dc, L"BEDROCK POSITIONS", g.coordsTitle, g_fBold, col::muted, kLeft);
    DrawField(dc, g.editorFrame, g_editor);
    {
        std::wstring s;
        COLORREF c = col::muted, dot = col::dim;
        if (g_info.errors > 0) {
            s = g_info.firstErrLine > 0 ? L"Line " + std::to_wstring(g_info.firstErrLine) + L": " + g_info.firstErr : g_info.firstErr;
            if (g_info.errors > 1) s += L"  (+" + std::to_wstring(g_info.errors - 1) + L" more)";
            c = col::danger; dot = col::danger;
        } else if (g_info.total == 0) {
            s = L"Waiting for positions\u2026";
        } else {
            s = std::to_wstring(g_info.total) + L" positions  \u00B7  " + std::to_wstring(g_info.roof) + L" roof  \u00B7  " +
                std::to_wstring(g_info.floor) + L" floor  \u00B7  " + std::to_wstring(g_info.bedrock) + L" bedrock  \u00B7  " +
                std::to_wstring(g_info.other) + L" other";
            c = col::text; dot = col::ok;
        }
        Dot(dc, g.summary.left + S(5), (g.summary.top + g.summary.bottom) / 2, S(4), dot);
        RECT tr = R(g.summary.left + S(18), g.summary.top, g.summary.right, g.summary.bottom);
        DrawTxt(dc, s, tr, g_fUi, c, kLeft);

        std::wstring label = L"Estimated candidates", val, note;
        COLORREF vc = col::dim;
        if (g_estState == EST_OK) {
            val = g_estCount == 0 ? L"< 1 expected" : L"\u2248 " + FormatCount(g_estCount);
            if (g_estCount == 0) { note = L"very strongly constrained"; vc = col::ok; }
            else if (g_estCount < 1000000ULL) { note = L"well constrained"; vc = col::ok; }
            else if (g_estCount < 1000000000ULL) { note = L"loosely constrained"; vc = col::warn; }
            else { note = L"too loose \u2013 add more positions"; vc = col::danger; }
        } else if (g_estState == EST_NOCLI) {
            val = L"engine not found"; vc = col::danger;
        } else if (g_estState == EST_FAIL) {
            val = L"unavailable"; vc = col::warn;
        } else {
            val = L"\u2013";
        }
        RECT er = g.estimate;
        Dot(dc, er.left + S(5), (er.top + er.bottom) / 2, S(4), vc);
        RECT lr = R(er.left + S(18), er.top, er.left + S(150), er.bottom);
        DrawTxt(dc, label, lr, g_fUi, col::muted, kLeft);
        RECT vr = R(er.left + S(150), er.top, er.right, er.bottom);
        DrawTxt(dc, val, vr, g_fBold, vc == col::dim ? col::muted : col::text, kLeft);
        if (!note.empty()) {
            HGDIOBJ of = SelectObject(dc, g_fBold);
            SIZE sz = {};
            GetTextExtentPoint32W(dc, val.c_str(), static_cast<int>(val.size()), &sz);
            SelectObject(dc, of);
            RECT nr = R(er.left + S(150) + sz.cx + S(10), er.top, er.right, er.bottom);
            if (nr.left < nr.right) DrawTxt(dc, L"\u00B7 " + note, nr, g_fSmall, vc, kLeft);
        }
    }

    // Options card
    DrawCard(dc, g.opts);
    DrawTxt(dc, L"SEARCH OPTIONS", g.optsTitle, g_fBold, col::muted, kLeft);
    {
        const wchar_t* labels[6] = {L"Threads", L"Generation", L"Result type", L"Max results", L"Seed list (optional)", L"Save results to"};
        for (int i = 0; i < 6; ++i) {
            RECT lr = R(g.labelX, g.rowY[i], g.labelX + S(118), g.rowY[i] + S(26));
            DrawTxt(dc, labels[i], lr, g_fUi, col::muted, kLeft);
        }
        DrawField(dc, g.fThreads, g_threads);
        DrawField(dc, g.fMax, g_maxres);
        DrawField(dc, g.fSeeds, g_seeds);
        DrawField(dc, g.fSave, g_save);
        SYSTEM_INFO si = {};
        GetSystemInfo(&si);
        DrawTxt(dc, L"0 = automatic (" + std::to_wstring(si.dwNumberOfProcessors) + L" logical cores)", g.hintThreads, g_fSmall, col::dim, kLeft);
        DrawTxt(dc, L"0 = unlimited", g.hintMax, g_fSmall, col::dim, kLeft);
    }

    // Action bar
    DrawCard(dc, g.action);
    {
        std::wstring status, meta;
        COLORREF sc = col::text;
        const bool running = (g_phase == Phase::Running);
        ULONGLONG now = GetTickCount64();
        double elapsed = 0.0;
        if (g_startTick) elapsed = static_cast<double>((running ? now : g_endTick) - g_startTick) / 1000.0;
        switch (g_phase) {
        case Phase::Idle:
            status = L"Ready \u2013 add positions, then press Start search"; sc = col::muted; break;
        case Phase::Running: {
            if (g_seedListMode) status = L"Checking your seed list\u2026";
            else if (!g_haveProgress) status = L"Starting\u2026 (first progress update can take a moment)";
            else { std::wostringstream o; o << L"Searching the 48-bit space \u2013 " << std::fixed << std::setprecision(2) << g_progress << L" %"; status = o.str(); }
            break; }
        case Phase::Done: status = L"Completed \u2013 " + FormatCount(g_resultTotal) + L" result(s)"; sc = col::ok; break;
        case Phase::Stopped: status = L"Stopped by you"; sc = col::warn; break;
        case Phase::Error: status = L"The engine reported an error \u2013 see the activity log"; sc = col::danger; break;
        }
        if (g_phase != Phase::Idle) {
            meta = L"Elapsed " + FormatDuration(elapsed);
            if (running && g_haveProgress && g_progress >= 0.05 && elapsed > 2.0)
                meta += L"   \u00B7   ETA " + FormatDuration(elapsed * (100.0 - g_progress) / g_progress);
            uint64_t shown = running ? g_liveResults : g_resultTotal;
            meta += L"   \u00B7   Results " + FormatCount(shown);
        }
        RECT sr = g.progLine;
        sr.right = sr.left + RW(g.progLine) * 6 / 10;
        DrawTxt(dc, status, sr, g_fBold, sc, kLeft);
        RECT mr = g.progLine;
        mr.left = sr.right;
        DrawTxt(dc, meta, mr, g_fSmall, col::muted, kRight);

        FillRoundRect(dc, g.progTrack, RH(g.progTrack) / 2, col::field, col::fieldEdge);
        RECT inner = R(g.progTrack.left + 1, g.progTrack.top + 1, g.progTrack.right - 1, g.progTrack.bottom - 1);
        int iw = RW(inner);
        COLORREF fill = g_phase == Phase::Error ? col::danger : g_phase == Phase::Stopped ? col::warn : g_phase == Phase::Done ? col::ok : col::accent;
        if (running && (!g_haveProgress || g_seedListMode)) {
            int seg = iw / 4;
            double t = static_cast<double>(now % 1600) / 1600.0;
            double ping = t < 0.5 ? t * 2.0 : (1.0 - t) * 2.0;
            int x = inner.left + static_cast<int>(ping * (iw - seg));
            RECT fr = R(x, inner.top, x + seg, inner.bottom);
            FillRoundRect(dc, fr, RH(fr) / 2, fill, fill);
        } else {
            double p = (g_phase == Phase::Done) ? 100.0 : (g_haveProgress ? g_progress : 0.0);
            int fw = static_cast<int>(iw * p / 100.0);
            if (p > 0.0 && fw < RH(inner)) fw = RH(inner);
            if (fw > 0) { RECT fr = R(inner.left, inner.top, inner.left + fw, inner.bottom); FillRoundRect(dc, fr, RH(fr) / 2, fill, fill); }
        }
    }

    // Bottom panel
    FillRoundRect(dc, g.content, S(8), col::field, col::cardEdge);
    if (!g_toast.empty()) DrawTxt(dc, g_toast, g.toast, g_fSmall, col::ok, kRight);
    if (g_tab == 1 && g_results.empty()) {
        RECT r = g.content;
        DrawTxt(dc, g_phase == Phase::Running ? L"Waiting for results\u2026" : L"No results yet. Seeds found by a search appear here.", r, g_fUi, col::dim, kCenter);
    }
}

// ---------------------------------------------------------------------------
// Controls
// ---------------------------------------------------------------------------
HFONT MakeFont(const wchar_t* face, int pt, int weight) {
    LOGFONTW lf = {};
    lf.lfHeight = -MulDiv(pt, g_dpi, 72);
    lf.lfWeight = weight;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    wcsncpy(lf.lfFaceName, face, LF_FACESIZE - 1);
    return CreateFontIndirectW(&lf);
}

HWND MakeEdit(int id, DWORD style, HFONT font) {
    HWND h = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, 0, 0, 10, 10, g_wnd,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(NULL), NULL);
    SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    if (!g_editProc) g_editProc = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(h, GWLP_WNDPROC));
    SetWindowLongPtrW(h, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(EditProc));
    return h;
}

void CreateControls() {
    g_fUi = MakeFont(L"Segoe UI", 9, FW_NORMAL);
    g_fBold = MakeFont(L"Segoe UI", 9, FW_SEMIBOLD);
    g_fSmall = MakeFont(L"Segoe UI", 8, FW_NORMAL);
    g_fTitle = MakeFont(L"Segoe UI", 15, FW_SEMIBOLD);
    g_fMono = MakeFont(L"Consolas", 10, FW_NORMAL);
    g_brField = CreateSolidBrush(col::field);

    g_editor = MakeEdit(ID_EDITOR, ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL, g_fMono);
    SendMessageW(g_editor, EM_SETLIMITTEXT, 200000, 0);
    g_threads = MakeEdit(ID_THREADS, ES_AUTOHSCROLL | ES_NUMBER | ES_CENTER, g_fUi);
    SendMessageW(g_threads, EM_SETLIMITTEXT, 4, 0);
    g_maxres = MakeEdit(ID_MAXRES, ES_AUTOHSCROLL | ES_NUMBER, g_fUi);
    SendMessageW(g_maxres, EM_SETLIMITTEXT, 12, 0);
    g_seeds = MakeEdit(ID_SEEDS, ES_AUTOHSCROLL, g_fUi);
    g_save = MakeEdit(ID_SAVE, ES_AUTOHSCROLL, g_fUi);

    for (const BtnDef& b : kButtons) {
        HWND h = CreateWindowExW(0, L"BUTTON", b.text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 10, 10, g_wnd,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(b.id)), GetModuleHandleW(NULL), NULL);
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(g_fUi), TRUE);
        if (!g_btnProc) g_btnProc = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(h, GWLP_WNDPROC));
        SetWindowLongPtrW(h, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(ButtonProc));
    }

    // Rich edit log (falls back to the older control when msftedit is missing).
    if (!LoadLibraryW(L"Msftedit.dll")) { LoadLibraryW(L"Riched20.dll"); g_richClass = L"RichEdit20W"; }
    g_log = CreateWindowExW(0, g_richClass, L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
                            ES_AUTOVSCROLL | ES_NOHIDESEL, 0, 0, 10, 10, g_wnd,
                            reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_LOG)), GetModuleHandleW(NULL), NULL);
    SendMessageW(g_log, WM_SETFONT, reinterpret_cast<WPARAM>(g_fMono), TRUE);
    SendMessageW(g_log, EM_SETBKGNDCOLOR, 0, col::field);
    SendMessageW(g_log, EM_EXLIMITTEXT, 0, 2000000);

    g_list = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_TABSTOP | LVS_REPORT | LVS_OWNERDATA | LVS_NOCOLUMNHEADER |
                             LVS_SHOWSELALWAYS, 0, 0, 10, 10, g_wnd,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_LIST)), GetModuleHandleW(NULL), NULL);
    SendMessageW(g_list, WM_SETFONT, reinterpret_cast<WPARAM>(g_fMono), TRUE);
    ListView_SetExtendedListViewStyle(g_list, LVS_EX_FULLROWSELECT);
    ListView_SetBkColor(g_list, col::field);
    ListView_SetTextBkColor(g_list, col::field);
    ListView_SetTextColor(g_list, col::text);
    LVCOLUMNW c = {};
    c.mask = LVCF_WIDTH | LVCF_TEXT;
    c.cx = 80; c.pszText = const_cast<LPWSTR>(L"#");
    ListView_InsertColumn(g_list, 0, &c);
    c.pszText = const_cast<LPWSTR>(L"Seed");
    ListView_InsertColumn(g_list, 1, &c);
}

void LoadSettings() {
    SetText(g_threads, IniGet(L"Threads", L"0"));
    SetText(g_maxres, IniGet(L"MaxResults", L"0"));
    SetText(g_seeds, IniGet(L"SeedList", L""));
    SetText(g_save, IniGet(L"SaveTo", L""));
    if (Trim(WindowText(g_save)).empty()) SetText(g_save, g_exeDir + L"\\results.txt");
    g_mode = IniGet(L"Mode", L"0") == L"1" ? 1 : 0;
    g_outMode = IniGet(L"Output", L"0") == L"1" ? 1 : 0;
    g_lowPrio = IniGet(L"LowPriority", L"1") != L"0";
    g_useGpu = IniGet(L"UseGpu", L"0") == L"1";
    std::string bytes;
    std::wstring text;
    if (ReadFileBytes(g_posPath, bytes, 4u << 20) && !bytes.empty()) {
        size_t off = (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF) ? 3 : 0;
        text = Utf8ToWide(bytes.data() + off, static_cast<int>(bytes.size() - off));
    }
    SetText(g_editor, text.empty() ? std::wstring(kEditorTemplate) : ToCrLf(text));
}

void SaveSettings() {
    IniSet(L"Threads", Trim(WindowText(g_threads)));
    IniSet(L"MaxResults", Trim(WindowText(g_maxres)));
    IniSet(L"SeedList", Trim(WindowText(g_seeds)));
    IniSet(L"SaveTo", Trim(WindowText(g_save)));
    IniSet(L"Mode", std::to_wstring(g_mode));
    IniSet(L"Output", std::to_wstring(g_outMode));
    IniSet(L"LowPriority", g_lowPrio ? L"1" : L"0");
    IniSet(L"UseGpu", g_useGpu ? L"1" : L"0");
    WriteFileBytes(g_posPath, WideToUtf8(ToCrLf(WindowText(g_editor))));
}

void Revalidate() {
    g_info = AnalyzePositions(ToCrLf(WindowText(g_editor)));
    InvalidateRect(g_wnd, &g.summary, FALSE);
    if (!g_busy) RefreshEstimate(false);
    else InvalidateRect(g_wnd, &g.estimate, FALSE);
}
void ScheduleValidate() { SetTimer(g_wnd, TM_VALIDATE, 350, NULL); }

bool BrowseFile(HWND target, bool save) {
    wchar_t path[32768] = {};
    std::wstring cur = Trim(WindowText(target));
    if (!cur.empty()) lstrcpynW(path, cur.c_str(), 32768);
    OPENFILENAMEW o = {};
    o.lStructSize = sizeof(o);
    o.hwndOwner = g_wnd;
    o.lpstrFile = path;
    o.nMaxFile = 32768;
    o.lpstrFilter = L"Text files (*.txt)\0*.txt\0All files (*.*)\0*.*\0\0";
    o.nFilterIndex = 1;
    o.lpstrDefExt = L"txt";
    o.Flags = OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    BOOL okk = save ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o);
    if (okk) SetText(target, path);
    return okk != 0;
}

void LoadPositionsFile(const std::wstring& path) {
    std::string bytes;
    if (!ReadFileBytes(path, bytes, 1u << 20)) {
        MessageBoxW(g_wnd, L"Could not read that file (it may be missing or larger than 1 MB).", L"Open positions", MB_ICONEXCLAMATION | MB_OK);
        return;
    }
    size_t off = (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF && static_cast<unsigned char>(bytes[1]) == 0xBB) ? 3 : 0;
    SetText(g_editor, ToCrLf(Utf8ToWide(bytes.data() + off, static_cast<int>(bytes.size() - off))));
    SetToast(L"Loaded " + NameOf(path));
}

void CopyResults(bool onlySelected) {
    std::wstring all;
    uint64_t n = 0;
    if (onlySelected) {
        int i = -1;
        while ((i = ListView_GetNextItem(g_list, i, LVNI_SELECTED)) >= 0 && static_cast<size_t>(i) < g_results.size()) {
            all += g_results[static_cast<size_t>(i)] + L"\r\n"; ++n;
        }
    } else {
        for (const std::wstring& s : g_results) { all += s + L"\r\n"; ++n; }
    }
    if (n == 0) { SetToast(L"Nothing to copy"); return; }
    if (SetClipboardText(all)) SetToast(L"Copied " + FormatCount(n) + (n == 1 ? L" seed" : L" seeds"));
}

void OpenResultsFile() {
    if (g_resultPath.empty() || !FileExists(g_resultPath)) { SetToast(L"No results file yet"); return; }
    ShellExecuteW(g_wnd, L"open", g_resultPath.c_str(), NULL, NULL, SW_SHOWNORMAL);
}

void RunSelfTest() {
    if (!CliExists()) {
        MessageBoxW(g_wnd, L"The search engine was not found next to the GUI.", L"Engine missing", MB_ICONERROR | MB_OK);
        return;
    }
    std::wstring out;
    DWORD code = 1;
    LogGui(L"Running the engine self-test\u2026");
    bool ran = RunCapture(L"--self-test", out, 30000, &code);
    std::wstring t = Trim(out);
    LogLine(t.empty() ? L"(no output)" : t, code == 0 ? col::ok : col::danger);
    g_tab = 0; ApplyTab();
    MessageBoxW(g_wnd, (ran && code == 0) ? L"Self-test passed.\n\nThe engine's random-number maths and reversal are working correctly."
                                          : L"Self-test failed or the engine could not be started.",
                L"Self-test", (ran && code == 0) ? MB_ICONINFORMATION : MB_ICONERROR);
}

void SetThreads(int delta) {
    std::wstring t = Trim(WindowText(g_threads));
    long v = t.empty() ? 0 : wcstol(t.c_str(), NULL, 10);
    v += delta;
    if (v < 0) v = 0;
    if (v > 4096) v = 4096;
    SetText(g_threads, std::to_wstring(v));
}

// ---------------------------------------------------------------------------
// Window procedure
// ---------------------------------------------------------------------------
LRESULT OnNotify(LPARAM lp) {
    NMHDR* hdr = reinterpret_cast<NMHDR*>(lp);
    if (hdr->idFrom != ID_LIST) return 0;
    if (hdr->code == LVN_GETDISPINFOW) {
        NMLVDISPINFOW* di = reinterpret_cast<NMLVDISPINFOW*>(lp);
        if (di->item.mask & LVIF_TEXT) {
            if (di->item.iSubItem == 0) wsprintfW(di->item.pszText, L"%d", di->item.iItem + 1);
            else if (di->item.iItem >= 0 && static_cast<size_t>(di->item.iItem) < g_results.size())
                di->item.pszText = const_cast<LPWSTR>(g_results[static_cast<size_t>(di->item.iItem)].c_str());
        }
        return 0;
    }
    if (hdr->code == NM_CUSTOMDRAW) {
        NMLVCUSTOMDRAW* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(lp);
        switch (cd->nmcd.dwDrawStage) {
        case CDDS_PREPAINT: return CDRF_NOTIFYITEMDRAW;
        case CDDS_ITEMPREPAINT: return CDRF_NOTIFYSUBITEMDRAW;
        case CDDS_ITEMPREPAINT | CDDS_SUBITEM: {
            bool selected = ListView_GetItemState(g_list, static_cast<int>(cd->nmcd.dwItemSpec), LVIS_SELECTED) != 0;
            cd->nmcd.uItemState &= ~static_cast<UINT>(CDIS_SELECTED | CDIS_FOCUS);
            cd->clrTextBk = selected ? col::accentDim : col::field;
            cd->clrText = cd->iSubItem == 0 ? (selected ? col::text : col::dim) : col::text;
            return CDRF_NEWFONT;
        }
        }
    }
    if (hdr->code == NM_DBLCLK) { CopyResults(true); return 0; }
    return 0;
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE:
        g_wnd = h;
        CreateControls();
        LoadSettings();
        SetBusy(false);
        ApplyTab();
        UpdateResultsTab();
        SetPhase(Phase::Idle);
        DragAcceptFiles(h, TRUE);
        ScheduleValidate();
        return 0;
    case WM_APP + 1:
        ApplyTab();
        return 0;
    case WM_SIZE:
        if (w != SIZE_MINIMIZED) Layout(LOWORD(l), HIWORD(l));
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mm = reinterpret_cast<MINMAXINFO*>(l);
        RECT r = R(0, 0, S(980), S(640));
        AdjustWindowRectEx(&r, WS_OVERLAPPEDWINDOW, FALSE, 0);
        mm->ptMinTrackSize.x = RW(r);
        mm->ptMinTrackSize.y = RH(r);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        PaintWindow(mem, rc);
        BitBlt(dc, ps.rcPaint.left, ps.rcPaint.top, RW(ps.rcPaint), RH(ps.rcPaint), mem, ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_DRAWITEM:
        if (w >= ID_EDITOR) { DrawButton(reinterpret_cast<DRAWITEMSTRUCT*>(l)); return TRUE; }
        break;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(w);
        SetTextColor(dc, col::text);
        SetBkColor(dc, col::field);
        return reinterpret_cast<LRESULT>(g_brField);
    }
    case WM_NOTIFY:
        return OnNotify(l);
    case WM_DROPFILES: {
        HDROP drop = reinterpret_cast<HDROP>(w);
        wchar_t path[MAX_PATH * 2] = {};
        POINT pt = {};
        DragQueryPoint(drop, &pt);
        if (DragQueryFileW(drop, 0, path, MAX_PATH * 2) && !g_busy) {
            if (PtInRect(&g.opts, pt)) { SetText(g_seeds, path); SetToast(L"Seed list set"); }
            else LoadPositionsFile(path);
        }
        DragFinish(drop);
        return 0;
    }
    case WM_COMMAND: {
        const int id = LOWORD(w), code = HIWORD(w);
        if (code == EN_CHANGE && id == ID_EDITOR) { ScheduleValidate(); return 0; }
        if ((code == EN_SETFOCUS || code == EN_KILLFOCUS) && id >= ID_EDITOR && id <= ID_SAVE) {
            InvalidateRect(h, NULL, FALSE);
            return 0;
        }
        if (code != BN_CLICKED) break;
        switch (id) {
        case ID_BTN_OPEN: {
            std::wstring tmp;
            wchar_t path[32768] = {};
            OPENFILENAMEW o = {};
            o.lStructSize = sizeof(o);
            o.hwndOwner = h;
            o.lpstrFile = path;
            o.nMaxFile = 32768;
            o.lpstrFilter = L"Text files (*.txt)\0*.txt\0All files (*.*)\0*.*\0\0";
            o.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
            if (GetOpenFileNameW(&o)) LoadPositionsFile(path);
            return 0;
        }
        case ID_BTN_PASTE:
            SetFocus(g_editor);
            SendMessageW(g_editor, EM_SETSEL, 0, static_cast<LPARAM>(-1));
            SendMessageW(g_editor, WM_PASTE, 0, 0);
            return 0;
        case ID_BTN_EXAMPLE: SetText(g_editor, kExampleText); return 0;
        case ID_BTN_CLEAR: SetText(g_editor, kEditorTemplate); SetFocus(g_editor); return 0;
        case ID_THREADS_DEC: SetThreads(-1); return 0;
        case ID_THREADS_INC: SetThreads(+1); return 0;
        case ID_MODE_VANILLA: case ID_MODE_PAPER:
            g_mode = (id == ID_MODE_PAPER) ? 1 : 0;
            InvalidateRect(GetDlgItem(h, ID_MODE_VANILLA), NULL, FALSE);
            InvalidateRect(GetDlgItem(h, ID_MODE_PAPER), NULL, FALSE);
            ScheduleValidate();
            return 0;
        case ID_OUT_WORLD: case ID_OUT_STRUCT:
            g_outMode = (id == ID_OUT_STRUCT) ? 1 : 0;
            InvalidateRect(GetDlgItem(h, ID_OUT_WORLD), NULL, FALSE);
            InvalidateRect(GetDlgItem(h, ID_OUT_STRUCT), NULL, FALSE);
            return 0;
        case ID_LOWPRIO:
            g_lowPrio = !g_lowPrio;
            InvalidateRect(GetDlgItem(h, ID_LOWPRIO), NULL, FALSE);
            return 0;
        case ID_GPU:
            g_useGpu = !g_useGpu;
            InvalidateRect(GetDlgItem(h, ID_GPU), NULL, FALSE);
            return 0;
        case ID_BTN_SEEDS: BrowseFile(g_seeds, false); return 0;
        case ID_BTN_SEEDS_CLEAR: SetText(g_seeds, L""); return 0;
        case ID_BTN_SAVE: BrowseFile(g_save, true); return 0;
        case ID_BTN_ESTIMATE:
            g_tab = 0; ApplyTab();
            g_info = AnalyzePositions(ToCrLf(WindowText(g_editor)));
            if (ValidateOrWarn()) RefreshEstimate(true);
            InvalidateRect(h, NULL, FALSE);
            return 0;
        case ID_BTN_RUN: StartSearch(); return 0;
        case ID_BTN_STOP: StopSearch(); return 0;
        case ID_BTN_SELFTEST: RunSelfTest(); return 0;
        case ID_TAB_LOG: g_tab = 0; ApplyTab(); return 0;
        case ID_TAB_RESULTS: g_tab = 1; ApplyTab(); return 0;
        case ID_BTN_COPYSEL: CopyResults(true); return 0;
        case ID_BTN_COPYALL: CopyResults(false); return 0;
        case ID_BTN_OPENFILE: OpenResultsFile(); return 0;
        case ID_BTN_COPYLOG: {
            std::wstring t = WindowText(g_log);
            if (SetClipboardText(t)) SetToast(L"Log copied");
            return 0;
        }
        case ID_BTN_CLEARLOG: SetText(g_log, L""); return 0;
        }
        break;
    }
    case WM_TIMER:
        if (w == TM_POLL) PollChild();
        else if (w == TM_VALIDATE) { KillTimer(h, TM_VALIDATE); Revalidate(); }
        else if (w == TM_TOAST) { KillTimer(h, TM_TOAST); g_toast.clear(); InvalidateRect(h, &g.toast, FALSE); }
        return 0;
    case WM_CLOSE:
        if (g_child.process) {
            if (MessageBoxW(h, L"A search is still running. Stop it and close the program?", L"Search in progress",
                            MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) != IDYES) return 0;
            TerminateProcess(g_child.process, 1);
            WaitForSingleObject(g_child.process, 1500);
            CloseChild();
        }
        SaveSettings();
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        KillTimer(h, TM_POLL);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

}  // namespace

int WINAPI WinMain(HINSTANCE inst, HINSTANCE, LPSTR, int show) {
    // Per-system DPI awareness (available on Vista/7 through user32).
    typedef BOOL(WINAPI * SetDpiAware)(void);
    HMODULE user = GetModuleHandleW(L"user32.dll");
    if (user) {
        SetDpiAware fn = reinterpret_cast<SetDpiAware>(reinterpret_cast<void*>(GetProcAddress(user, "SetProcessDPIAware")));
        if (fn) fn();
    }
    HDC screen = GetDC(NULL);
    g_dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(NULL, screen);
    if (g_dpi < 96) g_dpi = 96;

    INITCOMMONCONTROLSEX icc = {};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&icc);
    InitPaths();

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hIcon = MakeIcon(32);
    wc.hIconSm = MakeIcon(16);
    wc.hbrBackground = NULL;
    wc.lpszClassName = L"NetherBedrockCrackerWindow2";
    if (!RegisterClassExW(&wc)) return 1;

    RECT work = {};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    RECT want = R(0, 0, S(1040), S(760));
    AdjustWindowRectEx(&want, WS_OVERLAPPEDWINDOW, FALSE, 0);
    int ww = std::min(RW(want), RW(work)), wh = std::min(RH(want), RH(work));
    int wx = work.left + (RW(work) - ww) / 2, wy = work.top + (RH(work) - wh) / 2;

    HWND win = CreateWindowExW(0, wc.lpszClassName, L"Nether Bedrock Cracker",
                               WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, wx, wy, ww, wh, NULL, NULL, inst, NULL);
    if (!win) return 1;
    ShowWindow(win, show);
    UpdateWindow(win);

    if (!CliExists()) {
        MessageBoxW(win, L"The search engine (BedrockCracker-Windows-x64.exe / -x86.exe) was not found next to this program.\n\n"
                    L"Keep the GUI and the engine in the same folder. You can still edit positions, but searching is disabled until the engine is there.",
                    L"Engine missing", MB_ICONWARNING | MB_OK);
    }

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(win, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return static_cast<int>(msg.wParam);
}
