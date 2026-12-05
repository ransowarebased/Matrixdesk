#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shlobj.h>
#include <intrin.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cwchar>
#include <memory>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

namespace {
constexpr UINT_PTR subclassId = 0x4D44534B;
constexpr UINT wallpaperCommand = 0x1F00;
constexpr UINT resetCommand = 0x1F10;
constexpr UINT wallpaperButtonId = 0x4D44;
constexpr uintptr_t wallpaperReturnRva = 0x799710;
constexpr uintptr_t homeClientRectangleReturnRva = 0x7996B0;
constexpr wchar_t panelProperty[] = L"Matrixdesk.HomePanel";
constexpr wchar_t rootProperty[] = L"Matrixdesk.Root";
constexpr wchar_t buttonProperty[] = L"Matrixdesk.WallpaperButton";
constexpr COLORREF matrixAccent = RGB(0, 235, 117);
constexpr COLORREF matrixBackground = RGB(5, 16, 10);

using FillRectFunction = int(WINAPI*)(HDC, const RECT*, HBRUSH);
using BeginPaintFunction = HDC(WINAPI*)(HWND, LPPAINTSTRUCT);
using EndPaintFunction = BOOL(WINAPI*)(HWND, const PAINTSTRUCT*);
using SetTextColorFunction = COLORREF(WINAPI*)(HDC, COLORREF);
using GetClientRectFunction = BOOL(WINAPI*)(HWND, LPRECT);
using CreateWindowFunction = HWND(WINAPI*)(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int,
                                         HWND, HMENU, HINSTANCE, LPVOID);

FillRectFunction originalFillRect = nullptr;
BeginPaintFunction originalBeginPaint = nullptr;
EndPaintFunction originalEndPaint = nullptr;
SetTextColorFunction originalSetTextColor = nullptr;
GetClientRectFunction originalGetClientRect = nullptr;
CreateWindowFunction originalCreateWindow = nullptr;
std::atomic<bool> initialized{false};
uintptr_t payloadBase = 0;
UINT initializeMessage = 0;
ULONG_PTR gdiplusToken = 0;
std::mutex wallpaperMutex;
std::unique_ptr<Gdiplus::Bitmap> wallpaper;
std::wstring settingsPath;
thread_local std::vector<HWND> paintWindows;
thread_local HWND homePanelWindow = nullptr;

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                                  UINT_PTR identifier, DWORD_PTR referenceData);

HWND currentPaintWindow() {
    return paintWindows.empty() ? nullptr : paintWindows.back();
}

bool isHomeContext(HDC dc) {
    HWND window = currentPaintWindow();
    if (window == nullptr) {
        window = WindowFromDC(dc);
    }
    while (window != nullptr) {
        if (GetPropW(window, panelProperty) != nullptr) {
            return true;
        }
        window = GetParent(window);
    }
    return false;
}

COLORREF backgroundColor(COLORREF color) {
    const int red = GetRValue(color);
    const int green = GetGValue(color);
    const int blue = GetBValue(color);
    const int maximum = std::max({red, green, blue});
    const int minimum = std::min({red, green, blue});
    if (red > 140 && red > green * 3 / 2 && red > blue * 3 / 2) {
        return RGB(0, 180, 83);
    }
    if (maximum - minimum < 30) {
        if (maximum < 45) {
            return matrixBackground;
        }
        if (maximum < 130) {
            return RGB(12, 33, 21);
        }
        return RGB(23, 55, 35);
    }
    return color;
}

COLORREF foregroundColor(COLORREF color) {
    const int red = GetRValue(color);
    const int green = GetGValue(color);
    const int blue = GetBValue(color);
    const int maximum = std::max({red, green, blue});
    const int minimum = std::min({red, green, blue});
    if (maximum - minimum < 28) {
        return maximum > 170 ? RGB(198, 255, 216) : RGB(114, 181, 135);
    }
    return color;
}

