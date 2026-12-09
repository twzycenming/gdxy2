#include "screencapture.h"
#include <windows.h>
#include <shlwapi.h>
#include <gdiplus.h>
#include <algorithm>
#include <string>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "msimg32.lib")

using namespace Gdiplus;

namespace ScreenCaptureTool {
    struct CaptureState {
        HWND hwndCapture;
        bool isSelecting;
        bool hasStartedDrag;
        POINT startPoint;
        POINT endPoint;
        ULONG_PTR gdiplusToken;
        bool gdiplusInitialized;
    };

    static CaptureState g_state = { NULL, false, false, {0,0}, {0,0}, 0, false };

    static void GetEncoderClsid(const WCHAR* format, CLSID* pClsid);
    static void EnsureImgDirectoryExists();
    static void SaveToClipboard(HBITMAP hBitmap);
    static void CaptureScreenRect();
    static LRESULT CALLBACK CaptureWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    static DWORD WINAPI CaptureThreadFunc(LPVOID lpParam);

    // 获取 GDI+ 图像编码器
    static void GetEncoderClsid(const WCHAR* format, CLSID* pClsid) {
        UINT num = 0, size = 0;
        ImageCodecInfo* pImageCodecInfo = NULL;
        GetImageEncodersSize(&num, &size);
        if (size == 0) return;
        pImageCodecInfo = (ImageCodecInfo*)(malloc(size));
        if (!pImageCodecInfo) return;
        GetImageEncoders(num, size, pImageCodecInfo);
        for (UINT j = 0; j < num; ++j) {
            if (wcscmp(pImageCodecInfo[j].MimeType, format) == 0) {
                *pClsid = pImageCodecInfo[j].Clsid;
                free(pImageCodecInfo);
                return;
            }
        }
        free(pImageCodecInfo);
    }

    // 确保目录存在
    static void EnsureImgDirectoryExists() {
        char path[MAX_PATH];
        GetCurrentDirectoryA(MAX_PATH, path);
        std::string imgDir = std::string(path) + "\\img";
        DWORD attr = GetFileAttributesA(imgDir.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
            CreateDirectoryA(imgDir.c_str(), NULL);
        }
    }

