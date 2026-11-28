#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>

#include <algorithm>
#include <cwchar>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace {
enum {
    ID_BLOCKS = 1001, ID_BROWSE_BLOCKS,
    ID_SEEDS, ID_BROWSE_SEEDS,
    ID_OUTPUT, ID_BROWSE_OUTPUT,
    ID_THREADS, ID_MODE, ID_OUTPUT_MODE, ID_MAX_RESULTS,
    ID_ESTIMATE, ID_RUN, ID_STOP,
    ID_LOG, ID_PROGRESS, ID_STATUS, ID_ACTIVITY_LABEL = 1095
};

struct ChildProcess {
    HANDLE process = NULL;
    HANDLE output = NULL;
    HANDLE input = NULL;
    bool askedForConfirmation = false;
    bool estimateOnly = false;
    std::wstring scanBuffer;
};

HWND g_window = NULL;
HFONT g_font = NULL;
ChildProcess g_child;
std::wstring g_cliPath;
std::wstring g_workingDirectory;

std::wstring WindowText(HWND control) {
    int length = GetWindowTextLengthW(control);
    std::wstring value(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(control, &value[0], length + 1);
    value.resize(static_cast<size_t>(length));
    return value;
}

void SetText(HWND control, const std::wstring& value) {
    SetWindowTextW(control, value.c_str());
}

HWND AddControl(DWORD exStyle, const wchar_t* className, const wchar_t* text,
                DWORD style, int id) {
    HWND control = CreateWindowExW(
        exStyle, className, text, WS_CHILD | WS_VISIBLE | style,
        0, 0, 10, 10, g_window,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
        GetModuleHandleW(NULL), NULL);
    if (control && g_font) SendMessageW(control, WM_SETFONT, (WPARAM)g_font, TRUE);
    return control;
}

void AppendLog(const std::wstring& text) {
    HWND log = GetDlgItem(g_window, ID_LOG);
    if (!log || text.empty()) return;
    SendMessageW(log, EM_SETSEL, (WPARAM)-1, (LPARAM)-1);
    SendMessageW(log, EM_REPLACESEL, FALSE, (LPARAM)text.c_str());
    SendMessageW(log, EM_SCROLLCARET, 0, 0);
}

std::wstring Utf8ToWide(const char* data, int length) {
    if (!data || length <= 0) return std::wstring();
    int count = MultiByteToWideChar(CP_UTF8, 0, data, length, NULL, 0);
    UINT codePage = CP_UTF8;
    if (count <= 0) {
        codePage = CP_ACP;
        count = MultiByteToWideChar(codePage, 0, data, length, NULL, 0);
    }
    if (count <= 0) return std::wstring();
    std::wstring result(static_cast<size_t>(count), L'\0');
    MultiByteToWideChar(codePage, 0, data, length, &result[0], count);
    return result;
}

std::wstring Quote(const std::wstring& value) {
    std::wstring result = L"\"";
    for (wchar_t ch : value) {
        if (ch == L'\"') result += L'\\';
        result += ch;
    }
    result += L"\"";
    return result;
}

std::wstring ModuleDirectory() {
    wchar_t path[MAX_PATH] = {};
    DWORD length = GetModuleFileNameW(NULL, path, MAX_PATH);
    if (!length || length >= MAX_PATH) return L".";
    std::wstring result(path, length);
    size_t slash = result.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return L".";
    result.resize(slash);
    return result;
}

bool FileExists(const std::wstring& path) {
    DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

void BrowseFile(int controlId, bool saveDialog) {
    wchar_t path[32768] = {};
    std::wstring current = WindowText(GetDlgItem(g_window, controlId));
    if (!current.empty()) lstrcpynW(path, current.c_str(), static_cast<int>(sizeof(path) / sizeof(path[0])));

    OPENFILENAMEW dialog = {};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = g_window;
    dialog.lpstrFile = path;
    dialog.nMaxFile = static_cast<DWORD>(sizeof(path) / sizeof(path[0]));
    dialog.lpstrFilter = saveDialog
        ? L"Text files (*.txt)\0*.txt\0All files (*.*)\0*.*\0\0"
        : L"Text files (*.txt)\0*.txt\0All files (*.*)\0*.*\0\0";
    dialog.nFilterIndex = 1;
    dialog.Flags = OFN_PATHMUSTEXIST | (saveDialog ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    dialog.lpstrDefExt = L"txt";

    BOOL selected = saveDialog ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog);
    if (selected) SetText(GetDlgItem(g_window, controlId), path);
}

void SetBusy(bool busy) {
    EnableWindow(GetDlgItem(g_window, ID_BLOCKS), !busy);
    EnableWindow(GetDlgItem(g_window, ID_BROWSE_BLOCKS), !busy);
    EnableWindow(GetDlgItem(g_window, ID_SEEDS), !busy);
    EnableWindow(GetDlgItem(g_window, ID_BROWSE_SEEDS), !busy);
    EnableWindow(GetDlgItem(g_window, ID_OUTPUT), !busy);
    EnableWindow(GetDlgItem(g_window, ID_BROWSE_OUTPUT), !busy);
    EnableWindow(GetDlgItem(g_window, ID_THREADS), !busy);
    EnableWindow(GetDlgItem(g_window, ID_MODE), !busy);
    EnableWindow(GetDlgItem(g_window, ID_OUTPUT_MODE), !busy);
    EnableWindow(GetDlgItem(g_window, ID_MAX_RESULTS), !busy);
    EnableWindow(GetDlgItem(g_window, ID_ESTIMATE), !busy);
    EnableWindow(GetDlgItem(g_window, ID_RUN), !busy);
    EnableWindow(GetDlgItem(g_window, ID_STOP), busy);
}

void CloseChildHandles() {
    if (g_child.process) CloseHandle(g_child.process);
    if (g_child.output) CloseHandle(g_child.output);
    if (g_child.input) CloseHandle(g_child.input);
    g_child = ChildProcess();
}

void FinishChild() {
    DWORD exitCode = 1;
    if (g_child.process) GetExitCodeProcess(g_child.process, &exitCode);
    KillTimer(g_window, 1);
    CloseChildHandles();
    SetBusy(false);
    SendMessageW(GetDlgItem(g_window, ID_PROGRESS), PBM_SETPOS, 0, 0);
    SetText(GetDlgItem(g_window, ID_STATUS),
            exitCode == 0 ? L"Completed." : L"Finished with an error. See the log.");
    AppendLog(exitCode == 0 ? L"\r\n[GUI] Process completed.\r\n"
                            : L"\r\n[GUI] Process exited with an error.\r\n");
}

void UpdateProgress(const std::wstring& text) {
    size_t pos = text.rfind(L"Progress ");
    if (pos == std::wstring::npos) return;
    pos += 9;
    wchar_t* end = NULL;
    double value = std::wcstod(text.c_str() + pos, &end);
    if (end != text.c_str() + pos && value >= 0.0 && value <= 100.0) {
        int scaled = static_cast<int>(value * 10.0);
        SendMessageW(GetDlgItem(g_window, ID_PROGRESS), PBM_SETPOS, scaled, 0);
        std::wostringstream status;
        status << L"Searching: " << std::fixed << std::setprecision(2) << value << L"%";
        SetText(GetDlgItem(g_window, ID_STATUS), status.str());
    }
}

void HandleOutput(const char* bytes, int length) {
    std::wstring text = Utf8ToWide(bytes, length);
    if (text.empty()) return;

    g_child.scanBuffer += text;
    if (g_child.scanBuffer.size() > 4096)
        g_child.scanBuffer.erase(0, g_child.scanBuffer.size() - 2048);
    UpdateProgress(g_child.scanBuffer);
    AppendLog(text);

    const wchar_t* prompt = L"Continue with the full 48-bit search? [y/N]:";
    if (!g_child.estimateOnly && !g_child.askedForConfirmation &&
        g_child.scanBuffer.find(prompt) != std::wstring::npos) {
        g_child.askedForConfirmation = true;
        int answer = MessageBoxW(
            g_window,
            L"The estimated search is very large and may take a long time.\n\n"
            L"Do you want to continue with the full 48-bit search?",
            L"Confirm large search", MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2);
        const char* response = answer == IDYES ? "y\n" : "\n";
        DWORD written = 0;
        DWORD responseLength = answer == IDYES ? 2 : 1;
        if (g_child.input) WriteFile(g_child.input, response, responseLength, &written, NULL);
        if (answer != IDYES)
            SetText(GetDlgItem(g_window, ID_STATUS), L"Search cancelled by user.");
    }
}

void PollChild() {
    if (!g_child.process) return;

    for (;;) {
        DWORD available = 0;
        if (!PeekNamedPipe(g_child.output, NULL, 0, NULL, &available, NULL) || available == 0)
            break;

        char buffer[4096];
        DWORD read = 0;
        DWORD amount = (std::min)(available, static_cast<DWORD>(sizeof(buffer)));
        if (!ReadFile(g_child.output, buffer, amount, &read, NULL) || read == 0) break;
        HandleOutput(buffer, static_cast<int>(read));
    }

    if (WaitForSingleObject(g_child.process, 0) == WAIT_OBJECT_0) {
        DWORD remaining = 0;
        if (PeekNamedPipe(g_child.output, NULL, 0, NULL, &remaining, NULL) && remaining > 0) {
            PollChild();
            return;
        }
        FinishChild();
    }
}

bool StartChild(bool estimateOnly) {
    if (g_child.process) return false;

    std::wstring blocks = WindowText(GetDlgItem(g_window, ID_BLOCKS));
    if (blocks.empty() || !FileExists(blocks)) {
        MessageBoxW(g_window, L"Choose a valid block positions text file first.",
                    L"Missing input file", MB_ICONEXCLAMATION | MB_OK);
        return false;
    }

    std::wstring threads = WindowText(GetDlgItem(g_window, ID_THREADS));
    if (threads.empty()) threads = L"0";
    std::wstring mode = L"normal";
    if (SendMessageW(GetDlgItem(g_window, ID_MODE), CB_GETCURSEL, 0, 0) == 1)
        mode = L"paper";
    std::wstring outputMode = L"world";
    if (SendMessageW(GetDlgItem(g_window, ID_OUTPUT_MODE), CB_GETCURSEL, 0, 0) == 1)
        outputMode = L"structure";

    std::wstring seedList = WindowText(GetDlgItem(g_window, ID_SEEDS));
    if (!seedList.empty() && !FileExists(seedList)) {
        MessageBoxW(g_window, L"The selected seed-list file does not exist.",
                    L"Invalid seed list", MB_ICONEXCLAMATION | MB_OK);
        return false;
    }

    std::wstring output = WindowText(GetDlgItem(g_window, ID_OUTPUT));
    if (!estimateOnly && output.empty()) {
        output = L"results.txt";
        SetText(GetDlgItem(g_window, ID_OUTPUT), output);
    }

    std::wstring command = Quote(g_cliPath) + L" --blocks " + Quote(blocks) +
        L" --threads " + threads + L" --mode " + mode + L" --output " + outputMode;
    if (!seedList.empty()) command += L" --seed-list " + Quote(seedList);
    if (!estimateOnly && !output.empty()) command += L" --save " + Quote(output);

    std::wstring maxResults = WindowText(GetDlgItem(g_window, ID_MAX_RESULTS));
    if (!estimateOnly && !maxResults.empty() && maxResults != L"0")
        command += L" --max-results " + maxResults;
    if (estimateOnly) command += L" --estimate";

    SECURITY_ATTRIBUTES security = {};
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;

    HANDLE childOutputRead = NULL, childOutputWrite = NULL;
    HANDLE childInputRead = NULL, childInputWrite = NULL;
    if (!CreatePipe(&childOutputRead, &childOutputWrite, &security, 0) ||
        !SetHandleInformation(childOutputRead, HANDLE_FLAG_INHERIT, 0) ||
        !CreatePipe(&childInputRead, &childInputWrite, &security, 0) ||
        !SetHandleInformation(childInputWrite, HANDLE_FLAG_INHERIT, 0)) {
        if (childOutputRead) CloseHandle(childOutputRead);
        if (childOutputWrite) CloseHandle(childOutputWrite);
        if (childInputRead) CloseHandle(childInputRead);
        if (childInputWrite) CloseHandle(childInputWrite);
        MessageBoxW(g_window, L"Could not create the process communication pipes.",
                    L"Launch error", MB_ICONERROR | MB_OK);
        return false;
    }

    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = childInputRead;
    startup.hStdOutput = childOutputWrite;
    startup.hStdError = childOutputWrite;

    PROCESS_INFORMATION process = {};
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(L'\0');

    BOOL created = CreateProcessW(
        g_cliPath.c_str(), &mutableCommand[0], NULL, NULL, TRUE,
        CREATE_NO_WINDOW, NULL, g_workingDirectory.c_str(), &startup, &process);

    CloseHandle(childOutputWrite);
    CloseHandle(childInputRead);

    if (!created) {
        CloseHandle(childOutputRead);
        CloseHandle(childInputWrite);
        wchar_t error[160] = {};
        wsprintfW(error, L"Could not start BedrockCracker.exe. Windows error: %lu",
                  GetLastError());
        MessageBoxW(g_window, error, L"Launch error", MB_ICONERROR | MB_OK);
        return false;
    }

    CloseHandle(process.hThread);
    g_child.process = process.hProcess;
    g_child.output = childOutputRead;
    g_child.input = childInputWrite;
    g_child.estimateOnly = estimateOnly;
    g_child.askedForConfirmation = false;
    g_child.scanBuffer.clear();

    SetBusy(true);
    SendMessageW(GetDlgItem(g_window, ID_PROGRESS), PBM_SETPOS, 0, 0);
    SetText(GetDlgItem(g_window, ID_STATUS),
            estimateOnly ? L"Calculating estimate..." : L"Starting search...");
    AppendLog(estimateOnly ? L"\r\n[GUI] Running estimate...\r\n"
                           : L"\r\n[GUI] Starting search...\r\n");
    SetTimer(g_window, 1, 100, NULL);
    return true;
}

void Layout(HWND window, int width, int height) {
    const int margin = 16, labelWidth = 105, browseWidth = 88, rowHeight = 26;
    int right = width - margin;
    int editX = margin + labelWidth;
    int editWidth = right - editX - browseWidth - 8;
    if (editWidth < 100) editWidth = 100;

    MoveWindow(GetDlgItem(window, ID_BLOCKS - 10), margin, 18, 320, 28, TRUE);
    MoveWindow(GetDlgItem(window, ID_BLOCKS - 9), margin, 54, labelWidth - 8, rowHeight, TRUE);
    MoveWindow(GetDlgItem(window, ID_BLOCKS), editX, 54, editWidth, rowHeight, TRUE);
    MoveWindow(GetDlgItem(window, ID_BROWSE_BLOCKS), right - browseWidth, 54, browseWidth, rowHeight, TRUE);
    MoveWindow(GetDlgItem(window, ID_SEEDS - 10), margin, 88, labelWidth - 8, rowHeight, TRUE);
    MoveWindow(GetDlgItem(window, ID_SEEDS), editX, 88, editWidth, rowHeight, TRUE);
    MoveWindow(GetDlgItem(window, ID_BROWSE_SEEDS), right - browseWidth, 88, browseWidth, rowHeight, TRUE);
    MoveWindow(GetDlgItem(window, ID_OUTPUT - 10), margin, 122, labelWidth - 8, rowHeight, TRUE);
    MoveWindow(GetDlgItem(window, ID_OUTPUT), editX, 122, editWidth, rowHeight, TRUE);
    MoveWindow(GetDlgItem(window, ID_BROWSE_OUTPUT), right - browseWidth, 122, browseWidth, rowHeight, TRUE);

    MoveWindow(GetDlgItem(window, 1090), margin, 158, 120, 22, TRUE);
    MoveWindow(GetDlgItem(window, 1091), margin, 188, 58, rowHeight, TRUE);
    MoveWindow(GetDlgItem(window, ID_THREADS), margin + 60, 188, 64, rowHeight, TRUE);
    MoveWindow(GetDlgItem(window, 1092), margin + 142, 188, 48, rowHeight, TRUE);
    MoveWindow(GetDlgItem(window, ID_MODE), margin + 192, 188, 122, 220, TRUE);
    MoveWindow(GetDlgItem(window, 1093), margin + 330, 188, 55, rowHeight, TRUE);
    MoveWindow(GetDlgItem(window, ID_OUTPUT_MODE), margin + 388, 188, 120, 220, TRUE);
    MoveWindow(GetDlgItem(window, 1094), margin + 526, 188, 88, rowHeight, TRUE);
    MoveWindow(GetDlgItem(window, ID_MAX_RESULTS), margin + 616, 188, 90, rowHeight, TRUE);

    MoveWindow(GetDlgItem(window, ID_ESTIMATE), margin, 226, 120, 30, TRUE);
    MoveWindow(GetDlgItem(window, ID_RUN), margin + 130, 226, 120, 30, TRUE);
    MoveWindow(GetDlgItem(window, ID_STOP), margin + 260, 226, 120, 30, TRUE);
    MoveWindow(GetDlgItem(window, ID_STATUS), margin + 396, 230, right - (margin + 396), 22, TRUE);
    MoveWindow(GetDlgItem(window, ID_PROGRESS), margin, 267, right - margin, 18, TRUE);
    MoveWindow(GetDlgItem(window, ID_ACTIVITY_LABEL), margin, 294, 100, 22, TRUE);
    MoveWindow(GetDlgItem(window, ID_LOG), margin, 316, right - margin,
               (std::max)(120, height - 332), TRUE);
}

void CreateControls() {
    g_font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    AddControl(0, L"STATIC", L"Nether Bedrock Cracker", SS_LEFT, ID_BLOCKS - 10);
    AddControl(0, L"STATIC", L"Coordinates file", SS_LEFT, ID_BLOCKS - 9);
    AddControl(WS_EX_CLIENTEDGE, L"EDIT", L"", ES_AUTOHSCROLL, ID_BLOCKS);
    AddControl(0, L"BUTTON", L"Browse...", BS_PUSHBUTTON, ID_BROWSE_BLOCKS);
    AddControl(0, L"STATIC", L"Seed list (optional)", SS_LEFT, ID_SEEDS - 10);
    AddControl(WS_EX_CLIENTEDGE, L"EDIT", L"", ES_AUTOHSCROLL, ID_SEEDS);
    AddControl(0, L"BUTTON", L"Browse...", BS_PUSHBUTTON, ID_BROWSE_SEEDS);
    AddControl(0, L"STATIC", L"Save results to", SS_LEFT, ID_OUTPUT - 10);
    AddControl(WS_EX_CLIENTEDGE, L"EDIT", L"results.txt", ES_AUTOHSCROLL, ID_OUTPUT);
    AddControl(0, L"BUTTON", L"Browse...", BS_PUSHBUTTON, ID_BROWSE_OUTPUT);

    AddControl(0, L"STATIC", L"Search settings", SS_LEFT, 1090);
    AddControl(0, L"STATIC", L"Threads", SS_LEFT, 1091);
    AddControl(WS_EX_CLIENTEDGE, L"EDIT", L"0", ES_AUTOHSCROLL | ES_NUMBER, ID_THREADS);
    AddControl(0, L"STATIC", L"Mode", SS_LEFT, 1092);
    HWND mode = AddControl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, ID_MODE);
    SendMessageW(mode, CB_ADDSTRING, 0, (LPARAM)L"Vanilla / Normal");
    SendMessageW(mode, CB_ADDSTRING, 0, (LPARAM)L"Paper");
    SendMessageW(mode, CB_SETCURSEL, 0, 0);
    AddControl(0, L"STATIC", L"Output", SS_LEFT, 1093);
    HWND outputMode = AddControl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, ID_OUTPUT_MODE);
    SendMessageW(outputMode, CB_ADDSTRING, 0, (LPARAM)L"World seed");
    SendMessageW(outputMode, CB_ADDSTRING, 0, (LPARAM)L"Structure seed");
    SendMessageW(outputMode, CB_SETCURSEL, 0, 0);
    AddControl(0, L"STATIC", L"Max results", SS_LEFT, 1094);
    AddControl(WS_EX_CLIENTEDGE, L"EDIT", L"0", ES_AUTOHSCROLL | ES_NUMBER, ID_MAX_RESULTS);

    AddControl(0, L"BUTTON", L"Estimate", BS_PUSHBUTTON, ID_ESTIMATE);
    AddControl(0, L"BUTTON", L"Start search", BS_DEFPUSHBUTTON, ID_RUN);
    AddControl(0, L"BUTTON", L"Stop", BS_PUSHBUTTON, ID_STOP);
    AddControl(0, L"STATIC", L"Ready.", SS_LEFT, ID_STATUS);
    HWND progress = AddControl(0, PROGRESS_CLASSW, L"", 0, ID_PROGRESS);
    SendMessageW(progress, PBM_SETRANGE32, 0, 1000);
    AddControl(0, L"STATIC", L"Activity log", SS_LEFT, ID_ACTIVITY_LABEL);
    AddControl(WS_EX_CLIENTEDGE, L"EDIT", L"",
               ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL | ES_NOHIDESEL,
               ID_LOG);
    SendMessageW(GetDlgItem(g_window, ID_LOG), EM_SETLIMITTEXT, 1000000, 0);
    SetBusy(false);
}

LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE:
        g_window = window;
        CreateControls();
        return 0;
    case WM_SIZE:
        Layout(window, LOWORD(lParam), HIWORD(lParam));
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO* info = reinterpret_cast<MINMAXINFO*>(lParam);
        info->ptMinTrackSize.x = 760;
        info->ptMinTrackSize.y = 590;
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case ID_BROWSE_BLOCKS: BrowseFile(ID_BLOCKS, false); return 0;
        case ID_BROWSE_SEEDS: BrowseFile(ID_SEEDS, false); return 0;
        case ID_BROWSE_OUTPUT: BrowseFile(ID_OUTPUT, true); return 0;
        case ID_ESTIMATE: StartChild(true); return 0;
        case ID_RUN: StartChild(false); return 0;
        case ID_STOP:
            if (g_child.process) {
                TerminateProcess(g_child.process, 1);
                SetText(GetDlgItem(window, ID_STATUS), L"Stopping...");
            }
            return 0;
        }
        break;
    case WM_TIMER:
        if (wParam == 1) PollChild();
        return 0;
    case WM_CLOSE:
        if (g_child.process) {
            int answer = MessageBoxW(window,
                L"A search is still running. Stop it and close the program?",
                L"Search in progress", MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2);
            if (answer != IDYES) return 0;
            TerminateProcess(g_child.process, 1);
            WaitForSingleObject(g_child.process, 1000);
            CloseChildHandles();
        }
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}
} // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int showCommand) {
    INITCOMMONCONTROLSEX controls = {};
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_PROGRESS_CLASS;
    InitCommonControlsEx(&controls);

    g_workingDirectory = ModuleDirectory();