void invalidateHomePanels() {
    EnumWindows([](HWND window, LPARAM) -> BOOL {
        DWORD processId = 0;
        GetWindowThreadProcessId(window, &processId);
        if (processId == GetCurrentProcessId() && GetPropW(window, rootProperty) != nullptr) {
            RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        }
        return TRUE;
    }, 0);
}

bool loadWallpaper(const wchar_t* path) {
    if (path == nullptr || *path == L'\0') {
        std::lock_guard<std::mutex> lock(wallpaperMutex);
        wallpaper.reset();
        return true;
    }
    auto candidate = std::make_unique<Gdiplus::Bitmap>(path);
    if (candidate->GetLastStatus() != Gdiplus::Ok || candidate->GetWidth() == 0 ||
        candidate->GetHeight() == 0) {
        return false;
    }
    std::lock_guard<std::mutex> lock(wallpaperMutex);
    wallpaper = std::move(candidate);
    return true;
}

void chooseWallpaper(HWND window) {
    std::vector<wchar_t> filename(32768, L'\0');
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = GetAncestor(window, GA_ROOT);
    dialog.lpstrFilter = L"Imagens (*.png;*.jpg;*.jpeg;*.bmp)\0*.png;*.jpg;*.jpeg;*.bmp\0Todos os arquivos\0*.*\0";
    dialog.lpstrFile = filename.data();
    dialog.nMaxFile = static_cast<DWORD>(filename.size());
    dialog.lpstrTitle = L"Matrixdesk - Escolher wallpaper";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&dialog) == FALSE) {
        return;
    }
    if (!loadWallpaper(filename.data())) {
        MessageBoxW(window, L"Nao foi possivel abrir essa imagem.", L"Matrixdesk", MB_OK | MB_ICONERROR);
        return;
    }
    if (!settingsPath.empty()) {
        WritePrivateProfileStringW(L"Appearance", L"Wallpaper", filename.data(), settingsPath.c_str());
    }
    invalidateHomePanels();
}

void resetWallpaper() {
    loadWallpaper(L"");
    if (!settingsPath.empty()) {
        WritePrivateProfileStringW(L"Appearance", L"Wallpaper", L"", settingsPath.c_str());
    }
    invalidateHomePanels();
}

