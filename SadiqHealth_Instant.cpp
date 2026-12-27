#define UNICODE
#define _UNICODE
#include <windows.h>
#include <gdiplus.h>
#include <shlobj.h>
#include <shellapi.h>
#include <string>
#include <sstream>
#include <vector>
#include <cmath>
#include <algorithm>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")

using namespace Gdiplus;

enum ControlId {
    ID_BTN_REFRESH = 1001,
    ID_BTN_SAVE    = 1002,
    ID_BTN_CLEAN   = 1003,
    ID_BTN_COPY    = 1004,
    ID_BTN_THEME   = 1005,
    ID_BTN_FOLDER  = 1006
};

struct SystemHealth {
    double freeC_GB = 0.0;
    double totalC_GB = 0.0;
    DWORD ramLoadPct = 0;
    ULONGLONG uptimeHours = 0;
    int score = 0;
    std::wstring statusLabel;
    std::wstring avStatus;
    std::wstring avDetail;
    bool avActive = false;
    std::wstring lastActionMsg;
};

struct AppState {
    ULONG_PTR gdiplusToken = 0;
    Image* logo = nullptr;
    bool darkMode = true;
    bool splashDone = false;
    float angle = 0.0f;
    int splashTicks = 0;
    SystemHealth health;
    HWND hBtnRefresh = nullptr;
    HWND hBtnSave    = nullptr;
    HWND hBtnClean   = nullptr;
    HWND hBtnCopy    = nullptr;
    HWND hBtnTheme   = nullptr;
    HWND hBtnFolder  = nullptr;
    HFONT hFontTitle = nullptr;
    HFONT hFontUi    = nullptr;
};

static std::wstring GetExeDir() {
    wchar_t buf[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring path(buf);
    size_t pos = path.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? L"." : path.substr(0, pos);
}

static bool ReadRegDword(HKEY root, const wchar_t* subKey, const wchar_t* valueName, DWORD& outVal) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(root, subKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS) return false;
    DWORD type = 0, size = sizeof(DWORD);
    LONG res = RegQueryValueExW(hKey, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(&outVal), &size);
    RegCloseKey(hKey);
    return (res == ERROR_SUCCESS && type == REG_DWORD);
}

