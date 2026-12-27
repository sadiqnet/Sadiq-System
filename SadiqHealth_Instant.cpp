#define UNICODE
#define _UNICODE
#include <windows.h>
#include <gdiplus.h>
#include <string>
#include <cstdio>
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "user32.lib")

using namespace Gdiplus;

enum class HealthStatus { Healthy, Balanced, NotHealthy };

struct SystemReport {
    double freeC_GB = 0.0;
    DWORD ramLoadPercent = 0;
    ULONGLONG uptimeSec = 0;
    HealthStatus status = HealthStatus::Balanced;
};

static SystemReport EvaluateSystem() {
    SystemReport r;

    ULARGE_INTEGER freeBytes{}, totalBytes{};
    if (GetDiskFreeSpaceExW(L"C:\\", &freeBytes, &totalBytes, nullptr)) {
        r.freeC_GB = static_cast<double>(freeBytes.QuadPart) / (1024.0 * 1024.0 * 1024.0);
    }

    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    if (GlobalMemoryStatusEx(&mem)) {
        r.ramLoadPercent = mem.dwMemoryLoad;
    }

    r.uptimeSec = GetTickCount64() / 1000ULL;

    int score = 0;
    if (r.freeC_GB >= 25.0) score += 2;
    else if (r.freeC_GB >= 10.0) score += 1;

    if (r.ramLoadPercent <= 65) score += 2;
    else if (r.ramLoadPercent <= 85) score += 1;

    if (r.uptimeSec <= 180) score += 1;

    if (score >= 4) r.status = HealthStatus::Healthy;
    else if (score >= 2) r.status = HealthStatus::Balanced;
    else r.status = HealthStatus::NotHealthy;

    return r;
}

static const wchar_t* StatusText(HealthStatus s) {
    switch (s) {
        case HealthStatus::Healthy:  return L"Health";
        case HealthStatus::Balanced: return L"Balanced";
        default:                     return L"Not Health";
    }
}

static std::wstring GetExeDir() {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::wstring path(exePath);
    size_t pos = path.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? L"" : path.substr(0, pos + 1);
}

static void SaveReport(const SystemReport& r) {
    std::wstring outFile = GetExeDir() + L"Sadiq_Report.txt";
    FILE* fp = nullptr;
    _wfopen_s(&fp, outFile.c_str(), L"w, ccs=UTF-8");
    if (fp) {
        fwprintf(fp, L"مجتمع فرهنگی آموزشی امام صادق - گزارش سلامت (بدون ری‌استارت)\n");
        fwprintf(fp, L"وضعیت: %s\n", StatusText(r.status));
        fwprintf(fp, L"فضای خالی C: %.1f GB\n", r.freeC_GB);
        fwprintf(fp, L"مصرف RAM: %lu%%\n", r.ramLoadPercent);
        fwprintf(fp, L"زمان سپری‌شده از بوت: %llu ثانیه\n", r.uptimeSec);
        fclose(fp);
    }
}

struct AppState {
    Image* logo = nullptr;
    float angle = 0.0f;
    bool done = false;
    SystemReport report{};
};