void drawWallpaper(HDC dc, const RECT& rectangle) {
    const int width = rectangle.right - rectangle.left;
    const int height = rectangle.bottom - rectangle.top;
    if (width <= 0 || height <= 0) {
        return;
    }
    Gdiplus::Graphics graphics(dc);
    graphics.SetClip(Gdiplus::Rect(rectangle.left, rectangle.top, width, height));
    graphics.SetCompositingMode(Gdiplus::CompositingModeSourceOver);
    {
        std::lock_guard<std::mutex> lock(wallpaperMutex);
        if (wallpaper != nullptr) {
            const auto imageWidth = static_cast<Gdiplus::REAL>(wallpaper->GetWidth());
            const auto imageHeight = static_cast<Gdiplus::REAL>(wallpaper->GetHeight());
            const auto targetWidth = static_cast<Gdiplus::REAL>(width);
            const auto targetHeight = static_cast<Gdiplus::REAL>(height);
            const auto scale = std::max(targetWidth / imageWidth, targetHeight / imageHeight);
            const auto sourceWidth = targetWidth / scale;
            const auto sourceHeight = targetHeight / scale;
            graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            graphics.DrawImage(wallpaper.get(), Gdiplus::RectF(static_cast<Gdiplus::REAL>(rectangle.left),
                               static_cast<Gdiplus::REAL>(rectangle.top), targetWidth, targetHeight),
                               (imageWidth - sourceWidth) / 2, (imageHeight - sourceHeight) / 2,
                               sourceWidth, sourceHeight, Gdiplus::UnitPixel);
            Gdiplus::SolidBrush shade(Gdiplus::Color(110, 0, 12, 5));
            graphics.FillRectangle(&shade, rectangle.left, rectangle.top, width, height);
            return;
        }
    }
    Gdiplus::LinearGradientBrush background(
        Gdiplus::Point(rectangle.left, rectangle.top),
        Gdiplus::Point(rectangle.right, rectangle.bottom),
        Gdiplus::Color(255, 3, 13, 7), Gdiplus::Color(255, 9, 35, 19));
    graphics.FillRectangle(&background, rectangle.left, rectangle.top, width, height);
    Gdiplus::FontFamily family(L"Consolas");
    Gdiplus::Font font(&family, 12, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush codeBrush(Gdiplus::Color(38, 0, 220, 100));
    constexpr wchar_t code[] = L"1\n0\n1\n1\n0\n0\n1\n0\n1\n0\n0\n1";
    for (int x = rectangle.left + 18; x < rectangle.right; x += 54) {
        const int offset = ((x / 54) * 47) % 220;
        graphics.DrawString(code, -1, &font,
            Gdiplus::PointF(static_cast<Gdiplus::REAL>(x),
                            static_cast<Gdiplus::REAL>(rectangle.top + offset)), &codeBrush);
    }
}

void positionButton(HWND window) {
    const auto button = reinterpret_cast<HWND>(GetPropW(window, buttonProperty));
    if (button == nullptr) {
        return;
    }
    RECT rectangle{};
    GetClientRect(window, &rectangle);
    const int dpi = static_cast<int>(GetDpiForWindow(window));
    const int width = MulDiv(148, dpi, 96);
    const int height = MulDiv(32, dpi, 96);
    const int margin = MulDiv(14, dpi, 96);
    SetWindowPos(button, HWND_TOP, std::max(margin, static_cast<int>(rectangle.right) - width - margin),
                 std::max(margin, static_cast<int>(rectangle.bottom) - height - margin), width, height, SWP_NOACTIVATE);
}

void initializeWindow(HWND window, bool root) {
    if (root) {
        wchar_t title[256]{};
        GetWindowTextW(window, title, static_cast<int>(std::size(title)));
        if (*title == L'\0' || wcscmp(title, L"AnyDesk") == 0) {
            SetWindowTextW(window, L"Matrixdesk");
        }
        if (HMENU menu = GetSystemMenu(window, FALSE); menu != nullptr) {
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, wallpaperCommand, L"Escolher wallpaper...");
            AppendMenuW(menu, MF_STRING, resetCommand, L"Restaurar fundo Matrix");
        }
    } else if (GetPropW(window, buttonProperty) == nullptr) {
        const auto button = originalCreateWindow(0, L"BUTTON", L"Wallpaper...",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 148, 32, window,
            reinterpret_cast<HMENU>(static_cast<UINT_PTR>(wallpaperButtonId)),
            GetModuleHandleW(nullptr), nullptr);
        if (button != nullptr) {
            SetPropW(window, buttonProperty, button);
            positionButton(window);
        }
    }
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

void configureWindow(HWND window, bool root) {
    const auto property = root ? rootProperty : panelProperty;
    if (window == nullptr || GetPropW(window, property) != nullptr) {
        return;
    }
    if (SetWindowSubclass(window, windowProcedure, subclassId, root ? 1U : 0U) == FALSE) {
        return;
    }
    SetPropW(window, property, reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(1)));
    PostMessageW(window, initializeMessage, 0, 0);
}

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                                  UINT_PTR identifier, DWORD_PTR referenceData) {
    if (message == initializeMessage) {
        initializeWindow(window, referenceData != 0);
        return 0;
    }
    if (message == WM_SETTEXT && referenceData != 0 && lParam != 0 &&
        wcscmp(reinterpret_cast<const wchar_t*>(lParam), L"AnyDesk") == 0) {
        return DefSubclassProc(window, message, wParam, reinterpret_cast<LPARAM>(L"Matrixdesk"));
    }
    if ((message == WM_COMMAND && LOWORD(wParam) == wallpaperButtonId) ||
        (message == WM_SYSCOMMAND && (wParam & 0xFFF0U) == wallpaperCommand)) {
        chooseWallpaper(window);
        return 0;
    }
    if (message == WM_SYSCOMMAND && (wParam & 0xFFF0U) == resetCommand) {
        resetWallpaper();
        return 0;
    }
    if (message == WM_SIZE && referenceData == 0) {
        positionButton(window);
    }
    if (message == WM_DRAWITEM && wParam == wallpaperButtonId) {
        const auto* item = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        const auto brush = CreateSolidBrush((item->itemState & ODS_SELECTED) != 0 ? RGB(8, 70, 35) : RGB(7, 37, 20));
        originalFillRect(item->hDC, &item->rcItem, brush);
        DeleteObject(brush);
        const auto border = CreateSolidBrush(matrixAccent);
        FrameRect(item->hDC, &item->rcItem, border);
        DeleteObject(border);
        SetBkMode(item->hDC, TRANSPARENT);
        originalSetTextColor(item->hDC, matrixAccent);
        RECT textRectangle = item->rcItem;
        DrawTextW(item->hDC, L"Wallpaper...", -1, &textRectangle, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if ((item->itemState & ODS_FOCUS) != 0) {
            InflateRect(&textRectangle, -4, -4);
            DrawFocusRect(item->hDC, &textRectangle);
        }
        return TRUE;
    }
    if (message == WM_NCDESTROY) {
        RemovePropW(window, panelProperty);
        RemovePropW(window, rootProperty);
        RemovePropW(window, buttonProperty);
        RemoveWindowSubclass(window, windowProcedure, identifier);
    }
    return DefSubclassProc(window, message, wParam, lParam);
}

int WINAPI fillRectHook(HDC dc, const RECT* rectangle, HBRUSH brush) {
    const auto caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    const bool homeBackground = caller == payloadBase + wallpaperReturnRva;
    if (homeBackground) {
        configureWindow(homePanelWindow, false);
    }
    LOGBRUSH information{};
    HBRUSH replacement = nullptr;
    if ((homeBackground || isHomeContext(dc)) &&
        GetObjectW(brush, sizeof(information), &information) == sizeof(information) &&
        information.lbStyle == BS_SOLID) {
        const auto color = backgroundColor(information.lbColor);
        if (color != information.lbColor) {
            replacement = CreateSolidBrush(color);
        }
    }
    const int result = originalFillRect(dc, rectangle, replacement != nullptr ? replacement : brush);
    if (replacement != nullptr) {
        DeleteObject(replacement);
    }
    if (homeBackground && rectangle != nullptr) {
        drawWallpaper(dc, *rectangle);
    }
    return result;
}

HDC WINAPI beginPaintHook(HWND window, LPPAINTSTRUCT paint) {
    const auto dc = originalBeginPaint(window, paint);
    paintWindows.push_back(window);
    return dc;
}

BOOL WINAPI endPaintHook(HWND window, const PAINTSTRUCT* paint) {
    const auto result = originalEndPaint(window, paint);
    if (!paintWindows.empty()) {
        paintWindows.pop_back();
    }
    return result;
}

COLORREF WINAPI setTextColorHook(HDC dc, COLORREF color) {
    return originalSetTextColor(dc, isHomeContext(dc) ? foregroundColor(color) : color);
}

BOOL WINAPI getClientRectHook(HWND window, LPRECT rectangle) {
    const auto caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    const auto result = originalGetClientRect(window, rectangle);
    if (caller == payloadBase + homeClientRectangleReturnRva) {
        homePanelWindow = window;
    }
    return result;
}

HWND WINAPI createWindowHook(DWORD extendedStyle, LPCWSTR className, LPCWSTR title, DWORD style,
    int x, int y, int width, int height, HWND parent, HMENU menu, HINSTANCE instance, LPVOID parameter) {
    const auto window = originalCreateWindow(extendedStyle, className, title, style, x, y,
                                             width, height, parent, menu, instance, parameter);
    if (window != nullptr && parent == nullptr) {
        wchar_t actualClass[128]{};
        GetClassNameW(window, actualClass, static_cast<int>(std::size(actualClass)));
        if (wcsncmp(actualClass, L"ad_win#2", 8) == 0) {
            configureWindow(window, true);
        }
    }
    return window;
}

template<typename Function>
void replaceImport(void* image, const char* name, Function replacement, Function& original) {
    auto* bytes = static_cast<unsigned char*>(image);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(bytes);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(bytes + dos->e_lfanew);
    const auto directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    auto* descriptor = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(bytes + directory.VirtualAddress);
    for (; descriptor->Name != 0; ++descriptor) {
        if (descriptor->OriginalFirstThunk == 0) {
            continue;
        }
        const auto* lookup = reinterpret_cast<const IMAGE_THUNK_DATA32*>(bytes + descriptor->OriginalFirstThunk);
        auto* addresses = reinterpret_cast<IMAGE_THUNK_DATA32*>(bytes + descriptor->FirstThunk);
        for (; lookup->u1.AddressOfData != 0; ++lookup, ++addresses) {
            if (IMAGE_SNAP_BY_ORDINAL32(lookup->u1.Ordinal)) {
                continue;
            }
            const auto* import = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(bytes + lookup->u1.AddressOfData);
            if (strcmp(reinterpret_cast<const char*>(import->Name), name) != 0) {
                continue;
            }
            DWORD oldProtection = 0;
            if (VirtualProtect(&addresses->u1.Function, sizeof(DWORD), PAGE_READWRITE, &oldProtection) == FALSE) {
                return;
            }
            original = reinterpret_cast<Function>(static_cast<uintptr_t>(addresses->u1.Function));
            addresses->u1.Function = static_cast<DWORD>(reinterpret_cast<uintptr_t>(replacement));
            DWORD ignored = 0;
            VirtualProtect(&addresses->u1.Function, sizeof(DWORD), oldProtection, &ignored);
            return;
        }
    }
}
}