static void DetectAntivirus(SystemHealth& h) {
    DWORD disableSpyware = 0, disableRt = 0;
    bool hasPolicy = ReadRegDword(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Policies\\Microsoft\\Windows Defender", L"DisableAntiSpyware", disableSpyware);
    bool hasRtPolicy = ReadRegDword(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Policies\\Microsoft\\Windows Defender\\Real-Time Protection", L"DisableRealtimeMonitoring", disableRt);

    // Check Security Center / Defender service presence
    SC_HANDLE hScm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    bool defenderSvcRunning = false;
    if (hScm) {
        SC_HANDLE hSvc = OpenServiceW(hScm, L"WinDefend", SERVICE_QUERY_STATUS);
        if (hSvc) {
            SERVICE_STATUS_PROCESS ssp{};
            DWORD needed = 0;
            if (QueryServiceStatusEx(hSvc, SC_STATUS_PROCESS_INFO, reinterpret_cast<LPBYTE>(&ssp), sizeof(ssp), &needed)) {
                defenderSvcRunning = (ssp.dwCurrentState == SERVICE_RUNNING);
            }
            CloseServiceHandle(hSvc);
        }
        CloseServiceHandle(hScm);
    }

    if ((hasPolicy && disableSpyware == 1) || (hasRtPolicy && disableRt == 1)) {
        h.avActive = false;
        h.avStatus = L"غیرفعال / محدودشده";
        h.avDetail = L"سیاست امنیتی یا Real-Time غیرفعال است";
    } else if (defenderSvcRunning) {
        h.avActive = true;
        h.avStatus = L"فعال (Defender)";
        h.avDetail = L"سرویس محافظت لحظه‌ای در حال اجراست";
    } else {
        h.avActive = false;
        h.avStatus = L"نامشخص / بررسی دستی";
        h.avDetail = L"ممکن است آنتی‌ویروس ثالث فعال باشد یا سرویس خاموش باشد";
    }
}

static void CollectHealth(SystemHealth& h) {
    ULARGE_INTEGER freeBytes{}, totalBytes{}, availBytes{};
    if (GetDiskGeometryOrSpace: GetDiskFreeSpaceExW(L"C:\\", &availBytes, &totalBytes, &freeBytes)) {
        h.freeC_GB  = static_cast<double>(availBytes.QuadPart) / (1024.0 * 1024.0 * 1024.0);
        h.totalC_GB = static_cast<double>(totalBytes.QuadPart) / (1024.0 * 1024.0 * 1024.0);
    }

    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    if (GlobalMemoryStatusEx(&mem)) {
        h.ramLoadPct = mem.dwMemoryLoad;
    }

    h.uptimeHours = GetTickCount64() / (1000ULL * 60ULL * 60ULL);
    DetectAntivirus(h);

    int score = 100;
    if (h.freeC_GB < 10.0) score -= 35;
    else if (h.freeC_GB < 25.0) score -= 18;

    if (h.ramLoadPct >= 90) score -= 30;
    else if (h.ramLoadPct >= 75) score -= 15;

    if (h.uptimeHours >= 168) score -= 15;
    else if (h.uptimeHours >= 72) score -= 7;

    if (!h.avActive) score -= 20;

    h.score = (std::max)(0, (std::min)(100, score));
    if (h.score >= 80) h.statusLabel = L"HEALTHY (سالم)";
    else if (h.score >= 55) h.statusLabel = L"BALANCED (متعادل)";
    else h.statusLabel = L"NEEDS ATTENTION (نیاز به رسیدگی)";
}

static std::wstring BuildReportText(const SystemHealth& h) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::wostringstream oss;
    oss.setf(std::ios::fixed);
    oss.precision(1);
    oss << L"=== Sadiq Health Report ===\r\n"
        << L"Date: " << st.wYear << L"-" << st.wMonth << L"-" << st.wDay
        << L" " << st.wHour << L":" << st.wMinute << L"\r\n"
        << L"Overall Score: " << h.score << L"/100 (" << h.statusLabel << L")\r\n"
        << L"Drive C Free: " << h.freeC_GB << L" GB / " << h.totalC_GB << L" GB\r\n"
        << L"RAM Usage: " << h.ramLoadPct << L"%\r\n"
        << L"Uptime: " << h.uptimeHours << L" hours\r\n"
        << L"Antivirus: " << h.avStatus << L" - " << h.avDetail << L"\r\n";
    return oss.str();
}

static bool SaveReportFile(const SystemHealth& h, std::wstring& outPath) {
    outPath = GetExeDir() + L"\\Sadiq_Report.txt";
    HANDLE hFile = CreateFileW(outPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    std::wstring text = BuildReportText(h);
    // UTF-8 BOM + text
    const unsigned char bom[3] = {0xEF, 0xBB, 0xBF};
    DWORD written = 0;
    WriteFile(hFile, bom, 3, &written, nullptr);

    int utf8Len = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string utf8(utf8Len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), utf8.data(), utf8Len, nullptr, nullptr);
    WriteFile(hFile, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
    CloseHandle(hFile);
    return true;
}

static void CopyToClipboard(HWND hwnd, const std::wstring& text) {
    if (!OpenClipboard(hwnd)) return;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hMem) {
        void* ptr = GlobalLock(hMem);
        memcpy(ptr, text.c_str(), bytes);
        GlobalUnlock(hMem);
        SetClipboardData(CF_UNICODETEXT, hMem);
    }
    CloseClipboard();
}

static size_t CleanTempFolder() {
    wchar_t tempPath[MAX_PATH] = {0};
    if (!GetTempPathW(MAX_PATH, tempPath)) return 0;

    std::wstring pattern = std::wstring(tempPath) + L"*";
    WIN32_FIND_DATAW ffd{};
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &ffd);
    if (hFind == INVALID_HANDLE_VALUE) return 0;

    size_t deleted = 0;
    do {
        if (wcscmp(ffd.cFileName, L".") == 0 || wcscmp(ffd.cFileName, L"..") == 0) continue;
        if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::wstring full = std::wstring(tempPath) + ffd.cFileName;
        if (DeleteFileW(full.c_str())) ++deleted;
    } while (FindNextFileW(hFind, &ffd));
    FindClose(hFind);
    return deleted;
}