static void DrawSplash(HWND hwnd, AppState* st) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    HDC hdcScreen = GetDC(hwnd);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    HBITMAP hBmp = CreateCompatibleBitmap(hdcScreen, w, h);
    HGDIOBJ oldBmp = SelectObject(hdcMem, hBmp);

    Graphics g(hdcMem);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.Clear(Color(255, 11, 23, 48));

    float cx = w / 2.0f;
    float cy = h / 2.0f - 20.0f;

    Pen ringPen(Color(190, 196, 154, 69), 4.0f);
    g.DrawEllipse(&ringPen, cx - 120.0f, cy - 120.0f, 240.0f, 240.0f);

    if (st->logo && st->logo->GetLastStatus() == Ok) {
        GraphicsState gs = g.Save();
        g.TranslateTransform(cx, cy);
        g.RotateTransform(st->angle);
        float size = 195.0f;
        g.DrawImage(st->logo, -size / 2.0f, -size / 2.0f, size, size);
        g.Restore(gs);
    }

    FontFamily ff(L"Tahoma");
    Font titleFont(&ff, 22, FontStyleBold, UnitPixel);
    Font subFont(&ff, 30, FontStyleBold, UnitPixel);
    Font detailFont(&ff, 18, FontStyleRegular, UnitPixel);

    SolidBrush goldBrush(Color(255, 235, 198, 110));
    SolidBrush infoBrush(Color(255, 220, 230, 245));
    SolidBrush statusBrush(
        st->report.status == HealthStatus::Healthy  ? Color(255, 76, 217, 130) :
        st->report.status == HealthStatus::Balanced ? Color(255, 255, 204, 77)  :
                                                      Color(255, 255, 92, 92)
    );

    StringFormat sf;
    sf.SetAlignment(StringAlignmentCenter);

    RectF titleRect(0, h - 165.0f, static_cast<float>(w), 40.0f);
    g.DrawString(L"مجتمع فرهنگی آموزشی امام صادق - بررسی فوری سلامت", -1, &titleFont, titleRect, &sf, &goldBrush);

    std::wstring line = st->done
        ? (std::wstring(L"وضعیت نهایی: ") + StatusText(st->report.status))
        : L"در حال بررسی وضعیت سیستم...";
    RectF subRect(0, h - 120.0f, static_cast<float>(w), 50.0f);
    g.DrawString(line.c_str(), -1, &subFont, subRect, &sf, st->done ? &statusBrush : &infoBrush);

    if (st->done) {
        wchar_t buf[160]{};
        swprintf_s(buf, L"فضای خالی C: %.1f GB   |   مصرف RAM: %lu%%   |   Uptime: %llu s",
                  st->report.freeC_GB, st->report.ramLoadPercent, st->report.uptimeSec);
        RectF detailRect(0, h - 65.0f, static_cast<float>(w), 35.0f);
        g.DrawString(buf, -1, &detailFont, detailRect, &sf, &infoBrush);
    }

    BitBlt(hdcScreen, 0, 0, w, h, hdcMem, 0, 0, SRCCOPY);

    SelectObject(hdcMem, oldBmp);
    DeleteObject(hBmp);
    DeleteDC(hdcMem);
    ReleaseDC(hwnd, hdcScreen);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    static AppState* st = nullptr;

    switch (msg) {
        case WM_CREATE: {
            st = reinterpret_cast<AppState*>(reinterpret_cast<CREATESTRUCT*>(lParam)->lpCreateParams);
            std::wstring logoPath = GetExeDir() + L"logo.png";
            st->logo = Image::FromFile(logoPath.c_str());
            SetTimer(hwnd, 1, 16, nullptr);   // چرخش نرم لوگو
            SetTimer(hwnd, 2, 1600, nullptr); // اجرای بررسی پس از شروع اسپلش
            return 0;
        }
        case WM_TIMER:
            if (wParam == 1 && st) {
                st->angle += st->done ? 0.8f : 5.0f;
                if (st->angle >= 360.0f) st->angle -= 360.0f;
                DrawSplash(hwnd, st);
            } else if (wParam == 2 && st && !st->done) {
                KillTimer(hwnd, 2);
                st->report = EvaluateSystem();
                SaveReport(st->report);
                st->done = true;
                SetTimer(hwnd, 3, 5000, nullptr); // نمایش نتیجه و خروج خودکار
            } else if (wParam == 3) {
                PostQuitMessage(0);
            }
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE || wParam == VK_RETURN) {
                PostQuitMessage(0);
            }
            return 0;
        case WM_DESTROY:
            if (st && st->logo) {
                delete st->logo;
                st->logo = nullptr;
            }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    SetProcessDPIAware();

    GdiplusStartupInput gdiInput;
    ULONG_PTR gdiToken = 0;
    if (GdiplusStartup(&gdiToken, &gdiInput, nullptr) != Ok) {
        return 1;
    }

    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"SadiqInstantHealthWnd";
    RegisterClassW(&wc);

    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    AppState state{};

    HWND hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        wc.lpszClassName,
        L"Sadiq Health Instant",
        WS_POPUP | WS_VISIBLE,
        0, 0, sw, sh,
        nullptr, nullptr, hInst, &state
    );

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    GdiplusShutdown(gdiToken);
    return 0;
}