extern "C" void __cdecl MatrixInit(void* image) {
    if (initialized.exchange(true)) {
        return;
    }
    const auto* commandLine = GetCommandLineW();
    if (wcsstr(commandLine, L"--local-service") != nullptr ||
        wcsstr(commandLine, L"--local-control") != nullptr || wcsstr(commandLine, L"--version") != nullptr) {
        return;
    }
    payloadBase = reinterpret_cast<uintptr_t>(image);
    originalCreateWindow = &CreateWindowExW;
    originalBeginPaint = &BeginPaint;
    originalEndPaint = &EndPaint;
    originalSetTextColor = &SetTextColor;
    originalGetClientRect = &GetClientRect;
    originalFillRect = &FillRect;
    Gdiplus::GdiplusStartupInput startup;
    if (Gdiplus::GdiplusStartup(&gdiplusToken, &startup, nullptr) != Gdiplus::Ok) {
        return;
    }
    wchar_t localAppData[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, localAppData))) {
        const std::wstring directory = std::wstring(localAppData) + L"\\Matrixdesk";
        CreateDirectoryW(directory.c_str(), nullptr);
        settingsPath = directory + L"\\appearance.ini";
        std::vector<wchar_t> path(32768, L'\0');
        GetPrivateProfileStringW(L"Appearance", L"Wallpaper", L"", path.data(),
                                static_cast<DWORD>(path.size()), settingsPath.c_str());
        loadWallpaper(path.data());
    }
    initializeMessage = RegisterWindowMessageW(L"Matrixdesk.Initialize.v1");
    replaceImport(image, "CreateWindowExW", createWindowHook, originalCreateWindow);
    replaceImport(image, "BeginPaint", beginPaintHook, originalBeginPaint);
    replaceImport(image, "EndPaint", endPaintHook, originalEndPaint);
    replaceImport(image, "SetTextColor", setTextColorHook, originalSetTextColor);
    replaceImport(image, "GetClientRect", getClientRectHook, originalGetClientRect);
    replaceImport(image, "FillRect", fillRectHook, originalFillRect);
}