#ifdef _WIN64
    g_cliPath = g_workingDirectory + L"\\BedrockCracker-Windows-x64.exe";
#else
    g_cliPath = g_workingDirectory + L"\\BedrockCracker-Windows-x86.exe";
#endif
    if (!FileExists(g_cliPath)) {
        std::wstring fallback = g_workingDirectory + L"\\BedrockCracker.exe";
        if (FileExists(fallback)) g_cliPath = fallback;
    }

    WNDCLASSEXW windowClass = {};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WindowProcedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(NULL, IDC_ARROW);
    windowClass.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    windowClass.lpszClassName = L"NetherBedrockCrackerWindow";
    if (!RegisterClassExW(&windowClass)) return 1;

    HWND window = CreateWindowExW(
        0, windowClass.lpszClassName, L"Nether Bedrock Cracker",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 980, 720,
        NULL, NULL, instance, NULL);
    if (!window) return 1;

    if (!FileExists(g_cliPath)) {
        MessageBoxW(window,
            L"BedrockCracker CLI was not found next to the GUI.\n\n"
            L"Place the matching CLI executable in the same folder as this GUI.",
            L"CLI executable missing", MB_ICONERROR | MB_OK);
    }

    ShowWindow(window, showCommand);
    UpdateWindow(window);

    MSG message;
    while (GetMessageW(&message, NULL, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}