static void DrawRoundedCard(Graphics& g, RectF r, Color fill, Color border) {
    GraphicsPath path;
    float rad = 14.0f;
    path.AddArc(r.X, r.Y, rad, rad, 180, 90);
    path.AddArc(r.GetRight() - rad, r.Y, rad, rad, 270, 90);
    path.AddArc(r.GetRight() - rad, r.GetBottom() - rad, rad, rad, 0, 90);
    path.AddArc(r.X, r.GetBottom() - rad, rad, rad, 90, 90);
    path.CloseFigure();

    SolidBrush br(fill);
    Pen pen(border, 1.2f);
    g.FillPath(&br, &path);
    g.DrawPath(&pen, &path);
}

static void PaintUI(HWND hwnd, AppState* st) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;

    HDC hdc = GetDC(hwnd);
    HDC memDc = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBmp = SelectObject(memDc, memBmp);

    Graphics g(memDc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);

    Color bg      = st->darkMode ? Color(255, 15, 23, 42)    : Color(255, 241, 245, 249);
    Color cardBg  = st->darkMode ? Color(255, 30, 41, 59)    : Color(255, 255, 255, 255);
    Color border  = st->darkMode ? Color(255, 51, 65, 85)    : Color(255, 203, 213, 225);
    Color fg      = st->darkMode ? Color(255, 248, 250, 252) : Color(255, 15, 23, 42);
    Color muted   = st->darkMode ? Color(255, 148, 163, 184) : Color(255, 71, 85, 105);
    Color accent  = st->health.score >= 80 ? Color(255, 16, 185, 129)
                  : st->health.score >= 55 ? Color(255, 245, 158, 11)
                                           : Color(255, 239, 68, 68);

    SolidBrush bgBrush(bg);
    g.FillRectangle(&bgBrush, 0, 0, w, h);

    if (!st->splashDone) {
        // Minimal spinning logo splash
        float cx = w * 0.5f, cy = h * 0.44f;
        Pen ringBg(Color(255, 51, 65, 85), 6.0f);
        Pen ringFg(Color(255, 56, 189, 248), 6.0f);
        g.DrawEllipse(&ringBg, cx - 58, cy - 58, 116, 116);
        g.DrawArc(&ringFg, cx - 58, cy - 58, 116, 116, st->angle, 110.0f);

        if (st->logo) {
            GraphicsState gs = g.Save();
            g.TranslateTransform(cx, cy);
            g.RotateTransform(st->angle * 0.5f);
            g.DrawImage(st->logo, -38.0f, -38.0f, 76.0f, 76.0f);
            g.Restore(gs);
        }

        FontFamily ff(L"Segoe UI");
        Font f1(&ff, 18, FontStyleBold, UnitPixel);
        Font f2(&ff, 13, FontStyleRegular, UnitPixel);
        SolidBrush bFg(fg), bMu(muted);
        StringFormat sf;
        sf.SetAlignment(StringAlignmentCenter);
        g.DrawString(L"مجتمع فرهنگی آموزشی امام صادق — Sadiq Health", -1, &f1, RectF(0, cy + 82, (float)w, 30), &sf, &bFg);
        g.DrawString(L"در حال بررسی سلامت سیستم و وضعیت آنتی‌ویروس...", -1, &f2, RectF(0, cy + 114, (float)w, 24), &sf, &bMu);
    } else {
        // Header card
        DrawRoundedCard(g, RectF(20, 18, (float)w - 40, 84), cardBg, border);
        if (st->logo) {
            g.DrawImage(st->logo, 34.0f, 30.0f, 60.0f, 60.0f);
        }

        FontFamily ff(L"Segoe UI");
        Font fTitle(&ff, 20, FontStyleBold, UnitPixel);
        Font fSub(&ff, 13, FontStyleRegular, UnitPixel);
        Font fScore(&ff, 24, FontStyleBold, UnitPixel);
        SolidBrush bFg(fg), bMu(muted), bAcc(accent);

        g.DrawString(L"Sadiq Health Monitor", -1, &fTitle, RectF(108, 28, 420, 30), nullptr, &bFg);
        g.DrawString(st->health.statusLabel.c_str(), -1, &fSub, RectF(108, 60, 460, 24), nullptr, &bAcc);

        std::wstring scoreStr = std::to_wstring(st->health.score) + L"/100";
        StringFormat sfRight;
        sfRight.SetAlignment(StringAlignmentFar);
        g.DrawString(scoreStr.c_str(), -1, &fScore, RectF((float)w - 170, 42, 130, 36), &sfRight, &bAcc);

        // 2x2 Metric cards
        float gap = 14.0f;
        float cw = (w - 40.0f - gap) * 0.5f;
        float ch = 112.0f;
        float y1 = 118.0f;
        float y2 = y1 + ch + gap;

        auto drawMetric = [&](float x, float y, const wchar_t* title, const std::wstring& val, const std::wstring& sub, Color c) {
            DrawRoundedCard(g, RectF(x, y, cw, ch), cardBg, border);
            SolidBrush bt(muted), bv(fg), bs(c);
            g.DrawString(title, -1, &fSub, RectF(x + 16, y + 12, cw - 32, 22), nullptr, &bt);
            g.DrawString(val.c_str(), -1, &fScore, RectF(x + 16, y + 36, cw - 32, 36), nullptr, &bv);
            g.DrawString(sub.c_str(), -1, &fSub, RectF(x + 16, y + 76, cw - 32, 24), nullptr, &bs);
        };

        std::wostringstream diskVal, diskSub;
        diskVal.setf(std::ios::fixed); diskVal.precision(1);
        diskVal << st->health.freeC_GB << L" GB Free";
        diskSub << L"Total C: " << st->health.totalC_GB << L" GB";

        std::wstring ramVal = std::to_wstring(st->health.ramLoadPct) + L"% Used";
        std::wstring upVal  = std::to_wstring(st->health.uptimeHours) + L" Hours";
        Color avCol = st->health.avActive ? Color(255, 16, 185, 129) : Color(255, 245, 158, 11);

        drawMetric(20.0f, y1, L"فضای درایو C", diskVal.str(), diskSub.str(), Color(255, 56, 189, 248));
        drawMetric(20.0f + cw + gap, y1, L"مصرف حافظه RAM", ramVal, L"بررسی لحظه‌ای حافظه", Color(255, 168, 85, 247));
        drawMetric(20.0f, y2, L"وضعیت آنتی‌ویروس", st->health.avStatus, st->health.avDetail, avCol);
        drawMetric(20.0f + cw + gap, y2, L"مدت روشن بودن (Uptime)", upVal, L"بدون ری‌استارت اجباری", Color(255, 14, 165, 233));

        // Status bar
        std::wstring msg = st->health.lastActionMsg.empty()
            ? L"آماده — گزینه‌های پایین برای مدیریت سریع سیستم هستند."
            : st->health.lastActionMsg;
        g.DrawString(msg.c_str(), -1, &fSub, RectF(22, (float)h - 42, (float)w - 44, 24), nullptr, &bMu);
    }

    BitBlt(hdc, 0, 0, w, h, memDc, 0, 0, SRCCOPY);
    SelectObject(memDc, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDc);
    ReleaseDC(hwnd, hdc);
}