    // 复制到剪贴板
    static void SaveToClipboard(HBITMAP hBitmap) {
        if (OpenClipboard(NULL)) {
            EmptyClipboard();
            BITMAP bmp;
            GetObject(hBitmap, sizeof(BITMAP), &bmp);
            DWORD dwBmpSize = ((bmp.bmWidth * 32 + 31) / 32) * 4 * bmp.bmHeight;
            HANDLE hDIB = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + dwBmpSize);
            if (hDIB) {
                BITMAPINFOHEADER* pbmi = (BITMAPINFOHEADER*)GlobalLock(hDIB);
                pbmi->biSize = sizeof(BITMAPINFOHEADER);
                pbmi->biWidth = bmp.bmWidth;
                pbmi->biHeight = -bmp.bmHeight; 
                pbmi->biPlanes = 1;
                pbmi->biBitCount = 32;
                pbmi->biCompression = BI_RGB;
                pbmi->biSizeImage = dwBmpSize;
                
                HDC hdc = GetDC(NULL);
                GetDIBits(hdc, hBitmap, 0, bmp.bmHeight, 
                          (BYTE*)pbmi + sizeof(BITMAPINFOHEADER), 
                          (BITMAPINFO*)pbmi, DIB_RGB_COLORS);
                ReleaseDC(NULL, hdc);
                GlobalUnlock(hDIB);
                SetClipboardData(CF_DIB, hDIB);
            }
            CloseClipboard();
        }
    }

    // 执行真实的屏幕截取与保存
    static void CaptureScreenRect() {
        int width = abs(g_state.endPoint.x - g_state.startPoint.x);
        int height = abs(g_state.endPoint.y - g_state.startPoint.y);
        if (width < 2 || height < 2) return;

        int x = std::min(g_state.startPoint.x, g_state.endPoint.x);
        int y = std::min(g_state.startPoint.y, g_state.endPoint.y);

        EnsureImgDirectoryExists();

        HDC hdcScreen = GetDC(NULL);
        HDC hdcMem = CreateCompatibleDC(hdcScreen);
        HBITMAP hBitmap = CreateCompatibleBitmap(hdcScreen, width, height);
        HBITMAP hOldBitmap = (HBITMAP)SelectObject(hdcMem, hBitmap);

        BitBlt(hdcMem, 0, 0, width, height, hdcScreen, x, y, SRCCOPY);
        SelectObject(hdcMem, hOldBitmap);

        Bitmap bitmap(hBitmap, NULL);
        CLSID pngClsid;
        GetEncoderClsid(L"image/png", &pngClsid);

        char timeStr[30];
        SYSTEMTIME st;
        GetLocalTime(&st);
        sprintf_s(timeStr, "%04d%02d%02d_%02d%02d%02d.png",
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

        WCHAR widePath[MAX_PATH];
        swprintf_s(widePath, L".\\img\\%hs", timeStr);
        bitmap.Save(widePath, &pngClsid, NULL);

        SaveToClipboard(hBitmap);

        DeleteObject(hBitmap);
        DeleteDC(hdcMem);
        ReleaseDC(NULL, hdcScreen);

        std::string filename = ".\\img\\" + std::string(timeStr);
        std::string msg = "截图已保存到: " + filename + "\n\n同时已复制到系统剪贴板！";
        MessageBox(NULL, msg.c_str(), "截图成功", MB_OK | MB_ICONINFORMATION);
    }

    // 截图窗口消息处理
    static LRESULT CALLBACK CaptureWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
        switch (message) {
            case WM_SETCURSOR:
                SetCursor(LoadCursor(NULL, IDC_CROSS));
                return TRUE;
            case WM_ERASEBKGND:
                return 1;

            case WM_PAINT: {
                PAINTSTRUCT ps;
                HDC hdc = BeginPaint(hwnd, &ps);
                RECT rc;
                GetClientRect(hwnd, &rc);
                
                HDC hdcMem = CreateCompatibleDC(hdc);
                HBITMAP hbmMem = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
                HBITMAP hbmOld = (HBITMAP)SelectObject(hdcMem, hbmMem);

                HBRUSH hBrush = CreateSolidBrush(RGB(0, 0, 0));
                FillRect(hdcMem, &rc, hBrush);
                DeleteObject(hBrush);

                if (g_state.isSelecting && g_state.hasStartedDrag) {
                    int x = std::min(g_state.startPoint.x, g_state.endPoint.x);
                    int y = std::min(g_state.startPoint.y, g_state.endPoint.y);
                    int w = abs(g_state.endPoint.x - g_state.startPoint.x);
                    int h = abs(g_state.endPoint.y - g_state.startPoint.y);

                    HPEN hPen = CreatePen(PS_SOLID, 2, RGB(0, 120, 215));
                    HPEN hOldPen = (HPEN)SelectObject(hdcMem, hPen);
                    HBRUSH hNullBrush = (HBRUSH)GetStockObject(NULL_BRUSH);
                    HBRUSH hOldBrush = (HBRUSH)SelectObject(hdcMem, hNullBrush);

                    Rectangle(hdcMem, x, y, x + w, y + h);

                    SelectObject(hdcMem, hOldPen);
                    SelectObject(hdcMem, hOldBrush);
                    DeleteObject(hPen);
                }

                BitBlt(hdc, 0, 0, rc.right, rc.bottom, hdcMem, 0, 0, SRCCOPY);
                SelectObject(hdcMem, hbmOld);
                DeleteObject(hbmMem);
                DeleteDC(hdcMem);
                EndPaint(hwnd, &ps);
                break;
            }

            case WM_MOUSEMOVE:
                if (g_state.isSelecting && g_state.hasStartedDrag) {
                    g_state.endPoint = { LOWORD(lParam), HIWORD(lParam) };
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                break;

            case WM_LBUTTONDOWN:
                if (g_state.isSelecting) {
                    g_state.hasStartedDrag = true;
                    g_state.startPoint = { LOWORD(lParam), HIWORD(lParam) };
                    g_state.endPoint = g_state.startPoint;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                break;

            case WM_LBUTTONUP:
                if (g_state.isSelecting && g_state.hasStartedDrag) {
                    g_state.endPoint = { LOWORD(lParam), HIWORD(lParam) };
                    ShowWindow(hwnd, SW_HIDE);
                    CaptureScreenRect();
                    ReleaseCapture();
                    g_state.isSelecting = false;
                    DestroyWindow(hwnd);
                    g_state.hwndCapture = NULL;
                    PostQuitMessage(0);
                }
                break;

            case WM_RBUTTONDOWN:
            {
                return 0;
            }
            case WM_RBUTTONUP:
            {
                if (g_state.isSelecting) {
                    ReleaseCapture();
                    g_state.isSelecting = false;
                    DestroyWindow(hwnd);
                    g_state.hwndCapture = NULL;
                    PostQuitMessage(0);
                }
                return 0;
            }
            case WM_CONTEXTMENU:
            {
                return 0;
            }
            case WM_KEYDOWN:
                if (wParam == VK_ESCAPE || message == WM_RBUTTONDOWN) {
                    if (g_state.isSelecting) {
                        ReleaseCapture();
                        g_state.isSelecting = false;
                        DestroyWindow(hwnd);
                        g_state.hwndCapture = NULL;
                        PostQuitMessage(0);
                    }
                }
                break;

            default:
                return DefWindowProc(hwnd, message, wParam, lParam);
        }
        return 0;
    }

    static DWORD WINAPI CaptureThreadFunc(LPVOID lpParam) {
        HINSTANCE hInstance = GetModuleHandle(NULL);

        if (!g_state.gdiplusInitialized) {
            GdiplusStartupInput gdiplusStartupInput;
            GdiplusStartup(&g_state.gdiplusToken, &gdiplusStartupInput, NULL);
            g_state.gdiplusInitialized = true;
        }

        WNDCLASSEX wcCapture = { 0 };
        wcCapture.cbSize = sizeof(WNDCLASSEX);
        wcCapture.lpfnWndProc = CaptureWndProc;
        wcCapture.hInstance = hInstance;
        wcCapture.hCursor = LoadCursor(NULL, IDC_CROSS);
        wcCapture.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
        wcCapture.lpszClassName = "CaptureOverlay_SCT_Internal";
        RegisterClassEx(&wcCapture);

        g_state.isSelecting = true;
        g_state.hasStartedDrag = false;
        g_state.startPoint = { 0, 0 };
        g_state.endPoint = { 0, 0 };

        g_state.hwndCapture = CreateWindowEx(
            WS_EX_TOPMOST | WS_EX_LAYERED,
            "CaptureOverlay_SCT_Internal", "",
            WS_POPUP | WS_VISIBLE,
            0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
            NULL, NULL, hInstance, NULL);

        SetLayeredWindowAttributes(g_state.hwndCapture, 0, 120, LWA_ALPHA);

        // 确保截图窗口已经显示在最前面
        ShowWindow(g_state.hwndCapture, SW_SHOW);
        UpdateWindow(g_state.hwndCapture);

        // 强制截图光标
        SetCursor(LoadCursor(NULL, IDC_CROSS));

        // 捕获鼠标
        SetCapture(g_state.hwndCapture);

        MSG msg;
        while (GetMessage(&msg, NULL, 0, 0)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }

        if (g_state.gdiplusInitialized) {
            GdiplusShutdown(g_state.gdiplusToken);
            g_state.gdiplusInitialized = false;
        }

        return 0;
    }

    void ScreenCapture::StartCapture() {
        if (g_state.isSelecting) return;
        SetProcessDPIAware();
        HANDLE hThread = CreateThread(NULL, 0, CaptureThreadFunc, NULL, 0, NULL);
        if (hThread) CloseHandle(hThread);
    }

} // namespace ScreenCaptureTool