static void LayoutButtons(HWND hwnd, AppState* st, bool show) {
    int cmd = show ? SW_SHOW : SW_HIDE;
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int y = rc.bottom - 94;
    int cols = 3;
    int gap = 10;
    int bw = (w - 40 - gap * (cols - 1)) / cols;
    int bh = 38;

    HWND btns[6] = { st->hBtnRefresh, st->hBtnSave, st->hBtnClean, st->hBtnCopy, st->hBtnTheme, st->hBtnFolder };
    for (int i = 0; i < 6; ++i) {
        int r = i / cols;
        int c = i % cols;
        int x = 20 + c * (bw + gap);
        int by = y + r * (bh + 8);
        MoveWindow(btns[i], x, by, bw, bh, TRUE);
        ShowWindow(btns[i], cmd);
    }
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    AppState* st = reinterpret_cast<AppState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        st = reinterpret_cast<AppState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));

        std::wstring logoPath = GetExeDir() + L"\\logo.png";
        Image* img = Image::FromFile(logoPath.c_str());
        if (img && img->GetLastStatus() == Ok) st->logo = img;
        else delete img;

        st->hFontUi = CreateFontW(-13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

        auto makeBtn = [&](const wchar_t* text, int id) {
            HWND b = CreateWindowW(L"BUTTON", text, WS_CHILD | BS_PUSHBUTTON, 0, 0, 100, 36, hwnd,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), cs->hInstance, nullptr);
            SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(st->hFontUi), TRUE);
            return b;
        };

        st->hBtnRefresh = makeBtn(L"اسکن مجدد", ID_BTN_REFRESH);
        st->hBtnSave    = makeBtn(L"ذخیره گزارش", ID_BTN_SAVE);
        st->hBtnClean   = makeBtn(L"پاک‌سازی Temp", ID_BTN_CLEAN);
        st->hBtnCopy    = makeBtn(L"کپی خلاصه", ID_BTN_COPY);
        st->hBtnTheme   = makeBtn(L"تم روشن/تیره", ID_BTN_THEME);
        st->hBtnFolder  = makeBtn(L"باز کردن پوشه", ID_BTN_FOLDER);

        CollectHealth(st->health);
        SetTimer(hwnd, 1, 30, nullptr);
        return 0;
    }

    case WM_TIMER: {
        if (!st->splashDone) {
            st->angle += 8.0f;
            if (st->angle >= 360.0f) st->angle -= 360.0f;
            ++st->splashTicks;
            if (st->splashTicks >= 55) { // ~1.6s minimal splash
                st->splashDone = true;
                KillTimer(hwnd, 1);
                LayoutButtons(hwnd, st, true);
            }
            PaintUI(hwnd, st);
        }
        return 0;
    }

    case WM_SIZE:
        if (st && st->splashDone) LayoutButtons(hwnd, st, true);
        return 0;

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == ID_BTN_REFRESH) {
            CollectHealth(st->health);
            st->health.lastActionMsg = L"وضعیت سیستم و آنتی‌ویروس به‌روزرسانی شد.";
            PaintUI(hwnd, st);
        } else if (id == ID_BTN_SAVE) {
            std::wstring outPath;
            if (SaveReportFile(st->health, outPath)) {
                st->health.lastActionMsg = L"گزارش ذخیره شد: " + outPath;
            } else {
                st->health.lastActionMsg = L"خطا در ذخیره Sadiq_Report.txt";
            }
            PaintUI(hwnd, st);
        } else if (id == ID_BTN_CLEAN) {
            if (MessageBoxW(hwnd, L"فایل‌های موقت امن در Temp پاک شوند؟", L"تأیید پاک‌سازی", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                size_t cnt = CleanTempFolder();
                CollectHealth(st->health);
                st->health.lastActionMsg = L"تعداد فایل‌های موقت پاک‌شده: " + std::to_wstring(cnt);
                PaintUI(hwnd, st);
            }
        } else if (id == ID_BTN_COPY) {
            CopyToClipboard(hwnd, BuildReportText(st->health));
            st->health.lastActionMsg = L"خلاصه گزارش در کلیپ‌بورد کپی شد.";
            PaintUI(hwnd, st);
        } else if (id == ID_BTN_THEME) {
            st->darkMode = !st->darkMode;
            PaintUI(hwnd, st);
        } else if (id == ID_BTN_FOLDER) {
            ShellExecuteW(nullptr, L"open", GetExeDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        return 0;
    }

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        BeginPaint(hwnd, &ps);
        if (st) PaintUI(hwnd, st);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_DESTROY:
        if (st) {
            delete st->logo;
            if (st->hFontUi) DeleteObject(st->hFontUi);
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    SetProcessDPIAware();

    GdiplusStartupInput gdiInput;
    AppState state{};
    if (GdiplusStartup(&state.gdiplusToken, &gdiInput, nullptr) != Ok) return 1;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"SadiqHealthMinimalWnd";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"Sadiq Health — مجتمع فرهنگی آموزشی امام صادق",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 700, 490,
        nullptr, nullptr, hInstance, &state
    );

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    GdiplusShutdown(state.gdiplusToken);
    return 0;
}
