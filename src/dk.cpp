#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <commctrl.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <time.h>
#include "DkLauncher.h"   // 对外接口声明（extern "C"）：直接链进 exe 时用
#include "core/IniConfig.h"   // gdxy2.ini（[Launcher] StartMerge）

// C++ 编译：Gdiplus 的类型/扁平 API 都在 Gdiplus 命名空间里（原来按 C 写）
using namespace Gdiplus;
using namespace Gdiplus::DllExports;   // GdipXxx
//GBK编码检测
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "shell32.lib")

#define MEM_PREFIX "MEM:"
// 标签图标的"清空"哨兵：登录页/创建角色页没有主角头像 → 标签前面不显示图
#define ICON_NONE "NONE"
#define MAX_GAMES           8
#define BTN_ADD_ID          1000
#define BTN_MENU_ID         1001
#define TAB_BTN_ID_START    100
#define LAUNCHER_MUTEX      "Global\\Jcxy_SingleInstance"
#define WM_UPDATE_TAB_TITLE (WM_USER + 200)
#define WM_UPDATE_TAB_COLOR (WM_USER + 201)
#define ICON_SIZE           16                                  
#define TITLE_BAR_HEIGHT    32                                  
#define TAB_HEIGHT          22                                  
#define TAB_DRAW_HEIGHT     22                                  
#define TAB_MIN_WIDTH       130                                 
#define TAB_MAX_WIDTH       130                                 
#define ADD_BTN_WIDTH       20                                  
#define TAB_MARGIN          2
#define TAB_FIT_MIN_WIDTH   78                                   
#define TAB_GAME_SPACING    3                                   
#define LEFT_MARGIN         23                                  
#define GAME_WIDTH          800
#define GAME_HEIGHT         600
// 外壳自适应尺寸：窗口 = 游戏真实画面 + 左右各 4px（宽 +8）、
//   上方 标题栏32 + 标签栏22 + 标签与画面间隙3、底部 4px（高 +61)
#define WIN_MARGIN_X        8
#define WIN_MARGIN_Y        (TITLE_BAR_HEIGHT + TAB_HEIGHT + TAB_GAME_SPACING + 4)   // = 61
static int  g_winWidth  = GAME_WIDTH  + WIN_MARGIN_X;
static int  g_winHeight = GAME_HEIGHT + WIN_MARGIN_Y;
static int  g_gameW = GAME_WIDTH;    // 嵌入的游戏画面真实宽（StartJc 时按游戏窗口取）
static int  g_gameH = GAME_HEIGHT;   // 嵌入的游戏画面真实高
#define MAIN_WINDOW_WIDTH   g_winWidth
#define MAIN_WINDOW_HEIGHT  g_winHeight
#define TIMER_FIT_SHELL     1
#define TIMER_TAB_DRAG      2
static void FitShellToGameSize(HWND hGameWnd);      // 前向声明：WndProc / SwitchToTab 先用后定义
static void LayoutGameWindowInShell(HWND hGameWnd);
static void FocusActiveGameWindow(void);
static void FocusGameWindow(HWND hGameWnd);
static void SyncActiveGameSize(void);
//  多标签强制统一：基准分辨率 = 第 1 个标签的游戏窗口客户区尺寸
static BOOL GetBaseGameSize(int* w, int* h);
static void ForceOtherGamesToSize(HWND except, int w, int h);
#define DEFAULT_ICON_NAME   "..\\Data\\logo.ico"
#define PNG_NORMAL          "..\\Data\\zc.png"
#define PNG_HOVER           "..\\Data\\xt.png"
#define PNG_PRESSED         "..\\Data\\dn.png"
#define WM_SWITCH_TO_NEXT_TAB (WM_USER + 202)
#define WM_JC_RESIZE     (WM_USER + 203)
#define WM_ADD_REMOTE_GAME (WM_USER + 204)   // another client asks the existing shell to take its window as a tab   // 非外壳进程请求改分辨率（wParam=游戏窗口，lParam=w/h）
#define BTN_W 17
#define BTN_H 17
#define CHAMFER 2
#define PLUS_HALF_LEN 4
#define PLUS_HALF_THICK 1
#define MENU_BTN_WIDTH      14
#define MENU_BTN_HEIGHT     22

const COLORREF g_btnCol[3][3] = {
    {RGB(157,181,205), RGB(78,99,128),  RGB(117,141,165)},
    {RGB(177,201,225), RGB(108,129,158), RGB(137,161,185)},
    {RGB(137,161,185), RGB(58,79,108),  RGB(97,121,145)}
};

#define COLOR_BG_LIGHT      RGB(110, 144, 179)      
#define COLOR_BG_NORMAL     RGB(152, 172, 196)      
#define COLOR_BG_TABBAR     RGB(110, 144, 179)      
#define COLOR_BG_HOVER      RGB(180, 200, 235)      
#define COLOR_BG_ACTIVE     RGB(255, 255, 255)      
#define COLOR_BG_TITLE      RGB(110, 144, 179)      
#define COLOR_TEXT_NORMAL   RGB(60, 80, 120)        
#define COLOR_TEXT_LINK     RGB(0, 0, 0)            
#define COLOR_TEXT_LINK_HOVER RGB(255, 0, 0)        
#define COLOR_BORDER        RGB(152, 172, 196)      
#define COLOR_BTN_HOVER     RGB(255, 100, 100)      

typedef enum { TAB_NORMAL, TAB_ACTIVE, TAB_HOVER } TabState;

typedef struct {
    DWORD       processId;
    char        title[128];
    char        iconPath[MAX_PATH];
} TabTitleUpdateRequest;

typedef struct {
    DWORD       processId;
    int         colorType;
} TabColorUpdateRequest;

typedef struct {
    BOOL        active;
    HWND        hGameWnd;
    HWND        hTabBtn;
    char        title[128];
    char        iconPath[MAX_PATH];
    HBITMAP     hIconBitmap;
    int         iconWidth;
    int         iconHeight;
    TabState    state;
    int         index;
    DWORD       processId;
    WNDPROC     oldProc;
    BOOL        trackingMouse;
    COLORREF    customColor;
    BOOL        useCustomColor;
    BOOL        closeHover;
    BOOL        closing;        // 正在走“先存档再退出”的关闭流程：定时器别抢着收这个标签
    RECT        closeRect;
    BOOL        detached;      // torn out of the shell, now a top-level window
} GameInstance;

typedef struct {
    BOOL        isLauncherProcess;
    DWORD       launcherProcessId;
    char        gameDir[MAX_PATH];
    BOOL        shouldInject;
    HWND        targetHwnd;
} SharedData;

typedef struct {
    DWORD       processId;
    HWND        hwnd;
} EnumData;

typedef void (__stdcall *Bqhd)(int index, DWORD processId, const char* gameTitle, const char* message);

// 自动登录回调类型
typedef void (__stdcall *AutoLoginCallback)(int index, DWORD processId, const char* gameTitle);


GameInstance    g_games[MAX_GAMES] = {0};
int             g_gameCount = 0;
int             g_activeIndex = -1;
HWND            g_hMainWnd = NULL;
HWND            g_hBtnAdd = NULL;
HWND            g_hBtnMenu = NULL;
HFONT           g_hFontNormal = NULL;
HFONT           g_hFontBold = NULL;
HBRUSH          g_hBrushActive = NULL;
HBRUSH          g_hBrushNormal = NULL;
HBRUSH          g_hBrushHover = NULL;
HBRUSH          g_hBrushTitleBar = NULL;
HBRUSH          g_hBrushTabBar = NULL;
HBRUSH          g_hBrushBg = NULL;
// 作为 DLL 时由 DllMain 赋值；直接链进 exe ʱ DllMain 不会被调用，
// 所以默认取宿主模块句柄（外壳靠它定位 exe 目录、注册窗口类）
HINSTANCE       g_hInstance = (HINSTANCE)GetModuleHandleA(NULL);
static BOOL     g_addBtnHover = FALSE;
static BOOL     g_addBtnPressed = FALSE;
static BOOL     g_menuBtnHover = FALSE;
static BOOL     g_menuBtnPressed = FALSE;
static BOOL     g_minBtnHover = FALSE;
static BOOL     g_closeBtnHover = FALSE;
static BOOL     g_linkHover = FALSE;
static HANDLE   g_hSharedMem = NULL;
static SharedData* g_pSharedData = NULL;
static HANDLE   g_hLauncherMutex = NULL;
static Bqhd g_pCloseCallbackEx = NULL;
static AutoLoginCallback g_pAutoLoginCallback = NULL;
BOOL            g_isRunning = FALSE;
BOOL            g_isLauncher = FALSE;
static char     g_firstGameDir[MAX_PATH] = {0};
static BOOL     g_dragging = FALSE;
static POINT    g_dragStartPoint;
static RECT     g_dragStartRect;
static HBITMAP  g_hTitleIcon = NULL;
static HICON    g_hBigIcon   = NULL;   // 任务栏 / Alt-Tab 大图标（assets\loge.ico）
static HICON    g_hSmallIcon = NULL;   // 标题栏 / 任务栏小图标
static HBITMAP  g_hPngNormal = NULL;
static HBITMAP  g_hPngHover = NULL;
static HBITMAP  g_hPngPressed = NULL;
static BOOL     g_usePngImages = FALSE;
static BOOL     g_tabKeyPressed = FALSE;
static HHOOK    g_hKeyboardHook = NULL;

//  关外壳/关标签：先让游戏进程走自己的正常退出（WM_CLOSE → SDL_QUIT → 收尾里写存档），
//  等不到才强杀。g_closeBusy 挡住“等待期间”消息泵里再次点关闭（重入会把标签下标搞乱）。
static BOOL     g_closeBusy = FALSE;
static BOOL     g_quitPending = FALSE;

// ===== tab drag-out / detach & merge =====
// Drag a tab outside the shell: the embedded game window is reparented back to
// the desktop as a normal top-level window (no dk shell / border of the shell),
// the tab button is removed while the game process keeps running.
// Drop the detached window with its center over the shell (or drag it back) to
// merge it into a tab again.
static int   g_tabDragIndex = -1;          // tab under the mouse button, -1 = none
static BOOL  g_tabDragActive = FALSE;      // left button is held on a tab
static BOOL  g_tabDragDetached = FALSE;    // the tab has already been torn out
static POINT g_tabDragStart = {0, 0};      // cursor screen pos when pressed
static POINT g_tabDragPoint = {0, 0};      // current drag pos (from mouse messages)
static POINT g_tabDragGrab = {0, 0};       // cursor offset inside detached window
static DWORD g_lastMergeGuardTick[MAX_GAMES] = {0};   // no auto merge right after detach
static RECT  g_detachRect[MAX_GAMES];    // window rect at detach: auto merge needs a real move
//  Detach is a deliberate gesture, not a click accident: the cursor has to
//  travel far enough AND leave the tab strip band AND at least one other tab
//  has to stay in the shell (see ShellTabCount / IsPointInTabStrip below).
#define DRAG_DETACH_THRESHOLD   28      // px the cursor must travel before tearing a tab out
#define TAB_STRIP_MARGIN        4       // px slop around the tab strip band


BOOL    IsLauncherRunning(void);
BOOL    CreateLauncherMutex(void);
void    CleanupSharedResources(void);
void    CloseAllGames(void);
BOOL    CreateSharedMemory(void);
static BOOL CALLBACK EnumWindowsCallback(HWND hwnd, LPARAM lParam);
HWND    FindMainWindowByProcess(DWORD processId);
BOOL    GetGameDirectoryFromWindow(HWND hWnd, char* outDir, int maxLen);
BOOL    LaunchGameProcess(const char* gameDir, HWND* outHwnd);
LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
LRESULT CALLBACK TabButtonProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
LRESULT CALLBACK AddButtonProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
LRESULT CALLBACK MenuButtonProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
LRESULT CALLBACK KeyboardHookProc(int nCode, WPARAM wParam, LPARAM lParam);
void    OnAddNewGame(HWND hWnd);
void    OnMenuButtonClick(HWND hWnd);
void    SetTabHoverState(int index, BOOL isHover);
BOOL    CreateGameTab(int index);
BOOL    EmbedGameWindow(int index, HWND hGameWnd);
void    SwitchToTab(int index);
void    CloseGameTab(int index);
void    RemoveGameTab(int index);

static void DkTabLog(const char* tag, int index, HWND hw, const char* extra);
static BOOL RequestRemoteAddGameTab(HWND hGameWnd);
static void DetachGameTab(int index, BOOL atCursor);
static void AttachGameTab(int index);
static BOOL RecreateTabButton(int index);
static void CheckDetachedWindowMerge(void);
static void AutoTestDetachMerge(void);

static BOOL IsProcessAlive(DWORD pid);
static BOOL RequestGameShutdown(HWND hGameWnd, DWORD pid, DWORD waitMs);
static void ReapDeadGameTabs(void);
static int  FindTabIndexByWindow(HWND hGameWnd, int skipIndex);
static int  FindTabIndexByProcess(DWORD processId, int skipIndex);
static void DedupeGameTabs(int keepIndex);
static void FlushPendingQuit(void);
void    JcBatton(HDC hdc, RECT* rect, const char* text, TabState state, HBITMAP hIconBmp, int iconW, int iconH, COLORREF customColor, BOOL useCustomColor, BOOL closeHover);
void    UpdateTabAppearance(int index);
void    RearrangeAllTabs(void);
void    CreateAddButton(void);
void    CreateMenuButton(void);
void    UpdateAddButtonPosition(void);
void    UpdateMenuButtonPosition(void);
static HWND FindLauncherMainWindow(void);
static int UpdateTabInfoByProcessId(DWORD processId, const char* title, const char* iconPath);
static HBITMAP LoadTabIcon(const char* iconPath, int* width, int* height);
static void LoadDefaultIconForTab(int index);
static void SafeDeleteBitmap(int index);
static void LoadTitleIcon(void);
static void DrawTitleBar(HDC hdc);
static int UpdateTabColorByProcessId(DWORD processId, int colorType);
static COLORREF GetColorByType(int colorType);
static HBITMAP LoadPngImage(const char* filePath);
static void LoadAddButtonImages(void);
static void DrawAddButton(HDC hdc, RECT* rect);
static void CleanupAddButtonImages(void);
static void DrawGradient(HDC hdc, RECT* rect, COLORREF topColor, COLORREF bottomColor);
void    DrawOctagon(HDC hdc, int x, int y, int w, int h, int c, COLORREF fill, COLORREF border);
void    DrawChamferAddButton(HDC hdc, RECT* rect, int state);
void    DrawChamferMenuButton(HDC hdc, RECT* rect, int state);

__declspec(dllexport) int     StartJc(const char* gameDir, HWND hGameWnd);
__declspec(dllexport) int     SetName(const char* title, const char* iconPath);
__declspec(dllexport) void    Sethd(Bqhd callback);
__declspec(dllexport) void SetAutoLoginCallback(AutoLoginCallback callback);
__declspec(dllexport) int     Setbq(int colorType);

LRESULT CALLBACK KeyboardHookProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode >= 0) {
        if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) {
            KBDLLHOOKSTRUCT* pKbd = (KBDLLHOOKSTRUCT*)lParam;
            
            if (pKbd->vkCode == VK_TAB) {
                if (g_hMainWnd && IsWindow(g_hMainWnd) && IsWindowVisible(g_hMainWnd)) {
                    HWND hForeground = GetForegroundWindow();
                    HWND hFocus = GetFocus();
                    HWND hActive = GetActiveWindow();
                    
                    BOOL isOurWindow = FALSE;
                    
                    if (hForeground == g_hMainWnd) {
                        isOurWindow = TRUE;
                    } else if (hForeground && IsChild(g_hMainWnd, hForeground)) {
                        isOurWindow = TRUE;
                    } else if (hFocus && (hFocus == g_hMainWnd || IsChild(g_hMainWnd, hFocus))) {
                        isOurWindow = TRUE;
                    } else if (hActive && (hActive == g_hMainWnd || IsChild(g_hMainWnd, hActive))) {
                        isOurWindow = TRUE;
                    }
                    
                    if (!isOurWindow && hForeground == NULL) {
                        POINT pt;
                        GetCursorPos(&pt);
                        RECT rcWnd;
                        GetWindowRect(g_hMainWnd, &rcWnd);
                        if (PtInRect(&rcWnd, pt)) {
                            isOurWindow = TRUE;
                        }
                    }
                    
                    if (isOurWindow) {
                        BOOL bShift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                        PostMessage(g_hMainWnd, WM_SWITCH_TO_NEXT_TAB, bShift ? 1 : 0, 0);
                        return 1;
                    }
                }
            }
        }
    }
    
    return CallNextHookEx(g_hKeyboardHook, nCode, wParam, lParam);
}

static HBITMAP CreateBitmapFromPixels(const BYTE* pixelData, int width, int height) {
    BITMAPINFO bmi = {0};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    
    HDC hdc = GetDC(NULL);
    void* pBits = NULL;
    HBITMAP hBitmap = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &pBits, NULL, 0);
    
    if (hBitmap && pBits) {
        memcpy(pBits, pixelData, width * height * 4);
    }
    
    ReleaseDC(NULL, hdc);
    return hBitmap;
}

static int UpdateTabIconFromMemory(int index, const BYTE* pixelData, int width, int height) {
    if (index < 0 || index >= MAX_GAMES || !g_games[index].active) return 0;
    SafeDeleteBitmap(index);
    g_games[index].hIconBitmap = CreateBitmapFromPixels(pixelData, width, height);
    if (g_games[index].hIconBitmap) {
        g_games[index].iconWidth = width;
        g_games[index].iconHeight = height;
        g_games[index].iconPath[0] = '\0';
        
        if (g_games[index].hTabBtn && IsWindow(g_games[index].hTabBtn)) {
            InvalidateRect(g_games[index].hTabBtn, NULL, TRUE);
        }
        return 1;
    }
    return 0;
}

void DrawOctagon(HDC hdc, int x, int y, int w, int h, int c, COLORREF fill, COLORREF border) {
    POINT pts[8];
    int r = x + w - 1, b = y + h - 1;

    pts[0] = (POINT){x + c, y};
    pts[1] = (POINT){r - c, y};
    pts[2] = (POINT){r, y + c};
    pts[3] = (POINT){r, b - c};
    pts[4] = (POINT){r - c, b};
    pts[5] = (POINT){x + c, b};
    pts[6] = (POINT){x, b - c};
    pts[7] = (POINT){x, y + c};

    int oldMode = SetPolyFillMode(hdc, WINDING);
    
    HBRUSH fillBr = CreateSolidBrush(fill);
    HBRUSH oldBrush = (HBRUSH)SelectObject(hdc, fillBr);
    Polygon(hdc, pts, 8);
    SelectObject(hdc, oldBrush);
    DeleteObject(fillBr);

    HPEN borderPen = CreatePen(PS_SOLID, 1, border);
    HPEN oldPen = (HPEN)SelectObject(hdc, borderPen);
    
    POINT borderPts[9];
    for (int i = 0; i < 8; i++) borderPts[i] = pts[i];
    borderPts[8] = pts[0];
    
    Polyline(hdc, borderPts, 9);
    
    SelectObject(hdc, oldPen);
    DeleteObject(borderPen);

    SetPolyFillMode(hdc, oldMode);
}

void DrawChamferAddButton(HDC hdc, RECT* rect, int state) {
    int btnX = rect->left + ((rect->right - rect->left) - BTN_W) / 2;
    int btnY = rect->top + ((rect->bottom - rect->top) - BTN_H) / 2;
    
    const COLORREF *c = g_btnCol[state];
    
    DrawOctagon(hdc, btnX, btnY, BTN_W, BTN_H, CHAMFER, c[0], c[2]);

    int cx = btnX + (BTN_W - 1) / 2;
    int cy = btnY + (BTN_H - 1) / 2;

    int maxSafe = (BTN_W < BTN_H ? BTN_W : BTN_H) / 2 - CHAMFER - 1;
    int halfLen = PLUS_HALF_LEN;
    int halfThick = PLUS_HALF_THICK;
    if (halfLen > maxSafe) halfLen = maxSafe;
    if (halfThick > maxSafe) halfThick = maxSafe;

    RECT hRect = {
        cx - halfLen, 
        cy - halfThick, 
        cx + halfLen + 1,
        cy + halfThick + 1
    };

    HBRUSH plusBr = CreateSolidBrush(c[1]);
    FillRect(hdc, &hRect, plusBr);

    RECT vRect = {
        cx - halfThick, 
        cy - halfLen, 
        cx + halfThick + 1, 
        cy + halfLen + 1
    };

    FillRect(hdc, &vRect, plusBr);
    DeleteObject(plusBr);
}

void DrawChamferMenuButton(HDC hdc, RECT* rect, int state) {
    int availableW = rect->right - rect->left;
    int availableH = rect->bottom - rect->top;
    
    int btnSize = (availableW < availableH) ? availableW : availableH;
    if (btnSize > 28) btnSize = 28;
    if (btnSize < 14) btnSize = 14;
    
    int btnW = btnSize;
    int btnH = btnSize;
    
    int btnX = rect->left + (availableW - btnW) / 2;
    int btnY = rect->top + (availableH - btnH) / 2;
    
    const COLORREF *c = g_btnCol[state];
    
    int chamfer = (btnW * 2) / 17;
    if (chamfer < 2) chamfer = 2;
    
    DrawOctagon(hdc, btnX, btnY, btnW, btnH, chamfer, c[0], c[2]);

    int cx = btnX + btnW / 2;
    int cy = btnY + btnH / 2;

    int safeArea = btnW - 2 * chamfer;
    int triSize = (safeArea * 4) / 17;
    int triHeight = (safeArea * 3) / 17;
    
    if (triSize < 2) triSize = 2;
    if (triHeight < 2) triHeight = 2;
    
    POINT triangle[3];
    triangle[0].x = cx - triSize;
    triangle[0].y = cy - triHeight;
    triangle[1].x = cx + triSize;
    triangle[1].y = cy - triHeight;
    triangle[2].x = cx;
    triangle[2].y = cy + triHeight - 1;

    HBRUSH triBrush = CreateSolidBrush(c[1]);
    HPEN triPen = CreatePen(PS_SOLID, 1, c[1]);
    HBRUSH oldBrush = (HBRUSH)SelectObject(hdc, triBrush);
    HPEN oldPen = (HPEN)SelectObject(hdc, triPen);
    
    Polygon(hdc, triangle, 3);
    
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(triBrush);
    DeleteObject(triPen);
}

BOOL IsLauncherRunning(void) {
    HANDLE h = OpenMutex(SYNCHRONIZE, FALSE, LAUNCHER_MUTEX);
    if (h) { CloseHandle(h); return TRUE; }
    return FALSE;
}

BOOL CreateLauncherMutex(void) {
    g_hLauncherMutex = CreateMutex(NULL, TRUE, LAUNCHER_MUTEX);
    return (g_hLauncherMutex && GetLastError() != ERROR_ALREADY_EXISTS);
}

void CleanupSharedResources(void) {
    if (g_pSharedData) { UnmapViewOfFile(g_pSharedData); g_pSharedData = NULL; }
    if (g_hSharedMem) { CloseHandle(g_hSharedMem); g_hSharedMem = NULL; }
}

// ==================== 关游戏进程：先存档，再退出 ====================
//  老实现一律 TerminateProcess，游戏进程是被直接杀掉的：
//    · RunGame 主循环之后的收尾根本来不及跑 → SaveRoleData(地图/x/y)、
//      SecretVault::FlushNow、ArchiveGuard::FlushNow 全被跳过 = 退出不存档；
//    · 撞上 SQLite 写事务时还可能把库写坏。
//  正确做法是模拟“点窗口右上角的关闭按钮”：PostMessage(WM_CLOSE) → SDL 抛 SDL_QUIT →
//  RunGame 把 running 置 false → 收尾里写存档 + 重签 → main 返回，进程自己退出。
//  等待期间必须把消息泵起来：游戏退出时 SDL_DestroyWindow 会给父窗口(外壳)发
//  WM_PARENTNOTIFY，那是同步消息，外壳线程干等就会跟它互相卡死。
#define GAME_EXIT_TIMEOUT_MS   5000   // 单个游戏进程自己收尾的上限
#define CLOSE_ALL_BUDGET_MS    8000   // “关外壳”时全部标签的总预算，防止某个进程卡住拖死外壳

static BOOL IsProcessAlive(DWORD pid)
{
    if (!pid) return FALSE;
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!h) return FALSE;
    BOOL alive = (WaitForSingleObject(h, 0) == WAIT_TIMEOUT);
    CloseHandle(h);
    return alive;
}

//  关一个“别的”游戏进程。返回 TRUE = 它自己退的（存档已落盘）；FALSE = 等超时被强杀。
//  绝不能拿本进程自己的 pid 进来：宿主得由它自己的 SDL 循环走完收尾再退出。
static BOOL RequestGameShutdown(HWND hGameWnd, DWORD pid, DWORD waitMs)
{
    if (!pid) return TRUE;
    HANDLE hProcess = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!hProcess) return TRUE;                    // 进程已经没了

    BOOL graceful = FALSE;
    if (hGameWnd && IsWindow(hGameWnd)) {
        PostMessage(hGameWnd, WM_CLOSE, 0, 0);     // 走游戏自己的正常退出流程
        DWORD start = GetTickCount();
        DWORD left = waitMs;
        while (left > 0) {
            DWORD w = MsgWaitForMultipleObjects(1, &hProcess, FALSE,
                                                (left > 100 ? 100 : left), QS_ALLINPUT);
            if (w == WAIT_OBJECT_0) { graceful = TRUE; break; }   // 进程退出 = 存档已落盘
            if (w == WAIT_OBJECT_0 + 1) {                          // 外壳自己的消息：照常分发
                MSG msg;
                while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
                    if (msg.message == WM_QUIT) continue;          // 交回外层主循环处理，别在这儿吞掉
                    TranslateMessage(&msg);
                    DispatchMessage(&msg);
                }
            }
            DWORD used = GetTickCount() - start;
            left = (used >= waitMs) ? 0 : (waitMs - used);
        }
    }

    if (!graceful) {                               // 兜底：游戏卡死 / 窗口已经没了
        TerminateProcess(hProcess, 0);
        WaitForSingleObject(hProcess, 300);
    }
    CloseHandle(hProcess);
    return graceful;
}

void SafeDeleteBitmap(int index) {
    if (index < 0 || index >= MAX_GAMES) return;
    GameInstance* g = &g_games[index];
    if (g->hIconBitmap) {
        DeleteObject(g->hIconBitmap);
        g->hIconBitmap = NULL;
    }
    g->iconWidth = 0;
    g->iconHeight = 0;
}

void CloseAllGames(void)
{
    if (g_closeBusy) { g_quitPending = TRUE; return; }      // 已经在走关闭流程，收尾后再补一次
    g_closeBusy = TRUE;

    //  外壳窗口是“第一个调 StartJc 的游戏进程”在自己主线程里建的（见 DkLauncher.h），
    //  所以宿主进程 = 第 1 个标签的进程。关外壳的顺序必须是：
    //    1) 先把别的标签的游戏进程一个个请出去 —— 它们各有独立线程/SDL 循环，能自己跑完存档；
    //    2) 最后给宿主自己的游戏窗口发 WM_CLOSE，发完立刻返回，让宿主 RunGame 下一轮
    //       SDL_PollEvent 收到 SDL_QUIT，自己走“收尾写存档 → main 返回”的路径。
    //       这里绝对不能等：本线程就是宿主自己的 SDL 线程，干等自己退出只会超时被杀。
    ShowWindow(g_hMainWnd, SW_HIDE);                        // 外壳先收起来，别让用户对着空窗口等
    const DWORD hostPid = GetCurrentProcessId();
    const DWORD start = GetTickCount();

    for (int i = g_gameCount - 1; i >= 0; i--) {
        if (!g_games[i].active) continue;
        if (g_games[i].detached) continue;     // torn-out windows live on their own
        const DWORD pid = g_games[i].processId;
        if (!pid || pid == hostPid) continue;               // 宿主留到最后自己走
        DWORD used = GetTickCount() - start;
        DWORD left = (used >= CLOSE_ALL_BUDGET_MS) ? 1000 : (CLOSE_ALL_BUDGET_MS - used);
        if (left > GAME_EXIT_TIMEOUT_MS) left = GAME_EXIT_TIMEOUT_MS;
        g_games[i].closing = TRUE;
        RequestGameShutdown(g_games[i].hGameWnd, pid, left);
        g_games[i].closing = FALSE;
    }

    BOOL hostFound = FALSE;
    for (int i = 0; i < g_gameCount; i++) {
        if (!g_games[i].active || g_games[i].processId != hostPid) continue;
        hostFound = TRUE;
        if (g_games[i].hGameWnd && IsWindow(g_games[i].hGameWnd))
            PostMessage(g_games[i].hGameWnd, WM_CLOSE, 0, 0);   // 宿主自己退：它的 RunGame 会落存档
        break;
    }
    //  宿主的游戏早就被关掉了（第 1 个标签被后面的进程顶替）：外壳里没有自己的
    //  游戏窗口了，直接关外壳，让 JcRunShellLoop 收尾退出进程。
    if (!hostFound)
        DestroyWindow(g_hMainWnd);

    if (g_hKeyboardHook) { UnhookWindowsHookEx(g_hKeyboardHook); g_hKeyboardHook = NULL; }
    g_closeBusy = FALSE;
    FlushPendingQuit();
}
BOOL CreateSharedMemory(void) {
    char sharedName[256];
    snprintf(sharedName, sizeof(sharedName), "Local\\Jcxy_Shared_%lu", GetCurrentProcessId());
    g_hSharedMem = CreateFileMapping(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(SharedData), sharedName);
    if (!g_hSharedMem) return FALSE;
    g_pSharedData = (SharedData*)MapViewOfFile(g_hSharedMem, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedData));
    if (!g_pSharedData) { CloseHandle(g_hSharedMem); g_hSharedMem = NULL; return FALSE; }
    ZeroMemory(g_pSharedData, sizeof(SharedData));
    g_pSharedData->launcherProcessId = GetCurrentProcessId();
    g_pSharedData->isLauncherProcess = TRUE;
    return TRUE;
}

static BOOL CALLBACK EnumWindowsCallback(HWND hwnd, LPARAM lParam) {
    EnumData* data = (EnumData*)lParam;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == data->processId && GetParent(hwnd) == NULL) {   // 不要求可见：窗口隐藏创建，嵌好后由外壳显示
        //  本工程是 SDL2 客户端：只认 SDL 建出来的窗口（类名 SDL_app）。
        //  否则子进程的控制台窗口（ConsoleWindowClass）也会被当成"游戏窗口"嵌进标签。
        char cls[64] = {0};
        GetClassNameA(hwnd, cls, sizeof(cls) - 1);
        if (_stricmp(cls, "SDL_app") != 0) return TRUE;
        RECT rc;
        GetWindowRect(hwnd, &rc);
        if ((rc.right - rc.left) > 200 && (rc.bottom - rc.top) > 200) {
            data->hwnd = hwnd;
            return FALSE;
        }
    }
    return TRUE;
}

HWND FindMainWindowByProcess(DWORD processId) {
    EnumData data = {processId, NULL};
    EnumWindows(EnumWindowsCallback, (LPARAM)&data);
    return data.hwnd;
}

BOOL GetGameDirectoryFromWindow(HWND hWnd, char* outDir, int maxLen) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hWnd, &pid);
    HANDLE hProcess = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!hProcess) return FALSE;
    char exePath[MAX_PATH] = {0};
    DWORD size = MAX_PATH;
    BOOL result = FALSE;
    if (QueryFullProcessImageName(hProcess, 0, exePath, &size)) {
        char* lastSlash = strrchr(exePath, '\\');
        if (lastSlash) {
            *lastSlash = '\0';
            strncpy(outDir, exePath, maxLen - 1);
            outDir[maxLen - 1] = '\0';
            result = TRUE;
        }
    }
    CloseHandle(hProcess);
    return result;
}

BOOL LaunchGameProcess(const char* gameDir, HWND* outHwnd) {
    char exePath[MAX_PATH] = {0};
    char finalGameDir[MAX_PATH] = {0};
    
    if (g_gameCount > 0 && g_games[0].hGameWnd) {
        GetGameDirectoryFromWindow(g_games[0].hGameWnd, finalGameDir, MAX_PATH);
    }
    if (strlen(finalGameDir) == 0 && gameDir) {
        strncpy(finalGameDir, gameDir, MAX_PATH - 1);
    }
    
    // 改死：只拉本工程的 was_test.exe（不再扫 g2d.exe / game.exe / 目录里任意 exe）
    snprintf(exePath, sizeof(exePath), "%s\\was_test.exe", finalGameDir);
    
    if (GetFileAttributes(exePath) == INVALID_FILE_ATTRIBUTES) return FALSE;
    
    STARTUPINFO si = {0};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    // 用 SW_HIDE 拉起：新进程的游戏窗口一出生就是隐藏的（配合 main.cpp 的
    // SDL_WINDOW_HIDDEN），不会先在桌面上闪一个窗口再被塞进标签页。
    // FindMainWindowByProcess 已经不要求 IsWindowVisible，隐藏窗口照样能认出来。
    si.wShowWindow = SW_HIDE;
    
    PROCESS_INFORMATION pi = {0};
    
    //  用 CREATE_NO_WINDOW 而不是 CREATE_NEW_CONSOLE：控制台窗口会跟 SDL 窗口抢
    //  "主窗口"名额（EnumWindows 先枚举到黑框，标签里就嵌了个控制台）。
    // 每个标签用自己的角色：标签1 → 存档第 1 个角色，标签2 → 第 2 个……
//   游戏侧按 --role=N 取；存档里不够 N 个角色就自己走登录/创建角色页。
const int roleOrdinal = g_gameCount + 1;
char cmdLine[MAX_PATH + 64] = {0};
//  --tab：标记"这个进程是外壳自己拉起来的"，启动时允许并成标签页。
//  用户自己双击开的客户端没有这个标记，保持独立窗口，不会被强行吞进外壳。
snprintf(cmdLine, sizeof(cmdLine), "\"%s\" --role=%d --tab", exePath, roleOrdinal);

if (!CreateProcess(NULL, cmdLine, NULL, NULL, FALSE,
                   CREATE_NO_WINDOW | NORMAL_PRIORITY_CLASS,
                   NULL, finalGameDir, &si, &pi)) return FALSE;
    
    HWND hGameWnd = NULL;
    for (int i = 0; i < 150 && !hGameWnd; i++) {
        Sleep(100);
        hGameWnd = FindMainWindowByProcess(pi.dwProcessId);
        DWORD exitCode;
        if (GetExitCodeProcess(pi.hProcess, &exitCode) && exitCode != STILL_ACTIVE) break;
    }
    
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    
    if (!hGameWnd || !IsWindow(hGameWnd)) return FALSE;
    
    ShowWindow(hGameWnd, SW_HIDE);
    
    *outHwnd = hGameWnd;
    return TRUE;
}

static HBITMAP LoadTabIcon(const char* iconPath, int* width, int* height) {
    if (!iconPath || !iconPath[0]) return NULL;
    
    GpImage* image = NULL;
    GpBitmap* bitmap = NULL;
    GpGraphics* graphics = NULL;
    HBITMAP hBitmap = NULL;
    // C++：goto cleanup 不能跨过带初始化的局部变量，后面的变量全部提前声明
    UINT origW = 0, origH = 0;
    int newW = 0, newH = 0, offsetX = 0, offsetY = 0;
    
    wchar_t wPath[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, iconPath, -1, wPath, MAX_PATH);
    
    if (GdipLoadImageFromFile(wPath, &image) != Ok || !image) goto cleanup;
    
    GdipGetImageWidth(image, &origW);
    GdipGetImageHeight(image, &origH);
    
    if (GdipCreateBitmapFromScan0(ICON_SIZE, ICON_SIZE, 0, PixelFormat32bppARGB, NULL, &bitmap) != Ok || !bitmap)
        goto cleanup;
    
    if (GdipGetImageGraphicsContext(bitmap, &graphics) != Ok || !graphics) goto cleanup;
    
    GdipSetInterpolationMode(graphics, InterpolationModeHighQualityBicubic);
    GdipSetSmoothingMode(graphics, SmoothingModeAntiAlias);
    
    newW = origW > origH ? ICON_SIZE : (int)((float)origW * ICON_SIZE / origH);
    newH = origW > origH ? (int)((float)origH * ICON_SIZE / origW) : ICON_SIZE;
    offsetX = (ICON_SIZE - newW) / 2;
    offsetY = (ICON_SIZE - newH) / 2;
    
    GdipDrawImageRectRectI(graphics, image, offsetX, offsetY, newW, newH, 0, 0, (INT)origW, (INT)origH,
                           UnitPixel, NULL, NULL, NULL);
    GdipCreateHBITMAPFromBitmap(bitmap, &hBitmap, 0);
    
cleanup:
    if (graphics) GdipDeleteGraphics(graphics);
    if (bitmap) GdipDisposeImage((GpImage*)bitmap);
    if (image) GdipDisposeImage(image);
    
    if (hBitmap) {
        if (width) *width = ICON_SIZE;
        if (height) *height = ICON_SIZE;
    }
    return hBitmap;
}

static const char* g_iconCandidates[] = { "assets\\loge.ico", "assets\\logo.ico", "..\\Data\\logo.ico", NULL };

// 依次尝试 exe 同目录下的候选图标（项目目录 assets\loge.ico 优先），返回 1 = 找到。
// out 写出的永远是路径（找不到时写老路径 ..\Data\logo.ico），调用方自己判文件在不在。
static int FindDefaultIconPath(char* out, int cap) {
    char modulePath[MAX_PATH];
    GetModuleFileName(g_hInstance, modulePath, MAX_PATH);
    char* lastSlash = strrchr(modulePath, '\\');
    if (lastSlash) *(lastSlash + 1) = '\0'; else strcpy(modulePath, ".\\");
    for (int i = 0; g_iconCandidates[i]; i++) {
        snprintf(out, cap, "%s%s", modulePath, g_iconCandidates[i]);
        if (GetFileAttributes(out) != INVALID_FILE_ATTRIBUTES) return 1;
    }
    snprintf(out, cap, "%s%s", modulePath, DEFAULT_ICON_NAME);
    return 0;
}

static void LoadDefaultIconForTab(int index) {
    if (index < 0 || index >= MAX_GAMES) return;
    char defaultPath[MAX_PATH];
    FindDefaultIconPath(defaultPath, MAX_PATH);
    if (GetFileAttributes(defaultPath) != INVALID_FILE_ATTRIBUTES) {
        strncpy(g_games[index].iconPath, defaultPath, sizeof(g_games[index].iconPath) - 1);
        g_games[index].hIconBitmap = LoadTabIcon(defaultPath, &g_games[index].iconWidth, &g_games[index].iconHeight);
    }
}

static void LoadTitleIcon(void) {
    // 标题栏左上角那个小图标：优先项目目录 assets\loge.ico（老路径 ..\Data\logo.ico 兜底）
    char iconPath[MAX_PATH];
    FindDefaultIconPath(iconPath, MAX_PATH);
    if (GetFileAttributes(iconPath) != INVALID_FILE_ATTRIBUTES) {
        g_hTitleIcon = LoadTabIcon(iconPath, NULL, NULL);
    }
}

//标题区域显示
// 任务栏 / Alt-Tab / 窗口管理器图标：和标题栏左上角用同一个 ico（assets\loge.ico）
static void ApplyLauncherWindowIcon(void) {
    if (!g_hMainWnd || !IsWindow(g_hMainWnd)) return;
    char iconPath[MAX_PATH];
    FindDefaultIconPath(iconPath, MAX_PATH);
    bool hasFile = (GetFileAttributes(iconPath) != INVALID_FILE_ATTRIBUTES);
    HINSTANCE hInst = GetModuleHandle(NULL);
    if (!g_hBigIcon) {
        if (hasFile)
            g_hBigIcon = (HICON)LoadImageA(NULL, iconPath, IMAGE_ICON, 32, 32, LR_LOADFROMFILE);
        if (!g_hBigIcon)
            g_hBigIcon = (HICON)LoadImageA(hInst, MAKEINTRESOURCEA(1), IMAGE_ICON, 32, 32, 0);
        if (!g_hBigIcon)
            g_hBigIcon = (HICON)LoadImageA(hInst, MAKEINTRESOURCEA(1), IMAGE_ICON, 0, 0, 0);
    }
    if (!g_hSmallIcon) {
        if (hasFile)
            g_hSmallIcon = (HICON)LoadImageA(NULL, iconPath, IMAGE_ICON, 16, 16, LR_LOADFROMFILE);
        if (!g_hSmallIcon)
            g_hSmallIcon = (HICON)LoadImageA(hInst, MAKEINTRESOURCEA(1), IMAGE_ICON, 16, 16, 0);
        if (!g_hSmallIcon)
            g_hSmallIcon = (HICON)LoadImageA(hInst, MAKEINTRESOURCEA(1), IMAGE_ICON, 0, 0, 0);
    }
    if (g_hBigIcon)   SendMessage(g_hMainWnd, WM_SETICON, ICON_BIG,   (LPARAM)g_hBigIcon);
    if (g_hSmallIcon) SendMessage(g_hMainWnd, WM_SETICON, ICON_SMALL, (LPARAM)g_hSmallIcon);
}
//  在外壳里改游戏窗口客户区尺寸（ALT+S 系统窗的分辨率单选按钮走这里）。
//  背景：多开外壳把游戏窗口 SetParent 成 WS_CHILD 子窗口后，
//  SDL_SetWindowSize 改不动这个 HWND（实测窗口尺寸不变，SDL 只更新了自己的
//  window->w/h 并抛 SIZE_CHANGED，画面按新尺寸排版却仍画在旧窗口里，
//  看起来就是"改分辨率没反应 / 窗口大小固定"）。
//  这里由外壳把「外壳尺寸 + 子窗口尺寸」一起改，子窗口收到 WM_SIZE 后
//  SDL/main 会重排 UI 并抛 SDL_WINDOWEVENT_SIZE_CHANGED。
//  返回 1 = 已由外壳处理；0 = 没在跑外壳（单开模式），调用方继续走 SDL_SetWindowSize。
//  本进程自己的游戏窗口（外壳的子窗口）：走 GetWindow 链而不是 EnumChildWindows，
//  免得为了一个回调再写一堆静态状态；每个游戏进程只有一个 SDL 窗口。
static HWND FindOwnGameWindowInShell(HWND hShell) {
    DWORD pid = GetCurrentProcessId();
    HWND h = GetWindow(hShell, GW_CHILD);
    while (h) {
        DWORD wpid = 0;
        GetWindowThreadProcessId(h, &wpid);
        if (wpid == pid) return h;
        h = GetWindow(h, GW_HWNDNEXT);
    }
    return NULL;
}

//  真正应用一次尺寸变更：外壳尺寸 → 子窗口摆位 → 其它标签一起改成同尺寸。
static void ApplyGameResize(HWND target, int w, int h) {
    if (!g_hMainWnd || !IsWindow(g_hMainWnd)) return;
    if (w < 200 || h < 120) return;
    g_gameW = w;
    g_gameH = h;
    g_winWidth  = w + WIN_MARGIN_X;
    g_winHeight = h + WIN_MARGIN_Y;
    RECT rcShell;
    GetWindowRect(g_hMainWnd, &rcShell);
    int left = rcShell.left;
    int top  = rcShell.top;
    RECT rcWork;
    if (SystemParametersInfo(SPI_GETWORKAREA, 0, &rcWork, 0)) {
        if (left + g_winWidth  > rcWork.right)  left = rcWork.right - g_winWidth;
        if (top  + g_winHeight > rcWork.bottom) top  = rcWork.bottom - g_winHeight;
        if (left < rcWork.left) left = rcWork.left;
        if (top  < rcWork.top)  top  = rcWork.top;
    }
    SetWindowPos(g_hMainWnd, NULL, left, top, g_winWidth, g_winHeight,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    LayoutGameWindowInShell(target);
    ForceOtherGamesToSize(target, w, h);   // 基准标签改了 → 其它标签窗口全部跟到同尺寸
    InvalidateRect(g_hMainWnd, NULL, TRUE);
    UpdateWindow(g_hMainWnd);
}

//  外壳进程内用（启动初始化时调用）：按本进程的游戏窗口改尺寸，其它标签一起跟随。
__declspec(dllexport) int JcResizeGameWindow(int w, int h) {
    if (w < 200 || h < 120) return 0;
    if (!g_isRunning || !g_hMainWnd || !IsWindow(g_hMainWnd)) return 0;
    DWORD pid = GetCurrentProcessId();
    for (int i = 0; i < g_gameCount; i++) {
        if (!g_games[i].active || !g_games[i].hGameWnd) continue;
        if (!IsWindow(g_games[i].hGameWnd)) continue;
        if (GetParent(g_games[i].hGameWnd) != g_hMainWnd) continue;
        DWORD gamePid = 0;
        GetWindowThreadProcessId(g_games[i].hGameWnd, &gamePid);
        if (gamePid != pid) continue;
        ApplyGameResize(g_games[i].hGameWnd, w, h);
        return 1;
    }
    return 0;
}

//  任意标签进程用：gameWnd 是本进程自己的游戏窗口（SDL 那边通过
//  SDL_GetWindowWMInfo 拿到的 HWND）。嵌入外壳后它的父窗口就是外壳，
//  所以跨进程也能直接找到外壳；本进程就是外壳时直接处理，否则把请求
//  SendMessage 给外壳进程统一处理（外壳会把自己的尺寸和其它标签一起改掉）。
__declspec(dllexport) int JcResizeGameWindowEx(HWND gameWnd, int w, int h) {
    if (w < 200 || h < 120) return 0;
    if (!gameWnd || !IsWindow(gameWnd)) return 0;
    HWND hShell = NULL;
    if (g_isRunning && g_hMainWnd && IsWindow(g_hMainWnd)) hShell = g_hMainWnd;
    else                                                        hShell = GetParent(gameWnd);
    if (!hShell || !IsWindow(hShell)) return 0;
    DWORD shellPid = 0;
    GetWindowThreadProcessId(hShell, &shellPid);
    if (shellPid == GetCurrentProcessId()) {
        ApplyGameResize(gameWnd, w, h);
        return 1;
    }
    LRESULT r = SendMessage(hShell, WM_JC_RESIZE, (WPARAM)gameWnd, (LPARAM)MAKELONG(w, h));
    return (int)r;
}

//  取基准分辨率（第 1 个标签的游戏窗口客户区），供 SystemWindow 把单选按钮
//  退回基准那一档：多标签下非第 1 个标签的改分辨率请求会被 JcResizeGameWindow 拒绝。
__declspec(dllexport) int JcGetBaseGameSize(int* w, int* h) {
    if (!w || !h) return 0;
    if (!g_isRunning || !g_hMainWnd || !IsWindow(g_hMainWnd)) return 0;
    return GetBaseGameSize(w, h) ? 1 : 0;
}

//  是否已经有别的进程建好了多开外壳。
//  第 2 个及以后的游戏进程靠它判断「我的窗口会被嵌进外壳，先别自己显示」。
static BOOL CALLBACK FindJcxyWndCallback(HWND hwnd, LPARAM lParam) {
    char cls[64] = {0};
    GetClassNameA(hwnd, cls, sizeof(cls) - 1);
    if (_stricmp(cls, "Jcxy") == 0) { *(HWND*)lParam = hwnd; return FALSE; }
    return TRUE;
}
__declspec(dllexport) int JcLauncherAlive(void) {
    HWND found = NULL;
    EnumWindows(FindJcxyWndCallback, (LPARAM)&found);
    return found ? 1 : 0;
}

// Ask the already running shell to embed this client's window as a tab.
// Returns TRUE when the shell accepted it (window then belongs to the shell).
static BOOL RequestRemoteAddGameTab(HWND hGameWnd)
{
    if (!hGameWnd || !IsWindow(hGameWnd)) return FALSE;
    HWND hShell = FindLauncherMainWindow();          // visible one first
    if (!hShell) {
        HWND found = NULL;
        EnumWindows(FindJcxyWndCallback, (LPARAM)&found);
        hShell = found;
    }
    if (!hShell || !IsWindow(hShell)) return FALSE;

    HWND payload = hGameWnd;
    COPYDATASTRUCT cds;
    ZeroMemory(&cds, sizeof(cds));
    cds.dwData = WM_ADD_REMOTE_GAME;
    cds.cbData = sizeof(HWND);
    cds.lpData = &payload;

    DWORD_PTR ret = 0;
    LRESULT ok = SendMessageTimeout(hShell, WM_COPYDATA, (WPARAM)GetCurrentProcessId(),
                                    (LPARAM)&cds, SMTO_ABORTIFHUNG, 5000, &ret);
    return (ok && ret != 0) ? TRUE : FALSE;
}

//  首帧就绪后把外壳（连同里面的游戏窗口）显示出来。
//  外壳和游戏窗口都是隐藏创建的，这里一显示就是完整画面，不会先露一块蓝底。
//  只有「本进程就是外壳」时才返回 1；其它标签进程返回 0（由外壳负责显示它们）。
__declspec(dllexport) int JcRevealLauncher(void) {
    if (!g_isRunning || !g_hMainWnd || !IsWindow(g_hMainWnd)) return 0;
    if (!IsWindowVisible(g_hMainWnd)) {
        UpdateWindow(g_hMainWnd);   // 隐藏状态下先画一遍，显示出来就是成品
        ShowWindow(g_hMainWnd, SW_SHOW);
        UpdateWindow(g_hMainWnd);
        if (g_activeIndex >= 0 && g_activeIndex < g_gameCount &&
            g_games[g_activeIndex].hGameWnd && IsWindow(g_games[g_activeIndex].hGameWnd))
            UpdateWindow(g_games[g_activeIndex].hGameWnd);
        SetForegroundWindow(g_hMainWnd);
        SetActiveWindow(g_hMainWnd);
    }
    return 1;
}

static void DrawTitleBar(HDC hdc) {
    RECT rcTitle = {0, 0, MAIN_WINDOW_WIDTH, TITLE_BAR_HEIGHT};
    FillRect(hdc, &rcTitle, g_hBrushTitleBar);
    
    int iconX = 8;
    int iconY = (TITLE_BAR_HEIGHT - ICON_SIZE) / 2;
    if (g_hTitleIcon) {
        HDC hdcMem = CreateCompatibleDC(hdc);
        HBITMAP hOldBmp = (HBITMAP)SelectObject(hdcMem, g_hTitleIcon);
        BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        AlphaBlend(hdc, iconX, iconY, ICON_SIZE, ICON_SIZE, hdcMem, 0, 0, ICON_SIZE, ICON_SIZE, bf);
        SelectObject(hdcMem, hOldBmp);
        DeleteDC(hdcMem);
    }
    
    SetTextColor(hdc, COLOR_TEXT_NORMAL);
    SetBkMode(hdc, TRANSPARENT);

    char displayTitle[256] = "大话西游2经典版 ＄Revision:2026519 - 绝城 - ";
    if (g_activeIndex >= 0 && g_activeIndex < g_gameCount && g_games[g_activeIndex].active) {
        snprintf(displayTitle, sizeof(displayTitle), "大话西游2经典版 ＄Revision:2026519 - 绝城 - %s", 
                 g_games[g_activeIndex].title);
    }

    HFONT hFontTitle = CreateFont(18, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Microsoft YaHei");
    HFONT hOldFont = (HFONT)SelectObject(hdc, hFontTitle);
    RECT rcText = {iconX + ICON_SIZE + 8, 0, MAIN_WINDOW_WIDTH - 110, TITLE_BAR_HEIGHT};
    DrawText(hdc, displayTitle, -1, &rcText, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    
    HFONT hFontLink = CreateFont(18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Microsoft YaHei");
    SelectObject(hdc, hFontLink);
    DeleteObject(hFontTitle);
    
    RECT rcLink = {MAIN_WINDOW_WIDTH - 100, 5, MAIN_WINDOW_WIDTH - 50, TITLE_BAR_HEIGHT};

    SetTextColor(hdc, g_linkHover ? COLOR_TEXT_LINK_HOVER : COLOR_TEXT_LINK);
    if (g_linkHover) {
        HFONT hFontLinkUnderline = CreateFont(18, 0, 0, 0, FW_NORMAL, FALSE, TRUE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Microsoft YaHei");
        SelectObject(hdc, hFontLinkUnderline);
        DeleteObject(hFontLink);
        hFontLink = hFontLinkUnderline;
    }
    DrawText(hdc, "官网", -1, &rcLink, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    
    RECT rcMin = {MAIN_WINDOW_WIDTH - 62, 2, MAIN_WINDOW_WIDTH - 38, TITLE_BAR_HEIGHT - 2};
    SetTextColor(hdc, g_minBtnHover ? COLOR_TEXT_LINK_HOVER : COLOR_TEXT_NORMAL);
    HFONT hFontBtn = CreateFont(30, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, "Arial");
    SelectObject(hdc, hFontBtn);
    DrawText(hdc, "-", -1, &rcMin, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DeleteObject(hFontBtn);
    
    RECT rcClose = {MAIN_WINDOW_WIDTH - 36, 2, MAIN_WINDOW_WIDTH - 4, TITLE_BAR_HEIGHT - 2};
    SetTextColor(hdc, g_closeBtnHover ? COLOR_BTN_HOVER : COLOR_TEXT_NORMAL);
    hFontBtn = CreateFont(30, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, "Arial");
    SelectObject(hdc, hFontBtn);
    DrawText(hdc, "×", -1, &rcClose, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    
    SelectObject(hdc, hOldFont);
    DeleteObject(hFontBtn);
    DeleteObject(hFontLink);
}

static COLORREF GetColorByType(int colorType) {
    switch (colorType) {
        case 1: return RGB(255, 100, 100);
        case 2: return RGB(255,210,158);
        default: return RGB(110, 144, 179);
    }
}

static void DrawGradient(HDC hdc, RECT* rect, COLORREF topColor, COLORREF bottomColor) {
    GRADIENT_RECT gRect = {0, 1};
    TRIVERTEX vert[2];
    
    vert[0].x = rect->left;
    vert[0].y = rect->top;
    vert[0].Red = GetRValue(topColor) << 8;
    vert[0].Green = GetGValue(topColor) << 8;
    vert[0].Blue = GetBValue(topColor) << 8;
    vert[0].Alpha = 0xFF00;
    
    vert[1].x = rect->right;
    vert[1].y = rect->bottom;
    vert[1].Red = GetRValue(bottomColor) << 8;
    vert[1].Green = GetGValue(bottomColor) << 8;
    vert[1].Blue = GetBValue(bottomColor) << 8;
    vert[1].Alpha = 0xFF00;
    
    GradientFill(hdc, vert, 2, &gRect, 1, GRADIENT_FILL_RECT_V);
}

void JcBatton(HDC hdc, RECT* rect, const char* text, TabState state, 
                     HBITMAP hIconBmp, int iconW, int iconH, 
                     COLORREF customColor, BOOL useCustomColor, 
                     BOOL closeHover) {
    
    BOOL isActive = (state == TAB_ACTIVE);
    BOOL isHover = (state == TAB_HOVER);
    
    COLORREF parentBg = COLOR_BG_LIGHT;
    COLORREF inactiveTop = COLOR_BG_NORMAL;
    COLORREF inactiveBottom = COLOR_BG_NORMAL;
    COLORREF inactiveBorder = COLOR_BORDER;
    COLORREF activeTop = COLOR_BG_ACTIVE;
    COLORREF activeBottom = RGB(200, 200, 200);
    COLORREF activeBorder = RGB(100,100,100);
    COLORREF hoverTop = COLOR_BG_HOVER;
    COLORREF hoverBottom = COLOR_BG_HOVER;
    COLORREF textActive = COLOR_TEXT_NORMAL;
    COLORREF textInactive = COLOR_TEXT_NORMAL;
    COLORREF closeNormal = RGB(100, 100, 100);
    COLORREF closeHoverColor = RGB(255, 0, 0);
    
    if (useCustomColor && !isActive) {
        inactiveTop = customColor;
        inactiveBottom = customColor;
    }
    
    int containerHeight = rect->bottom - rect->top;
    int offsetY = (containerHeight - TAB_DRAW_HEIGHT) / 2;
    
    RECT r;
    r.left = rect->left;
    r.right = rect->right-1;
    r.top = rect->top + offsetY;
    r.bottom = r.top + TAB_DRAW_HEIGHT;
    
    if (!isActive) {
        r.top += 2;
        r.bottom += 2;
    }
    
    if (r.bottom - r.top > TAB_DRAW_HEIGHT) {
        r.bottom = r.top + TAB_DRAW_HEIGHT;
    }

    COLORREF tc = isActive ? activeTop : (isHover ? hoverTop : inactiveTop);
    COLORREF bc = isActive ? activeBottom : (isHover ? hoverBottom : inactiveBottom);
    COLORREF bcr = isActive ? activeBorder : (isHover ? hoverTop : inactiveBorder);
    
    int corner = 3;
    
    RECT btnRect;
    GetClientRect(WindowFromDC(hdc), &btnRect);
    
    HBRUSH hParentBrush = CreateSolidBrush(parentBg);
    FillRect(hdc, &btnRect, hParentBrush);
    DeleteObject(hParentBrush);
    
    POINT fillPts[6];
    fillPts[0] = (POINT){r.left, r.bottom};
    fillPts[1] = (POINT){r.left, r.top + corner};
    fillPts[2] = (POINT){r.left + corner, r.top};
    fillPts[3] = (POINT){r.right - corner, r.top};
    fillPts[4] = (POINT){r.right, r.top + corner};
    fillPts[5] = (POINT){r.right, r.bottom};
    
    HBRUSH hBrush = CreateSolidBrush(tc);
    HPEN hNullPen = CreatePen(PS_NULL, 0, 0);
    SelectObject(hdc, hNullPen);
    SelectObject(hdc, hBrush);
    Polygon(hdc, fillPts, 6);
    DeleteObject(hBrush);
    DeleteObject(hNullPen);
    
    if (isActive) {
        HRGN hRgn = CreatePolygonRgn(fillPts, 6, ALTERNATE);
        int savedDC = SaveDC(hdc);
        SelectClipRgn(hdc, hRgn);
        DrawGradient(hdc, &r, tc, bc);
        RestoreDC(hdc, savedDC);
        DeleteObject(hRgn);
    }
    
    HPEN pn = CreatePen(PS_SOLID, 1, bcr);
    SelectObject(hdc, pn);
    
    MoveToEx(hdc, r.left, r.bottom - 1, NULL);
    LineTo(hdc, r.left, r.top + corner);  
    LineTo(hdc, r.left + corner, r.top);
    LineTo(hdc, r.right - corner, r.top);
    LineTo(hdc, r.right, r.top + corner);
    LineTo(hdc, r.right, r.bottom);
    
    DeleteObject(pn);
    
    int is = ICON_SIZE;
    int ix = r.left + 2;//这里的2是图标在按钮的左边距
    int iy = r.top + ((r.bottom - r.top) - is) / 2;
    
    if (hIconBmp) {
        HDC hdcMem = CreateCompatibleDC(hdc);
        HBITMAP hOldBmp = (HBITMAP)SelectObject(hdcMem, hIconBmp);
        BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        AlphaBlend(hdc, ix, iy, is, is, hdcMem, 0, 0, 
                   iconW > 0 ? iconW : is, iconH > 0 ? iconH : is, bf);
        SelectObject(hdcMem, hOldBmp);
        DeleteDC(hdcMem);
    }
    
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, isActive ? textActive : textInactive);
    
    TEXTMETRIC tm;
    GetTextMetrics(hdc, &tm);
    
    RECT tr;
    //  有图标：图标右边 2px 起排标题；没有图标（登录/创建角色页）则直接用左边距，不留 16px 空位
    tr.left = hIconBmp ? (ix + is + 2) : (r.left + 6);
    tr.top = r.top + ((r.bottom - r.top) - tm.tmHeight) / 2;
    tr.right = r.right - 20;
    tr.bottom = tr.top + tm.tmHeight;
    
    HFONT hFont = isActive ? g_hFontBold : g_hFontNormal;
    HFONT hOldFont = (HFONT)SelectObject(hdc, hFont);
    DrawText(hdc, text, -1, &tr, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(hdc, hOldFont);
    
    int csz = 14;
    int cx = r.right - csz - 4;
    int cy = r.top + ((r.bottom - r.top) - csz) / 2;
    
    if (isActive || isHover) {
        COLORREF closeColor = closeHover ? closeHoverColor : closeNormal;
        HPEN p = CreatePen(PS_SOLID, 2, closeColor);
        HPEN o = (HPEN)SelectObject(hdc, p);
        int pad = 4;
        
        MoveToEx(hdc, cx + pad, cy + pad, NULL);
        LineTo(hdc, cx + csz - pad, cy + csz - pad);
        MoveToEx(hdc, cx + csz - pad, cy + pad, NULL);
        LineTo(hdc, cx + pad, cy + csz - pad);
        
        SelectObject(hdc, o);
        DeleteObject(p);
    }
}

static HBITMAP LoadPngImage(const char* filePath) {
    if (!filePath || !filePath[0]) return NULL;
    
    GpImage* image = NULL;
    HBITMAP hBitmap = NULL;
    
    wchar_t wPath[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, filePath, -1, wPath, MAX_PATH);
    
    if (GdipLoadImageFromFile(wPath, &image) != Ok || !image) return NULL;
    
    GdipCreateHBITMAPFromBitmap((GpBitmap*)image, &hBitmap, 0);
    GdipDisposeImage(image);
    
    return hBitmap;
}

static void LoadAddButtonImages(void) {
    char basePath[MAX_PATH];
    GetModuleFileName(g_hInstance, basePath, MAX_PATH);
    char* lastSlash = strrchr(basePath, '\\');
    if (lastSlash) {
        *(lastSlash + 1) = '\0';
    }
    
    char path[MAX_PATH];
    
    snprintf(path, sizeof(path), "%s%s", basePath, PNG_NORMAL);
    g_hPngNormal = LoadPngImage(path);
    
    snprintf(path, sizeof(path), "%s%s", basePath, PNG_HOVER);
    g_hPngHover = LoadPngImage(path);
    
    snprintf(path, sizeof(path), "%s%s", basePath, PNG_PRESSED);
    g_hPngPressed = LoadPngImage(path);
    
    g_usePngImages = (g_hPngNormal != NULL && g_hPngHover != NULL && g_hPngPressed != NULL);
}

static void CleanupAddButtonImages(void) {
    if (g_hPngNormal) { DeleteObject(g_hPngNormal); g_hPngNormal = NULL; }
    if (g_hPngHover) { DeleteObject(g_hPngHover); g_hPngHover = NULL; }
    if (g_hPngPressed) { DeleteObject(g_hPngPressed); g_hPngPressed = NULL; }
}

static void DrawAddButton(HDC hdc, RECT* rect) {
    if (!g_usePngImages) {
        int state = 0;
        if (g_addBtnPressed) state = 2;
        else if (g_addBtnHover) state = 1;
        
        DrawChamferAddButton(hdc, rect, state);
        return;
    }
    
    HBITMAP hBmpToDraw = NULL;
    
    if (g_addBtnPressed && g_hPngPressed) {
        hBmpToDraw = g_hPngPressed;
    } else if (g_addBtnHover && g_hPngHover) {
        hBmpToDraw = g_hPngHover;
    } else if (g_hPngNormal) {
        hBmpToDraw = g_hPngNormal;
    }
    
    if (!hBmpToDraw) return;
    
    BITMAP bmpInfo;
    GetObject(hBmpToDraw, sizeof(BITMAP), &bmpInfo);
    
    int drawWidth = rect->right - rect->left;
    int drawHeight = rect->bottom - rect->top;
    int x = rect->left + (drawWidth - bmpInfo.bmWidth) / 2;
    int y = rect->top + (drawHeight - bmpInfo.bmHeight) / 2;
    
    int destW = bmpInfo.bmWidth;
    int destH = bmpInfo.bmHeight;
    
    if (destW > drawWidth) destW = drawWidth;
    if (destH > drawHeight) destH = drawHeight;
    
    if (x < rect->left) x = rect->left;
    if (y < rect->top) y = rect->top;
    
    HDC hdcMem = CreateCompatibleDC(hdc);
    HBITMAP hOldBmp = (HBITMAP)SelectObject(hdcMem, hBmpToDraw);
    
    BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    AlphaBlend(hdc, x, y, destW, destH, hdcMem, 0, 0, bmpInfo.bmWidth, bmpInfo.bmHeight, bf);
    
    SelectObject(hdcMem, hOldBmp);
    DeleteDC(hdcMem);
}

static void DrawMenuButton(HDC hdc, RECT* rect) {
    int state = 0;
    if (g_menuBtnPressed) state = 2;
    else if (g_menuBtnHover) state = 1;
    
    DrawChamferMenuButton(hdc, rect, state);
}

//  #################  壳里还挂着几个标签。被分离出去的进程仍留在 g_games 里，
//  所以要单独数一遍：只剩一个标签时不允许把标签拖出去。
static int ShellTabCount(void)
{
    int n = 0;
    for (int i = 0; i < g_gameCount; i++)
        if (g_games[i].active && !g_games[i].detached) n++;
    return n;
}

//  #################  标签去重 / 幽灵标签清理
//  「+」按钮拉起的子进程会自己往外壳请求并标签（WM_COPYDATA），而外壳这边
//  在 OnAddNewGame 里也会建一个标签；两条路径撞在同一个窗口上时，一个窗口就
//  挂了两个标签。拖走其中一个，另一个会变成点不开的空标签留在外壳里。
//  这里按窗口句柄/进程号查重，只保留真的嵌在外壳里的那个标签。
static int FindTabIndexByWindow(HWND hGameWnd, int skipIndex)
{
    if (!hGameWnd) return -1;
    for (int i = 0; i < g_gameCount; i++) {
        if (i == skipIndex) continue;
        if (g_games[i].active && g_games[i].hGameWnd == hGameWnd) return i;
    }
    return -1;
}

static int FindTabIndexByProcess(DWORD processId, int skipIndex)
{
    if (!processId) return -1;
    for (int i = 0; i < g_gameCount; i++) {
        if (i == skipIndex) continue;
        if (g_games[i].active && g_games[i].processId == processId) return i;
    }
    return -1;
}

//  外壳里只允许存在“属于活跃标签槽”的标签按钮。重复建出来的、槽已经没了
//  却忘了销毁的按钮会永远停在原位，看起来就是一个点不开的残留标签。
static void SweepOrphanTabButtons(void)
{
    if (!g_hMainWnd || !IsWindow(g_hMainWnd)) return;
    HWND c = GetWindow(g_hMainWnd, GW_CHILD);
    while (c)
    {
        HWND next = GetWindow(c, GW_HWNDNEXT);
        char cls[64] = {0};
        GetClassNameA(c, cls, sizeof(cls) - 1);
        int id = GetDlgCtrlID(c);
        if (_stricmp(cls, "Button") == 0 &&
            id >= TAB_BTN_ID_START && id < TAB_BTN_ID_START + MAX_GAMES)
        {
            BOOL known = FALSE;
            for (int i = 0; i < g_gameCount; i++) {
                if (g_games[i].active && g_games[i].hTabBtn == c) { known = TRUE; break; }
            }
            if (!known) {
                DkTabLog("prune-orphan-btn", -1, c, "");
                RemoveWindowSubclass(c, TabButtonProc, 0);
                DestroyWindow(c);
            }
        }
        c = next;
    }
}

//  收掉重复标签 / 空壳标签。keepIndex 优先保留（刚拖出去的那个、或刚加进来的）。
static void DedupeGameTabs(int keepIndex)
{
    BOOL changed = FALSE;
    if (!g_closeBusy) {
        for (int i = g_gameCount - 1; i >= 0; i--) {
            GameInstance* g = &g_games[i];
            if (!g->active) continue;
            HWND hw = g->hGameWnd;
            //  死标签（窗口没了 / 空槽）不管是不是 keepIndex 都必须收掉，
            //  否则「+」建出来的空槽会留在外壳里一直冒充一个标签。
            if (!hw || !IsWindow(hw)) {
                DkTabLog("prune-dead-tab", i, hw, "");
                RemoveGameTab(i);
                if (keepIndex > i) keepIndex--;
                changed = TRUE;
                continue;
            }
            if (i == keepIndex) continue;                      // 正在拖出去的那个先留着
            if (FindTabIndexByWindow(hw, i) >= 0) {            // 同一个窗口还挂在别的标签上
                DkTabLog("prune-dup-tab", i, hw, "");
                RemoveGameTab(i);
                changed = TRUE;
                if (keepIndex > i) keepIndex--;
                continue;
            }
            //  同一个进程挂了两个标签（「+」自己建了一个、子进程又请求了一个）：
            //  只留窗口类名是 SDL_app 的那个，其余收掉。
            {
                DWORD gpid = g->processId;
                if (gpid) {
                    int other = FindTabIndexByProcess(gpid, i);
                    if (other >= 0) {
                        char clsMe[64] = {0};
                        char clsOther[64] = {0};
                        GetClassNameA(hw, clsMe, sizeof(clsMe) - 1);
                        HWND ow = g_games[other].hGameWnd;
                        if (ow) GetClassNameA(ow, clsOther, sizeof(clsOther) - 1);
                        BOOL keepMe = (_stricmp(clsMe, "SDL_app") == 0 &&
                                       _stricmp(clsOther, "SDL_app") != 0);
                        if (!keepMe) {
                            DkTabLog("prune-dup-pid-tab", i, hw, "");
                            RemoveGameTab(i);
                            if (keepIndex > i) keepIndex--;
                            changed = TRUE;
                            continue;
                        }
                    }
                }
            }
            //  标签里嵌的不是游戏窗口（控制台窗口之类）：点开也是黑的，收掉。
            if (!g->detached) {
                char clsGame[64] = {0};
                GetClassNameA(hw, clsGame, sizeof(clsGame) - 1);
                if (_stricmp(clsGame, "SDL_app") != 0) {
                    DkTabLog("prune-non-sdl-tab", i, hw, clsGame);
                    RemoveGameTab(i);
                    if (keepIndex > i) keepIndex--;
                    changed = TRUE;
                    continue;
                }
            }            //  窗口还活着，但已经不是外壳的子窗口（被拖出去 / 被别的程序抢走）：
            //  这个标签点开也是空的，直接收掉；正在拖出去的那个不算。
            if (!g->detached && GetParent(hw) != g_hMainWnd && IsWindowVisible(hw)) {
                DkTabLog("prune-orphan-tab", i, hw, "");
                RemoveGameTab(i);
                if (keepIndex > i) keepIndex--;
                changed = TRUE;
            }
        }
    }
    if (!changed) return;
    RearrangeAllTabs();
    if (g_hMainWnd) InvalidateRect(g_hMainWnd, NULL, TRUE);
}

//  光标是否还在标签栏那一条带子里。沿着带子横向拖动只算点击抖动，
//  离开带子（上下出、左右出窗口）才算"把标签拖出去"。
static BOOL IsPointInTabStrip(POINT screenPt)
{
    if (!g_hMainWnd || !IsWindow(g_hMainWnd)) return FALSE;
    POINT c = screenPt;
    ScreenToClient(g_hMainWnd, &c);
    RECT rc;
    GetClientRect(g_hMainWnd, &rc);
    if (c.x < rc.left - TAB_STRIP_MARGIN || c.x >= rc.right + TAB_STRIP_MARGIN) return FALSE;
    int stripTop    = TITLE_BAR_HEIGHT - TAB_STRIP_MARGIN;
    int stripBottom = TITLE_BAR_HEIGHT + TAB_HEIGHT + TAB_STRIP_MARGIN;
    return (c.y >= stripTop && c.y < stripBottom) ? TRUE : FALSE;
}

//  放弃一次还没拖出去的标签拖动，只清状态，不碰任何窗口。
//  残留的"半按下"状态会让后面随便移动鼠标都触发分离，失效时一律走这里。
//  外壳标签栏整条带子在屏幕坐标下的矩形。
static void GetTabStripScreenRect(RECT* r)
{
    r->left = r->top = r->right = r->bottom = 0;
    if (!g_hMainWnd || !IsWindow(g_hMainWnd)) return;
    POINT p = {0, 0};
    ClientToScreen(g_hMainWnd, &p);
    RECT rc;
    GetClientRect(g_hMainWnd, &rc);
    r->left   = p.x;
    r->right  = p.x + rc.right;
    r->top    = p.y + TITLE_BAR_HEIGHT;
    r->bottom = p.y + TITLE_BAR_HEIGHT + TAB_HEIGHT;
}

//  某个窗口自己的标题栏在屏幕坐标下的矩形（非客户区顶部那一条）。
static void GetWindowTitleBandRect(HWND hw, RECT* r)
{
    r->left = r->top = r->right = r->bottom = 0;
    if (!hw || !IsWindow(hw)) return;
    RECT rc;
    GetWindowRect(hw, &rc);
    POINT p = {0, 0};
    ClientToScreen(hw, &p);
    r->left   = rc.left;
    r->right  = rc.right;
    r->top    = rc.top;
    r->bottom = p.y;
    if (r->bottom - r->top < 8) {          // 客户区原点取不到时按系统标题栏高度兜底
        int cap = GetSystemMetrics(SM_CYCAPTION);
        r->bottom = r->top + (cap > 0 ? cap : 20);
    }
}

//  分离窗口的标题栏是不是真的压在标签栏上（"把标题栏拖到标签上"才算）：
//  标题栏的纵向中线必须落在 tags 带子里（只是贴着下沿蹭到边不算），
//  横向则至少压住带子 40px。
static BOOL WindowTitleOverTabStrip(HWND hw)
{
    if (!hw || !IsWindow(hw)) return FALSE;
    RECT strip, band;
    GetTabStripScreenRect(&strip);
    GetWindowTitleBandRect(hw, &band);
    if (strip.right <= strip.left || band.bottom <= band.top) return FALSE;

    int bandMid = (band.top + band.bottom) / 2;
    if (bandMid < strip.top + 2 || bandMid > strip.bottom - 2) return FALSE;

    int ix  = band.left  > strip.left  ? band.left  : strip.left;
    int ix2 = band.right < strip.right ? band.right : strip.right;
    return (ix2 - ix >= 40) ? TRUE : FALSE;
}

//  把分离出来的窗口顶到外壳之上并激活：否则它一出壳就被外壳盖住，
//  用户抓不到它的标题栏，也就没法再拖回标签栏合并。
static void RaiseWindowAboveShell(HWND hw)
{
    if (!hw || !IsWindow(hw)) return;
    if (IsIconic(hw)) ShowWindow(hw, SW_RESTORE);
    //  先临时置顶再退回普通层级：这样它会排在同级所有窗口（包括外壳）之前
    SetWindowPos(hw, HWND_TOPMOST,   0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetWindowPos(hw, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetWindowPos(hw, HWND_TOP,       0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetForegroundWindow(hw);
    DkTabLog("detach-raise", -1, hw, "");
}

//  分离出来的窗口不要停在外壳标签栏上：它的标题栏正好盖住标签条时，看起来
//  就像"拖出去的那个标签还留在外壳里"（而且标题栏压在标签栏上还会马上并回去）。
//  横向压住外壳、且标题栏仍压在窗口范围内的，把它挪到外壳下沿以下。
static void KeepDetachedWindowClearOfShell(HWND hw)
{
    if (!hw || !IsWindow(hw) || !g_hMainWnd || !IsWindow(g_hMainWnd)) return;
    RECT rcWin, rcShell, band;
    if (!GetWindowRect(hw, &rcWin)) return;
    if (!GetWindowRect(g_hMainWnd, &rcShell)) return;
    GetWindowTitleBandRect(hw, &band);

    if (!(rcWin.left < rcShell.right && rcWin.right > rcShell.left)) return;   // 横向没压住
    if (band.bottom <= rcShell.top || band.top >= rcShell.bottom) return;      // 标题栏没压住

    int newTop = rcShell.bottom + 8;
    RECT rcWork;
    if (SystemParametersInfo(SPI_GETWORKAREA, 0, &rcWork, 0)) {
        int h = rcWin.bottom - rcWin.top;
        if (newTop + h > rcWork.bottom) newTop = rcWork.bottom - h;
        if (newTop < rcWork.top) newTop = rcWork.top;
    }
    if (newTop != rcWin.top) {
        SetWindowPos(hw, HWND_TOP, rcWin.left, newTop, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        DkTabLog("detach-clear-strip", -1, hw, "");
    }
}

static void CancelTabDrag(void);
static void FinishTabDrag(void);
static void TickTabDrag(void);

//  结束一次标签拖动（鼠标松开，或定时器发现左键已经松开）。
//  拖出去过就把窗口留在原地；没拖出去就什么都不做。
static void FinishTabDrag(void)
{
    if (g_tabDragIndex < 0) { CancelTabDrag(); return; }

    int idx = g_tabDragIndex;
    BOOL wasDetached = g_tabDragDetached;
    CancelTabDrag();                       // 停定时器、清状态、放捕获

    if (!wasDetached || idx < 0 || idx >= g_gameCount || !g_games[idx].detached) return;

    //  这一下是"把标签拖出去"，松手时一律不并回（立刻并回等于根本拖不出来）。
    //  真要把分离窗口收编回标签，是用户另外一次把它的标题栏拖到标签栏上的动作，
    //  那时鼠标已经松开，由 TIMER_FIT_SHELL 的轮询识别。
    HWND hw = g_games[idx].hGameWnd;
    if (hw && IsWindow(hw)) {
        RECT rc, rcWork;
        GetWindowRect(hw, &rc);
        if (SystemParametersInfo(SPI_GETWORKAREA, 0, &rcWork, 0)) {
            int w = rc.right - rc.left, h = rc.bottom - rc.top;
            int x = rc.left, y = rc.top;
            if (x + w > rcWork.right)  x = rcWork.right - w;
            if (y + h > rcWork.bottom) y = rcWork.bottom - h;
            if (x < rcWork.left) x = rcWork.left;
            if (y < rcWork.top)  y = rcWork.top;
            if (x != rc.left || y != rc.top) {
                SetWindowPos(hw, HWND_TOP, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
                GetWindowRect(hw, &rc);
            }
        }
        KeepDetachedWindowClearOfShell(hw);     // 别让它停在标签条上冒充第二个标签
        RaiseWindowAboveShell(hw);          // 顶到外壳之上，否则被外壳盖住就抓不到了
        GetWindowRect(hw, &rc);
        g_detachRect[idx] = rc;            // 自动并回还需要用户再挪一次
    }
    g_lastMergeGuardTick[idx] = GetTickCount();
    DkTabLog("drop-outside", idx, g_games[idx].hGameWnd, "");
}

//  拖动推进器（TIMER_TAB_DRAG）。多开外壳里按下标签会切到游戏窗口，
//  焦点/激活一变鼠标捕获就没了，WM_MOUSEMOVE 收不全，只能靠轮询光标。
static void TickTabDrag(void)
{
    if (g_tabDragIndex < 0) { KillTimer(g_hMainWnd, TIMER_TAB_DRAG); return; }

    BOOL tabOk = (g_tabDragIndex < g_gameCount) &&
                 g_games[g_tabDragIndex].active &&
                 !g_games[g_tabDragIndex].detached;
    if (!g_tabDragActive || !tabOk) { CancelTabDrag(); return; }

    POINT cur;
    GetCursorPos(&cur);
    g_tabDragPoint = cur;

    //  左键已经松开：松开的消息可能被游戏窗口吃掉，这里兜底收尾
    if (!(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) { FinishTabDrag(); return; }

    if (!g_tabDragDetached) {
        int dx = cur.x - g_tabDragStart.x;
        int dy = cur.y - g_tabDragStart.y;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        //  三个条件同时满足才分离：位移够大、光标已经离开标签栏这条带子、
        //  壳里至少还剩另一个标签。只看位移的话，点一下标签手抖几像素
        //  就被判成"拖出去"，玩游戏时尤其容易误触。
        if ((dx > DRAG_DETACH_THRESHOLD || dy > DRAG_DETACH_THRESHOLD) &&
            !IsPointInTabStrip(cur) && ShellTabCount() > 1) {
            int idx = g_tabDragIndex;
            g_tabDragDetached = TRUE;
            DetachGameTab(idx, TRUE);
            g_tabDragStart = cur;
        }
    }

    if (g_tabDragDetached && g_tabDragIndex >= 0 && g_tabDragIndex < g_gameCount) {
        HWND hw = g_games[g_tabDragIndex].hGameWnd;
        if (hw && IsWindow(hw) && !IsIconic(hw))
            SetWindowPos(hw, HWND_TOP, cur.x - g_tabDragGrab.x, cur.y - g_tabDragGrab.y,
                         0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

//  放弃一次还没拖出去的标签拖动，只清状态，不碰任何窗口。
static void CancelTabDrag(void)
{
    g_tabDragIndex    = -1;
    g_tabDragActive   = FALSE;
    g_tabDragDetached = FALSE;
    if (g_hMainWnd) KillTimer(g_hMainWnd, TIMER_TAB_DRAG);
    if (g_hMainWnd && GetCapture() == g_hMainWnd) ReleaseCapture();
}

LRESULT CALLBACK TabButtonProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam,
                               UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    int index = (int)dwRefData;
    
    switch (message) {
        case WM_MOUSEMOVE: {
            POINT pt = {LOWORD(lParam), HIWORD(lParam)};
            RECT rc;
            GetClientRect(hWnd, &rc);
            int containerHeight = rc.bottom - rc.top;
            int offsetY = (containerHeight - TAB_DRAW_HEIGHT) / 2;
            int drawTop = rc.top + offsetY;
            int drawBottom = drawTop + TAB_DRAW_HEIGHT;
            
            int csz = 14;
            RECT closeRect = {
                rc.right - csz - 4,
                drawTop + ((drawBottom - drawTop) - csz) / 2,
                rc.right - 4,
                drawTop + ((drawBottom - drawTop) + csz) / 2
            };
            
            BOOL newCloseHover = PtInRect(&closeRect, pt);
            if (newCloseHover != g_games[index].closeHover) {
                g_games[index].closeHover = newCloseHover;
                InvalidateRect(hWnd, NULL, FALSE);
            }
            
            if (index >= 0 && index < MAX_GAMES && g_games[index].active && !g_games[index].trackingMouse) {
                TRACKMOUSEEVENT tme = {sizeof(TRACKMOUSEEVENT), TME_LEAVE, hWnd, HOVER_DEFAULT};
                TrackMouseEvent(&tme);
                g_games[index].trackingMouse = TRUE;
                if (index != g_activeIndex) SetTabHoverState(index, TRUE);
            }
            break;
        }
        case WM_MOUSELEAVE: {
            if (g_games[index].closeHover) {
                g_games[index].closeHover = FALSE;
                InvalidateRect(hWnd, NULL, FALSE);
            }
            
            if (index >= 0 && index < MAX_GAMES && g_games[index].active) {
                g_games[index].trackingMouse = FALSE;
                if (index != g_activeIndex) SetTabHoverState(index, FALSE);
            }
            break;
        }
        case WM_LBUTTONDOWN: {
            POINT pt = {LOWORD(lParam), HIWORD(lParam)};
            RECT rc;
            GetClientRect(hWnd, &rc);
            int containerHeight = rc.bottom - rc.top;
            int offsetY = (containerHeight - TAB_DRAW_HEIGHT) / 2;
            int drawTop = rc.top + offsetY;
            int drawBottom = drawTop + TAB_DRAW_HEIGHT;
            
            int csz = 14;
            RECT closeRect = {
                rc.right - csz - 4,
                drawTop + ((drawBottom - drawTop) - csz) / 2,
                rc.right - 4,
                drawTop + ((drawBottom - drawTop) + csz) / 2
            };
            
            if (PtInRect(&closeRect, pt)) {
                if (index >= 0 && index < g_gameCount && g_games[index].active) {
                    char msg[128];
                    sprintf(msg, "确认要关闭《%s》吗？", g_games[index].title);
                    if (MessageBox(g_hMainWnd, msg, "确认关闭", MB_YESNO) == IDYES) {
                        CloseGameTab(index);
                    }
                }
                return 0;
            } else if (index != g_activeIndex) {
                SwitchToTab(index);
            }
            //  只有壳里还留着别的标签时才允许把标签拖出去：单标签没有可拖走的东西。
            if (index >= 0 && index < g_gameCount && g_games[index].active &&
                !g_games[index].detached && ShellTabCount() > 1) {
                g_tabDragIndex = index;
                g_tabDragActive = TRUE;
                g_tabDragDetached = FALSE;
                GetCursorPos(&g_tabDragStart);
                g_tabDragPoint = g_tabDragStart;
                SetCapture(g_hMainWnd);   // 有捕获响应更快，丢了也不影响定时器
                SetTimer(g_hMainWnd, TIMER_TAB_DRAG, 16, NULL);   // 真正靠它推进拖动
            } else {
                CancelTabDrag();          // 单标签 / 已分离：顺手清掉旧状态
            }
            break;
        }
        case WM_LBUTTONUP:
            //  按钮默认过程在点击后会抢走键盘焦点；抬手后把焦点交回当前游戏标签
            {
                LRESULT r = DefSubclassProc(hWnd, message, wParam, lParam);
                FocusActiveGameWindow();
                return r;
            }
        case WM_SETFOCUS:
            //  标签按钮一旦拿到焦点，SDLK 快捷键就全收不到了：立刻转回当前游戏窗口
            FocusActiveGameWindow();
            return 0;
        case WM_NCDESTROY:
            RemoveWindowSubclass(hWnd, TabButtonProc, uIdSubclass);
            break;
    }
    return DefSubclassProc(hWnd, message, wParam, lParam);
}

LRESULT CALLBACK AddButtonProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam,
                               UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    switch (message) {
        case WM_LBUTTONDOWN: {
            g_addBtnPressed = TRUE;
            InvalidateRect(hWnd, NULL, FALSE);
            UpdateWindow(hWnd);
            break;
        }
        case WM_LBUTTONUP: {
            if (g_addBtnPressed) {
                g_addBtnPressed = FALSE;
                InvalidateRect(hWnd, NULL, FALSE);
                UpdateWindow(hWnd);
                OnAddNewGame(g_hMainWnd);
            }
            FocusActiveGameWindow();
            break;
        }
        case WM_SETFOCUS:
            FocusActiveGameWindow();
            return 0;
        case WM_MOUSEMOVE: {
            if (!g_addBtnHover) {
                g_addBtnHover = TRUE;
                InvalidateRect(hWnd, NULL, FALSE);
                UpdateWindow(hWnd);
            }
            TRACKMOUSEEVENT tme = {sizeof(TRACKMOUSEEVENT), TME_LEAVE, hWnd, HOVER_DEFAULT};
            TrackMouseEvent(&tme);
            break;
        }
        case WM_MOUSELEAVE: {
            if (g_addBtnHover || g_addBtnPressed) {
                g_addBtnHover = FALSE;
                g_addBtnPressed = FALSE;
                InvalidateRect(hWnd, NULL, FALSE);
                UpdateWindow(hWnd);
            }
            break;
        }
        case WM_ERASEBKGND: {
            HDC hdc = (HDC)wParam;
            RECT rc;
            GetClientRect(hWnd, &rc);
            HBRUSH hBrush = (HBRUSH)GetStockObject(NULL_BRUSH);
            HBRUSH hTabBrush = CreateSolidBrush(COLOR_BG_TABBAR);
            FillRect(hdc, &rc, hTabBrush);
            DeleteObject(hTabBrush);
            
            return 1;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hWnd, &ps);
            RECT rc;
            GetClientRect(hWnd, &rc);
            
            HDC hdcMem = CreateCompatibleDC(hdc);
            HBITMAP hBmp = CreateCompatibleBitmap(hdc, rc.right - rc.left, rc.bottom - rc.top);
            HBITMAP hOldBmp = (HBITMAP)SelectObject(hdcMem, hBmp);
            HBRUSH hBrush = CreateSolidBrush(COLOR_BG_TABBAR);
            FillRect(hdcMem, &rc, hBrush);
            DeleteObject(hBrush);
            DrawAddButton(hdcMem, &rc);
            BitBlt(hdc, 0, 0, rc.right - rc.left, rc.bottom - rc.top, hdcMem, 0, 0, SRCCOPY);
            
            SelectObject(hdcMem, hOldBmp);
            DeleteObject(hBmp);
            DeleteDC(hdcMem);
            
            EndPaint(hWnd, &ps);
            return 0;
        }
        case WM_NCDESTROY:
            RemoveWindowSubclass(hWnd, AddButtonProc, uIdSubclass);
            g_addBtnHover = FALSE;
            g_addBtnPressed = FALSE;
            break;
    }
    return DefSubclassProc(hWnd, message, wParam, lParam);
}

LRESULT CALLBACK MenuButtonProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam,
                                UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    switch (message) {
        case WM_LBUTTONDOWN: {
            g_menuBtnPressed = TRUE;
            InvalidateRect(hWnd, NULL, FALSE);
            UpdateWindow(hWnd);
            break;
        }
        case WM_LBUTTONUP: {
            if (g_menuBtnPressed) {
                g_menuBtnPressed = FALSE;
                InvalidateRect(hWnd, NULL, FALSE);
                UpdateWindow(hWnd);
                OnMenuButtonClick(g_hMainWnd);
            }
            FocusActiveGameWindow();
            break;
        }
        case WM_SETFOCUS:
            FocusActiveGameWindow();
            return 0;
        case WM_MOUSEMOVE: {
            if (!g_menuBtnHover) {
                g_menuBtnHover = TRUE;
                InvalidateRect(hWnd, NULL, FALSE);
                UpdateWindow(hWnd);
            }
            TRACKMOUSEEVENT tme = {sizeof(TRACKMOUSEEVENT), TME_LEAVE, hWnd, HOVER_DEFAULT};
            TrackMouseEvent(&tme);
            break;
        }
        case WM_MOUSELEAVE: {
            if (g_menuBtnHover || g_menuBtnPressed) {
                g_menuBtnHover = FALSE;
                g_menuBtnPressed = FALSE;
                InvalidateRect(hWnd, NULL, FALSE);
                UpdateWindow(hWnd);
            }
            break;
        }
        case WM_ERASEBKGND: {
            HDC hdc = (HDC)wParam;
            RECT rc;
            GetClientRect(hWnd, &rc);
            HBRUSH hTabBrush = CreateSolidBrush(COLOR_BG_TABBAR);
            FillRect(hdc, &rc, hTabBrush);
            DeleteObject(hTabBrush);
            return 1;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hWnd, &ps);
            RECT rc;
            GetClientRect(hWnd, &rc);
            
            HDC hdcMem = CreateCompatibleDC(hdc);
            HBITMAP hBmp = CreateCompatibleBitmap(hdc, rc.right - rc.left, rc.bottom - rc.top);
            HBITMAP hOldBmp = (HBITMAP)SelectObject(hdcMem, hBmp);
            HBRUSH hBrush = CreateSolidBrush(COLOR_BG_TABBAR);
            FillRect(hdcMem, &rc, hBrush);
            DeleteObject(hBrush);
            
            DrawMenuButton(hdcMem, &rc);
            
            BitBlt(hdc, 0, 0, rc.right - rc.left, rc.bottom - rc.top, hdcMem, 0, 0, SRCCOPY);
            
            SelectObject(hdcMem, hOldBmp);
            DeleteObject(hBmp);
            DeleteDC(hdcMem);
            
            EndPaint(hWnd, &ps);
            return 0;
        }
        case WM_NCDESTROY:
            RemoveWindowSubclass(hWnd, MenuButtonProc, uIdSubclass);
            g_menuBtnHover = FALSE;
            g_menuBtnPressed = FALSE;
            break;
    }
    return DefSubclassProc(hWnd, message, wParam, lParam);
}

//  把键盘焦点交回当前激活标签页的游戏窗口。
//  游戏窗口是以 WS_CHILD 嵌进外壳的（多开时还在别的进程/线程），外壳自己一旦拿到焦点，
//  游戏窗口就收不到 WM_SETFOCUS，SDL 会认为窗口没有焦点，之后所有按键（空格调试、快捷键、
//  聊天输入）全部失效。所以外壳每次被激活都把键盘焦点转回游戏窗口。
static DWORD g_focusedInputTid = 0;   // 已和外壳输入队列挂接、持有焦点的跨进程游戏线程

static void FocusGameWindow(HWND hGame) {
    if (!hGame || !IsWindow(hGame)) return;
    if (g_hMainWnd && GetParent(hGame) != g_hMainWnd) return; // 没嵌进来的窗口（独立运行）不碰
    if (!IsWindowVisible(hGame)) return;
    DWORD gameThreadId = GetWindowThreadProcessId(hGame, NULL);
    DWORD myThreadId   = GetCurrentThreadId();
    if (gameThreadId == myThreadId) {
        // 切回本进程标签：先解除和上一个子进程标签的挂接
        if (g_focusedInputTid && g_focusedInputTid != myThreadId) {
            AttachThreadInput(g_focusedInputTid, myThreadId, FALSE);
            g_focusedInputTid = 0;
        }
        SetFocus(hGame);
    } else {
        //  跨线程（别的游戏进程）必须先挂输入队列，否则 SetFocus 静默失败。
        //  而且挂接不能马上拆：焦点窗口属于前台输入队列，立刻 detach 会把焦点又丢回外壳，
        //  导致标签 2+ 的 SDL 收不到按键。
        if (g_focusedInputTid != gameThreadId) {
            if (g_focusedInputTid) AttachThreadInput(g_focusedInputTid, myThreadId, FALSE);
            AttachThreadInput(gameThreadId, myThreadId, TRUE);
            g_focusedInputTid = gameThreadId;
        }
        SetFocus(hGame);
    }
}

static void FocusActiveGameWindow(void) {
    if (!g_isRunning || !g_hMainWnd || !IsWindow(g_hMainWnd)) return;
    if (g_activeIndex < 0 || g_activeIndex >= g_gameCount) return;
    FocusGameWindow(g_games[g_activeIndex].hGameWnd);
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    PAINTSTRUCT ps;
    HDC hdc;
    
    switch (message) {

        //  外壳自己拿到键盘焦点时（Alt+Tab 切回来、点标题栏、关掉弹窗、恢复最小化），
        //  立刻把焦点交给当前标签页的游戏窗口，否则 SDL 会一直停在“没有焦点”状态。
        case WM_SETFOCUS:
            FocusActiveGameWindow();
            break;

        case WM_ACTIVATE:
            if (LOWORD(wParam) != WA_INACTIVE) FocusActiveGameWindow();
            return 0;

        case WM_PARENTNOTIFY:
            //  点在子窗口（游戏画面、标签按钮）上时也把焦点交回游戏
            if (LOWORD(wParam) == WM_LBUTTONDOWN) FocusActiveGameWindow();
            break;

        case WM_JC_RESIZE: {
            //  任意标签都可以改分辨率：改完由外壳把其它标签一起改成同尺寸。
            //  只有嵌在外壳里的游戏窗口（父窗口就是本外壳）才受理。
            HWND target = (HWND)wParam;
            int rw = (int)LOWORD(lParam);
            int rh = (int)HIWORD(lParam);
            if (!target || !IsWindow(target)) return 0;
            if (GetParent(target) != hWnd) return 0;
            ApplyGameResize(target, rw, rh);
            return 1;
        }

        case WM_TIMER:
            if (wParam == TIMER_FIT_SHELL) {
                ReapDeadGameTabs();          // 游戏自己退出 → 收掉留下的空标签
                DedupeGameTabs(-1);          // 同一窗口挂两个标签 / 空壳标签 → 只留嵌在壳里的那个
                SweepOrphanTabButtons();     // 收掉没有归属的标签按钮（重复建按钮留下的残留）
                SyncActiveGameSize();
                AutoTestDetachMerge();
                CheckDetachedWindowMerge();
            } else if (wParam == TIMER_TAB_DRAG) {
                TickTabDrag();
            }
            break;
        case WM_ERASEBKGND:
            return 1;
        
        case WM_PAINT: {
            hdc = BeginPaint(hWnd, &ps);
            RECT rcClient;
            GetClientRect(hWnd, &rcClient);
            FillRect(hdc, &rcClient, g_hBrushBg);
            DrawTitleBar(hdc);
            RECT rcTabBar = {0, TITLE_BAR_HEIGHT, MAIN_WINDOW_WIDTH, TITLE_BAR_HEIGHT + TAB_HEIGHT};
            FillRect(hdc, &rcTabBar, g_hBrushTabBar);

            RECT r;
            r.left = 4;
            r.top = TITLE_BAR_HEIGHT + TAB_HEIGHT + 0;
            r.right = MAIN_WINDOW_WIDTH - 4;
            r.bottom = r.top + 20;
            
            HPEN p = CreatePen(PS_SOLID, 1, RGB(200, 200, 200));
            HPEN o = (HPEN)SelectObject(hdc, p);
            HBRUSH b = CreateSolidBrush(RGB(200, 200, 200));
            HBRUSH ob = (HBRUSH)SelectObject(hdc, b);
            
            int corner = 2;
            RoundRect(hdc, r.left, r.top, r.right, r.bottom, corner * 2, corner * 2);
            
            SelectObject(hdc, o);
            SelectObject(hdc, ob);
            DeleteObject(p);
            DeleteObject(b);

            EndPaint(hWnd, &ps);
            break;
        }

        case WM_LBUTTONDOWN: {
            POINT pt = {LOWORD(lParam), HIWORD(lParam)};
            if (g_tabDragIndex >= 0 && !g_tabDragDetached) CancelTabDrag();   // 旧的一次按下已作废
            FocusActiveGameWindow();   // 点标题栏拖动窗口时也不让焦点留在外壳
            
            if (pt.y < TITLE_BAR_HEIGHT) {
                RECT rcMin = {MAIN_WINDOW_WIDTH - 62, 2, MAIN_WINDOW_WIDTH - 38, TITLE_BAR_HEIGHT - 2};
                RECT rcClose = {MAIN_WINDOW_WIDTH - 36, 2, MAIN_WINDOW_WIDTH - 4, TITLE_BAR_HEIGHT - 2};
                RECT rcLink = {MAIN_WINDOW_WIDTH - 90, 5, MAIN_WINDOW_WIDTH - 60, TITLE_BAR_HEIGHT};
                if (PtInRect(&rcMin, pt)) {
                    ShowWindow(hWnd, SW_MINIMIZE);
                    return 0;
                }
                if (PtInRect(&rcClose, pt)) {
                    PostMessage(hWnd, WM_CLOSE, 0, 0);
                    return 0;
                }
                if (PtInRect(&rcLink, pt)) {
                    ShellExecute(NULL, "open", "https://www.baidu.com ", NULL, NULL, SW_SHOWNORMAL);
                    return 0;
                }
                
                if (pt.x < MAIN_WINDOW_WIDTH - 162) {
                    g_dragging = TRUE;
                    GetCursorPos(&g_dragStartPoint);
                    GetWindowRect(hWnd, &g_dragStartRect);
                    SetCapture(hWnd);
                }
            } else if (pt.y < TITLE_BAR_HEIGHT + TAB_HEIGHT + 5) {
                g_dragging = TRUE;
                GetCursorPos(&g_dragStartPoint);
                GetWindowRect(hWnd, &g_dragStartRect);
                SetCapture(hWnd);
            }
            break;
        }
        
        case WM_MOUSEMOVE: {
            POINT pt = {LOWORD(lParam), HIWORD(lParam)};

            //  标签拖动交给 TIMER_TAB_DRAG 推进（壳拿不稳鼠标捕获：按下标签会切到
            //  游戏窗口，激活一变捕获就没了），这里只把相关消息吃掉。
            if (g_tabDragIndex >= 0) {
                return 0;
            }
            if (g_dragging) {
                POINT curPt;
                GetCursorPos(&curPt);
                int dx = curPt.x - g_dragStartPoint.x;
                int dy = curPt.y - g_dragStartPoint.y;
                SetWindowPos(hWnd, NULL, g_dragStartRect.left + dx, g_dragStartRect.top + dy,
                            0, 0, SWP_NOSIZE | SWP_NOZORDER);
            } else {
                RECT rcMin = {MAIN_WINDOW_WIDTH - 62, 2, MAIN_WINDOW_WIDTH - 38, TITLE_BAR_HEIGHT - 2};
                RECT rcClose = {MAIN_WINDOW_WIDTH - 36, 2, MAIN_WINDOW_WIDTH - 4, TITLE_BAR_HEIGHT - 2};
                RECT rcLink = {MAIN_WINDOW_WIDTH - 90, 5, MAIN_WINDOW_WIDTH - 60, TITLE_BAR_HEIGHT};
                
                BOOL newMinHover = PtInRect(&rcMin, pt);
                BOOL newCloseHover = PtInRect(&rcClose, pt);
                BOOL newLinkHover = PtInRect(&rcLink, pt);
                
                if (newMinHover != g_minBtnHover || newCloseHover != g_closeBtnHover || newLinkHover != g_linkHover) {
                    g_minBtnHover = newMinHover;
                    g_closeBtnHover = newCloseHover;
                    g_linkHover = newLinkHover;
                    RECT rcTitle = {0, 0, MAIN_WINDOW_WIDTH, TITLE_BAR_HEIGHT};
                    InvalidateRect(hWnd, &rcTitle, FALSE);
                }
                
                if (newLinkHover || newMinHover || newCloseHover) {
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                } else {
                    SetCursor(LoadCursor(NULL, IDC_ARROW));
                }
            }
            break;
        }
        
        case WM_LBUTTONUP: {
            if (g_tabDragIndex >= 0) {
                FinishTabDrag();
                return 0;
            }
            if (g_dragging) {
                g_dragging = FALSE;
                ReleaseCapture();
            }
            break;
        }
        
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (g_closeBusy) break;              // 关闭流程中（消息泵里）别再开新标签
            if (id == BTN_ADD_ID) OnAddNewGame(hWnd);
            else if (id == BTN_MENU_ID) OnMenuButtonClick(hWnd);
            break;
        }
        
        case WM_COPYDATA: {
            PCOPYDATASTRUCT pCds = (PCOPYDATASTRUCT)lParam;
            if (pCds && pCds->dwData == WM_ADD_REMOTE_GAME) {
                // A second client was started directly: take its SDL window as a tab
                // instead of letting it run as a shell-less window of its own.
                HWND hRemote = NULL;
                if (pCds->cbData == sizeof(HWND) && pCds->lpData)
                    hRemote = *(HWND*)pCds->lpData;
                if (!hRemote || !IsWindow(hRemote)) return 0;

                for (int i = 0; i < g_gameCount; i++) {
                    if (g_games[i].active && g_games[i].hGameWnd == hRemote) {
                        if (g_activeIndex != i) SwitchToTab(i);
                        ShowWindow(g_hMainWnd, SW_SHOW);
                        return 1;                       // already one of our tabs
                    }
                }
                if (g_closeBusy) return 0;
                {
                    //  同一个进程已经挂过标签了（外壳「+」那边已经建过），别再建一个
                    int byPid = FindTabIndexByProcess((DWORD)wParam, -1);
                    if (byPid >= 0) {
                        if (g_activeIndex != byPid) SwitchToTab(byPid);
                        ShowWindow(g_hMainWnd, SW_SHOW);
                        return 1;
                    }
                }
                if (g_gameCount >= MAX_GAMES) {
                    DkTabLog("remote-full", -1, hRemote, "");
                    return 0;                           // shell says: no room, show yourself
                }
                if (!CreateGameTab(g_gameCount)) return 0;
                if (!EmbedGameWindow(g_gameCount, hRemote)) {
                    if (g_games[g_gameCount].hTabBtn) {
                        RemoveWindowSubclass(g_games[g_gameCount].hTabBtn, TabButtonProc, 0);
                        DestroyWindow(g_games[g_gameCount].hTabBtn);
                    }
                    memset(&g_games[g_gameCount], 0, sizeof(GameInstance));
                    return 0;
                }
                g_gameCount++;
                UpdateAddButtonPosition();
                SwitchToTab(g_gameCount - 1);
                //  子进程自己请求并标签 + 「+」也建过标签时会撞出重复，建完立刻收一遍
                if (g_gameCount > 1) DedupeGameTabs(g_gameCount - 1);
                ShowWindow(g_hMainWnd, SW_SHOW);
                SetForegroundWindow(g_hMainWnd);
                char rb[96];
                snprintf(rb, sizeof(rb), "remote-tab accepted=%d", g_gameCount);
                DkTabLog("remote-add", g_gameCount - 1, hRemote, rb);
                return 1;
            }
            if (pCds && pCds->dwData == WM_UPDATE_TAB_TITLE) {
                TabTitleUpdateRequest* pReq = (TabTitleUpdateRequest*)pCds->lpData;
                if (pReq && pCds->cbData == sizeof(TabTitleUpdateRequest)) {
                    if (strncmp(pReq->iconPath, "TMP:", 4) == 0) {
                        const char* tempFile = pReq->iconPath + 4;
                        FILE* fp = fopen(tempFile, "rb");
                        if (fp) {
                            int width, height;
                            fread(&width, sizeof(int), 1, fp);
                            fread(&height, sizeof(int), 1, fp);
                            
                            int dataSize = width * height * 4;
                            BYTE* pixelData = (BYTE*)malloc(dataSize);
                            int found = 0;
                            if (pixelData) {
                                fread(pixelData, 1, dataSize, fp);
                                for (int i = 0; i < g_gameCount; i++) {
                                    if (g_games[i].active && g_games[i].processId == pReq->processId) {
                                        strncpy(g_games[i].title, pReq->title, sizeof(g_games[i].title) - 1);
                                        UpdateTabIconFromMemory(i, pixelData, width, height);
                                        if (g_games[i].hTabBtn) {
                                            SetWindowText(g_games[i].hTabBtn, g_games[i].title);
                                            InvalidateRect(g_games[i].hTabBtn, NULL, TRUE);
                                        }
                                        found = 1;
                                        break;
                                    }
                                }
                                
                                free(pixelData);
                            }
                            fclose(fp);
                            DeleteFile(tempFile);
                            //  只有真的找到这个 pid 的标签才算成功，调用方（游戏进程）据此决定要不要重试
                            return found;
                        }
                    }
                    return (LRESULT)UpdateTabInfoByProcessId(pReq->processId, pReq->title, 
                                                            pReq->iconPath[0] ? pReq->iconPath : NULL);
                }
            }
            if (pCds && pCds->dwData == WM_UPDATE_TAB_COLOR) {
                TabColorUpdateRequest* pReq = (TabColorUpdateRequest*)pCds->lpData;
                if (pReq && pCds->cbData == sizeof(TabColorUpdateRequest)) {
                    return (LRESULT)UpdateTabColorByProcessId(pReq->processId, pReq->colorType);
                }
            }
            return 0;
        }
        
        case WM_DRAWITEM: {
            LPDRAWITEMSTRUCT lpDIS = (LPDRAWITEMSTRUCT)lParam;
            int btnId = lpDIS->CtlID;
            
            if (btnId >= TAB_BTN_ID_START && btnId < TAB_BTN_ID_START + MAX_GAMES) {
                int idx = btnId - TAB_BTN_ID_START;
                JcBatton(lpDIS->hDC, &lpDIS->rcItem, g_games[idx].title, g_games[idx].state,
                                g_games[idx].hIconBitmap, g_games[idx].iconWidth, g_games[idx].iconHeight,
                                g_games[idx].customColor, g_games[idx].useCustomColor,
                                g_games[idx].closeHover);
                return TRUE;
            }
            break;
        }
        
        case WM_CLOSE:
            //  关外壳：CloseAllGames 会先让各游戏进程“自己关”把存档写完，
            //  宿主自己的退出由它自己的 SDL 循环完成，所以这里不能 DestroyWindow。
            if (g_closeBusy) { g_quitPending = TRUE; break; }
            CloseAllGames();
            break;
        
        case WM_APP + 0x123:
            //  切换标签后的兜底：等按钮点击消息处理完再把焦点交回当前游戏窗口
            FocusActiveGameWindow();
            return 0;

        case WM_SWITCH_TO_NEXT_TAB: {
            if (g_gameCount <= 1) {
                if (g_activeIndex >= 0 && g_activeIndex < g_gameCount) {
                    HWND hWnd = g_games[g_activeIndex].hGameWnd;
                    if (hWnd && IsWindow(hWnd)) {
                        ShowWindow(hWnd, SW_SHOW);
                        FocusGameWindow(hWnd);
                    }
                }
                return 0;
            }
            
            int nextIndex;
            
            if (wParam == 1) {
                nextIndex = g_activeIndex - 1;
                if (nextIndex < 0) nextIndex = g_gameCount - 1;
            } else {
                nextIndex = g_activeIndex + 1;
                if (nextIndex >= g_gameCount) nextIndex = 0;
            }
            
            if (nextIndex >= 0 && nextIndex < g_gameCount && g_games[nextIndex].active) {
                SwitchToTab(nextIndex);
            }
            return 0;
        }

        case WM_DESTROY:
            g_isRunning = FALSE;
            PostQuitMessage(0);
            break;
            
        default:
            return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}

void SetTabHoverState(int index, BOOL isHover) {
    if (index < 0 || index >= g_gameCount || !g_games[index].active) return;
    TabState newState = isHover ? TAB_HOVER : TAB_NORMAL;
    if (g_games[index].state != newState) {
        g_games[index].state = newState;
        InvalidateRect(g_games[index].hTabBtn, NULL, TRUE);
    }
}

void CreateAddButton(void) {
    g_hBtnAdd = CreateWindow("BUTTON", "",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | BS_PUSHBUTTON,
        LEFT_MARGIN, TITLE_BAR_HEIGHT, ADD_BTN_WIDTH, TAB_HEIGHT,   
        g_hMainWnd, (HMENU)(INT_PTR)BTN_ADD_ID, g_hInstance, NULL);
    if (g_hBtnAdd) SetWindowSubclass(g_hBtnAdd, AddButtonProc, 0, 0);
}

void CreateMenuButton(void) {
    int menuBtnX = 5;
    int menuBtnY = TITLE_BAR_HEIGHT + (TAB_HEIGHT - MENU_BTN_HEIGHT) / 2;
    g_hBtnMenu = CreateWindow("BUTTON", "",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | BS_PUSHBUTTON,
        menuBtnX, menuBtnY, MENU_BTN_WIDTH, MENU_BTN_HEIGHT,
        g_hMainWnd, (HMENU)(INT_PTR)BTN_MENU_ID, g_hInstance, NULL);
    if (g_hBtnMenu) SetWindowSubclass(g_hBtnMenu, MenuButtonProc, 0, 0);
}

void UpdateAddButtonPosition(void) {
    if (!g_hBtnAdd) return;
    int x = LEFT_MARGIN;
    for (int i = 0; i < g_gameCount; i++) {
        if (g_games[i].active && g_games[i].hTabBtn) {
            RECT rc;
            GetWindowRect(g_games[i].hTabBtn, &rc);
            x += (rc.right - rc.left) + TAB_MARGIN;
        }
    }
    SetWindowPos(g_hBtnAdd, NULL, x, TITLE_BAR_HEIGHT, ADD_BTN_WIDTH, TAB_HEIGHT, SWP_NOZORDER);
    InvalidateRect(g_hMainWnd, NULL, TRUE);
}

void UpdateMenuButtonPosition(void) {
    if (!g_hBtnMenu) return;
    int menuBtnY = TITLE_BAR_HEIGHT + (TAB_HEIGHT - MENU_BTN_HEIGHT) / 2;
    SetWindowPos(g_hBtnMenu, NULL, 5, menuBtnY, MENU_BTN_WIDTH, MENU_BTN_HEIGHT, SWP_NOZORDER);
}

BOOL CreateGameTab(int index) {
    //  这个槽上要是还挂着上一个按钮（重入时建过一次），先销毁，
    //  否则旧按钮谁也不认，会永远叠在原位冒充一个残留下来的标签。
    if (g_games[index].hTabBtn) {
        RemoveWindowSubclass(g_games[index].hTabBtn, TabButtonProc, 0);
        DestroyWindow(g_games[index].hTabBtn);
        g_games[index].hTabBtn = NULL;
    }
    sprintf(g_games[index].title, "游戏%d", index + 1);
    g_games[index].index = index;
    g_games[index].active = TRUE;
    g_games[index].state = TAB_NORMAL;
    g_games[index].useCustomColor = FALSE;
    g_games[index].customColor = COLOR_BG_NORMAL;
    g_games[index].closeHover = FALSE;
    
    int x = LEFT_MARGIN;
    for (int i = 0; i < index; i++) {
        if (g_games[i].active && g_games[i].hTabBtn) {
            RECT rc;
            GetWindowRect(g_games[i].hTabBtn, &rc);
            x += (rc.right - rc.left) + TAB_MARGIN;
        }
    }
     
    g_games[index].hTabBtn = CreateWindow("BUTTON", g_games[index].title,
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | BS_PUSHBUTTON,
        x, TITLE_BAR_HEIGHT, TAB_MIN_WIDTH, TAB_HEIGHT,
        g_hMainWnd, (HMENU)(INT_PTR)(TAB_BTN_ID_START + index), g_hInstance, NULL);
    
    if (!g_games[index].hTabBtn) return FALSE;
    
    SendMessage(g_games[index].hTabBtn, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    SetWindowSubclass(g_games[index].hTabBtn, TabButtonProc, 0, (DWORD_PTR)index);
    DkTabLog("tab-create", index, g_games[index].hTabBtn, "");
    //  不再预置 ..\Data\logo.ico：标签图标改成游戏进程上报的"主界面英雄头像"，
    //  没有头像（登录页/创建角色页）就先空着，见 SetName 的 "NONE" / MEM: 语义
    return TRUE;
}

void SwitchToTab(int index) {
    if (index < 0 || index >= g_gameCount) {
        return;
    }
    if (g_games[index].detached) {
        return;      // detached window: not a tab any more
    }
    
    if (!g_games[index].active) {
        return;
    }
    
    if (index == g_activeIndex) {
        HWND hWnd = g_games[index].hGameWnd;
        if (hWnd && IsWindow(hWnd)) {
            ShowWindow(hWnd, SW_SHOW);
            FocusGameWindow(hWnd);
        }
        return;
    }
    
    int oldIndex = g_activeIndex;
    g_activeIndex = index;
    
    HDWP hDWP = BeginDeferWindowPos(2);
    
    if (oldIndex >= 0 && oldIndex < g_gameCount && oldIndex != index) {
        g_games[oldIndex].state = TAB_NORMAL;
        g_games[oldIndex].closeHover = FALSE;
        UpdateTabAppearance(oldIndex);
        
        HWND hOldWnd = g_games[oldIndex].hGameWnd;
        if (hOldWnd && IsWindow(hOldWnd)) {
            DeferWindowPos(hDWP, hOldWnd, NULL, 0, 0, 0, 0,
                          SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    
    g_games[index].state = TAB_ACTIVE;
    UpdateTabAppearance(index);
    
    RECT rcTitle = {0, 0, MAIN_WINDOW_WIDTH, TITLE_BAR_HEIGHT};
    InvalidateRect(g_hMainWnd, &rcTitle, FALSE);
    
    HWND hGameWnd = g_games[index].hGameWnd;
    if (hGameWnd && IsWindow(hGameWnd)) {
        if (GetParent(hGameWnd) != g_hMainWnd) {
            SetParent(hGameWnd, g_hMainWnd);
        }
        
        LONG_PTR style = GetWindowLongPtr(hGameWnd, GWL_STYLE);
        style &= ~(WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_POPUP);
        style |= WS_CHILD | WS_CLIPSIBLINGS;
        SetWindowLongPtr(hGameWnd, GWL_STYLE, style);
    }
    
    EndDeferWindowPos(hDWP);
    //  切标签：外壳跟着这个标签的分辨率走（在 ALT+S 里改过尺寸的标签也能对上）
    FitShellToGameSize(hGameWnd);
    LayoutGameWindowInShell(hGameWnd);

    
    if (hGameWnd && IsWindow(hGameWnd)) {
        FocusGameWindow(hGameWnd);
        //  点击标签时按钮默认过程可能稍后把焦点抢回按钮，消息队列空闲后再兜底一次
        PostMessage(g_hMainWnd, WM_APP + 0x123, 0, 0);
    }
    
    InvalidateRect(g_hMainWnd, NULL, TRUE);
    UpdateWindow(g_hMainWnd);
}

//  基准分辨率 = 第 1 个标签（g_games[0]）的游戏窗口客户区尺寸；
//  拿不到（还没嵌窗口）就返回 FALSE。
static BOOL GetBaseGameSize(int* w, int* h) {
    if (!w || !h) return FALSE;
    for (int i = 0; i < g_gameCount; i++) {
        if (!g_games[i].active || !g_games[i].hGameWnd) continue;
        HWND hGameWnd = g_games[i].hGameWnd;
        if (!IsWindow(hGameWnd)) continue;
        if (g_hMainWnd && GetParent(hGameWnd) != g_hMainWnd) continue;
        RECT rcGame;
        if (!GetClientRect(hGameWnd, &rcGame)) continue;
        if (rcGame.right <= 0 || rcGame.bottom <= 0) continue;
        *w = rcGame.right;
        *h = rcGame.bottom;
        return TRUE;
    }
    return FALSE;
}

//  多标签强制统一：把除 except 之外的已嵌入游戏窗口都改成 w×h。
//  子窗口尺寸一变就吃 WM_SIZE，游戏侧 SDL/main 会自己重排 UI。
static void ForceOtherGamesToSize(HWND except, int w, int h) {
    if (w <= 0 || h <= 0) return;
    for (int i = 0; i < g_gameCount; i++) {
        if (!g_games[i].active || !g_games[i].hGameWnd) continue;
        HWND hGameWnd = g_games[i].hGameWnd;
        if (!IsWindow(hGameWnd) || hGameWnd == except) continue;
        if (g_hMainWnd && GetParent(hGameWnd) != g_hMainWnd) continue;
        SetWindowPos(hGameWnd, NULL, 0, 0, w, h,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

//  分辨率跟随：游戏里 ALT+S 系统窗改分辨率只做 SDL_SetWindowSize，
//  外壳是 WS_POPUP 固定尺寸，原实现只在 StartJc 时量一次，之后就固定了，
//  子窗口一大就被裁掉（看起来像"改不了窗口大小"）。
//  这里统一按子窗口真实客户区反算外壳尺寸，再把它摆回画面区。
static void FitShellToGameSize(HWND hGameWnd) {
    if (!hGameWnd || !IsWindow(hGameWnd)) return;
    if (!g_hMainWnd || !IsWindow(g_hMainWnd)) return;
    RECT rcGame;
    if (!GetClientRect(hGameWnd, &rcGame)) return;
    int gw = rcGame.right;
    int gh = rcGame.bottom;
    if (gw < 200 || gh < 120) return;   // 最小化 / 隐藏 / 异常尺寸不跟随
    g_gameW = gw;
    g_gameH = gh;
    g_winWidth  = gw + WIN_MARGIN_X;
    g_winHeight = gh + WIN_MARGIN_Y;
    RECT rcShell;
    GetWindowRect(g_hMainWnd, &rcShell);
    if ((rcShell.right - rcShell.left) == g_winWidth &&
        (rcShell.bottom - rcShell.top)  == g_winHeight) return;
    int left = rcShell.left;
    int top  = rcShell.top;
    RECT rcWork;
    if (SystemParametersInfo(SPI_GETWORKAREA, 0, &rcWork, 0)) {
        if (left + g_winWidth  > rcWork.right)  left = rcWork.right - g_winWidth;
        if (top  + g_winHeight > rcWork.bottom) top  = rcWork.bottom - g_winHeight;
        if (left < rcWork.left) left = rcWork.left;
        if (top  < rcWork.top)  top  = rcWork.top;
    }
    SetWindowPos(g_hMainWnd, NULL, left, top, g_winWidth, g_winHeight,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

//  子窗口（游戏画面）在外壳客户区里居中偏上：左=居中、上=标签栏下沿
static void LayoutGameWindowInShell(HWND hGameWnd) {
    if (!hGameWnd || !IsWindow(hGameWnd)) return;
    if (!g_hMainWnd || !IsWindow(g_hMainWnd)) return;
    RECT rcClient;
    GetClientRect(g_hMainWnd, &rcClient);
    int gameX = (rcClient.right - g_gameW) / 2;
    int gameY = TITLE_BAR_HEIGHT + TAB_HEIGHT + TAB_GAME_SPACING;
    if (gameX < 3) gameX = 3;
    SetWindowPos(hGameWnd, HWND_TOP, gameX, gameY, g_gameW, g_gameH,
                 SWP_FRAMECHANGED | SWP_SHOWWINDOW | SWP_NOACTIVATE);
}

//  定时器回调：当前标签的游戏窗口尺寸变了就让外壳跟上（跨进程收不到 WM_SIZE）
static void SyncActiveGameSize(void) {
    if (!g_isRunning || !g_hMainWnd || !IsWindow(g_hMainWnd)) return;
    if (IsIconic(g_hMainWnd)) return;
    if (g_activeIndex < 0 || g_activeIndex >= g_gameCount) return;
    HWND hGameWnd = g_games[g_activeIndex].hGameWnd;
    if (!hGameWnd || !IsWindow(hGameWnd)) return;
    if (GetParent(hGameWnd) != g_hMainWnd) return;
    if (!IsWindowVisible(hGameWnd)) return;
    RECT rcGame;
    if (!GetClientRect(hGameWnd, &rcGame)) return;
    if (rcGame.right <= 0 || rcGame.bottom <= 0) return;
    if (rcGame.right == g_gameW && rcGame.bottom == g_gameH) return;
    //  任意标签都能改分辨率：以当前激活标签的实际尺寸为准，外壳跟着放大缩小，
    //  其余标签的游戏窗口一并改成同尺寸（统一分辨率）。
    FitShellToGameSize(hGameWnd);
    LayoutGameWindowInShell(hGameWnd);
    ForceOtherGamesToSize(hGameWnd, rcGame.right, rcGame.bottom);
    UpdateAddButtonPosition();
    InvalidateRect(g_hMainWnd, NULL, TRUE);
}

void UpdateTabAppearance(int index) {
    if (index >= 0 && index < g_gameCount) InvalidateRect(g_games[index].hTabBtn, NULL, TRUE);
}

void CloseGameTab(int index)
{
    if (index < 0 || index >= g_gameCount || !g_games[index].active) return;
    if (g_closeBusy) return;                     // 正在等上一个游戏落盘，别插队

    //  第 1 个标签就是外壳宿主进程（外壳窗口建在它的主线程里）。它的游戏一退出，
    //  本进程的游戏循环也就结束了，所以这里不能“连壳带别的标签一起杀”：
    //    1) 只把宿主自己的游戏请出去（它自己存档 → SDL_QUIT → main 返回）；
    //    2) 外壳里剩下的标签整体前移，第 2 个自动补到第 1 个位置；
    //    3) 宿主进程退出游戏后继续跑外壳消息循环（main.cpp 的 JcRunShellLoop），
    //       外壳和剩下的标签照常用。
    if (index == 0 && g_games[0].processId == GetCurrentProcessId()) {
        if (g_gameCount <= 1) {                 //  壳里就剩它一个：整壳退出
            CloseAllGames();
            return;
        }
        if (MessageBox(g_hMainWnd,
                "关闭第 1 个标签的游戏？\n它自己存档退出，其余标签继续在外壳里运行（后面的标签会补到第 1 个位置）。",
                "确认关闭", MB_ICONWARNING | MB_YESNO) != IDYES)
            return;

        HWND hostWnd = g_games[0].hGameWnd;
        { char hb[64]={0}; snprintf(hb,sizeof(hb),"count=%d active=%d", g_gameCount, (int)g_games[0].active); DkTabLog("hostbranch", 0, hostWnd, hb); }
        if (hostWnd && IsWindow(hostWnd)) {
            ShowWindow(hostWnd, SW_HIDE);           //  先藏起来，别盖住补位上来的那个标签
            PostMessage(hostWnd, WM_CLOSE, 0, 0);   //  走它自己的正常退出：存档 → SDL_QUIT
        }
        RemoveGameTab(0);                           //  其余标签前移：第 2 个变成第 1 个
        if (g_hMainWnd && IsWindow(g_hMainWnd)) {
            RearrangeAllTabs();
            InvalidateRect(g_hMainWnd, NULL, TRUE);
        }
        DkTabLog("close-host-keep-shell", 0, hostWnd, "promoted");
        return;
    }

    if (g_pCloseCallbackEx)
        g_pCloseCallbackEx(index, g_games[index].processId, g_games[index].title, "关闭游戏");

    //  子进程（别的标签）：让它自己退出并把存档写完，等不到才强杀；然后只收外壳这边的标签。
    const DWORD pid = g_games[index].processId;
    g_closeBusy = TRUE;
    g_games[index].closing = TRUE;
    RequestGameShutdown(g_games[index].hGameWnd, pid, GAME_EXIT_TIMEOUT_MS);
    g_games[index].closing = FALSE;
    g_closeBusy = FALSE;

    //  等待时的消息泵会让标签数组变样（别的进程自己退出被定时器收掉），
    //  所以按 pid 重新找一次，别拿旧下标去删错标签。
    int cur = -1;
    for (int i = 0; i < g_gameCount; i++)
        if (g_games[i].active && g_games[i].processId == pid) { cur = i; break; }
    if (cur >= 0) RemoveGameTab(cur);

    FlushPendingQuit();
}

//  把第 index 个标签从外壳上收掉：只动外壳自己的 UI，不碰游戏进程
//  （进程已经按“正常退出”走完并结束，窗口由它自己的 SDL_DestroyWindow 销毁）。
void RemoveGameTab(int index)
{
    { char rb[64]={0}; snprintf(rb,sizeof(rb),"count=%d active=%d", g_gameCount, (index>=0&&index<g_gameCount)?(int)g_games[index].active:-1); DkTabLog("tab-remove-in", index, g_hMainWnd, rb); }
    if (index < 0 || index >= g_gameCount || !g_games[index].active) return;

    BOOL wasActive = (g_activeIndex == index);

    if (g_games[index].hTabBtn) {
        if (g_games[index].oldProc) RemoveWindowSubclass(g_games[index].hTabBtn, TabButtonProc, 0);
        DestroyWindow(g_games[index].hTabBtn);
    }
    SafeDeleteBitmap(index);

    g_games[index].active = FALSE;
    g_games[index].hGameWnd = NULL;
    g_games[index].processId = 0;
    g_games[index].closeHover = FALSE;
    g_games[index].closing = FALSE;

    for (int i = index; i < g_gameCount - 1; i++) {
        if (g_games[i].hIconBitmap) SafeDeleteBitmap(i);
        g_games[i] = g_games[i + 1];
        g_games[i].index = i;
        if (g_games[i].hTabBtn) {
            SetWindowLongPtr(g_games[i].hTabBtn, GWLP_ID, (LONG_PTR)(TAB_BTN_ID_START + i));
            SetWindowSubclass(g_games[i].hTabBtn, TabButtonProc, 0, (DWORD_PTR)i);
        }
    }

    memset(&g_games[g_gameCount - 1], 0, sizeof(GameInstance));
    g_gameCount--;

    if (g_gameCount <= 0) {
        //  一个标签都不剩：外壳没事可做，直接关掉。宿主的游戏早退（第 1 个标签
        //  被后面的进程顶替）时，JcRunShellLoop 就是靠这里退出进程的。
        g_activeIndex = -1;
        PostMessage(g_hMainWnd, WM_CLOSE, 0, 0);
    } else if (wasActive) {
        int newIndex = (index < g_gameCount) ? index : g_gameCount - 1;
        g_activeIndex = -1;
        SwitchToTab(newIndex);
    } else if (g_activeIndex > index) {
        g_activeIndex--;
    }

    RearrangeAllTabs();
    { char rb[64]={0}; snprintf(rb,sizeof(rb),"count=%d", g_gameCount); DkTabLog("tab-remove-out", index, g_hMainWnd, rb); }
    { char rb[64]={0}; snprintf(rb,sizeof(rb),"count=%d", g_gameCount); DkTabLog("tab-remove-out", index, g_hMainWnd, rb); }
}

//  游戏进程自己退出（游戏里按 Esc 之类）时，外壳把对应标签收掉，
//  不然会留下一个点不动、也关不掉的“幽灵标签”。
static void ReapDeadGameTabs(void)
{
    if (g_closeBusy) return;                            // 正在走关闭流程，不抢
    const DWORD hostPid = GetCurrentProcessId();
    //  这里不能再假设“0 号就是宿主”：第 1 个标签被关掉后，后面的进程会补到 0 号位。
    //  谁的 pid 是本进程（宿主）就跳过，别的进程死了才收标签。
    for (int i = g_gameCount - 1; i >= 0; i--) {
        if (!g_games[i].active || g_games[i].closing) continue;
        const DWORD pid = g_games[i].processId;
        if (!pid || pid == hostPid) continue;
        if (IsProcessAlive(pid)) continue;
        RemoveGameTab(i);
    }
}

static void FlushPendingQuit(void)
{
    if (!g_quitPending) return;
    g_quitPending = FALSE;
    if (g_hMainWnd && IsWindow(g_hMainWnd)) PostMessage(g_hMainWnd, WM_CLOSE, 0, 0);
}
void RearrangeAllTabs(void) {
    if (!g_hMainWnd || !IsWindow(g_hMainWnd)) return;
    RECT rcCli;
    GetClientRect(g_hMainWnd, &rcCli);
    int clientW = rcCli.right;
    if (clientW < 200) clientW = MAIN_WINDOW_WIDTH;

    int n = 0;
    for (int i = 0; i < g_gameCount; i++) {
        if (g_games[i].active && !g_games[i].detached && g_games[i].hTabBtn) n++;
    }

    //  标签宽度自适应：标签一多就一起缩窄（下限 TAB_FIT_MIN_WIDTH），
    //  保证 8 个标签也排得进标签栏，「+」按钮不会被挤出窗口。
    int tabW = TAB_MIN_WIDTH;
    if (n > 1) {
        int avail = clientW - LEFT_MARGIN - ADD_BTN_WIDTH - TAB_MARGIN * 3 - 4;
        int fit   = (avail - n * TAB_MARGIN) / n;
        if (fit < tabW) tabW = fit;
        if (tabW < TAB_FIT_MIN_WIDTH) tabW = TAB_FIT_MIN_WIDTH;
    }

    int x = LEFT_MARGIN;
    for (int i = 0; i < g_gameCount; i++) {
        if (g_games[i].active && !g_games[i].detached && g_games[i].hTabBtn) {
            SetWindowPos(g_games[i].hTabBtn, NULL, x, TITLE_BAR_HEIGHT, tabW, TAB_HEIGHT, SWP_NOZORDER);
            x += tabW + TAB_MARGIN;
        }
    }
    UpdateAddButtonPosition();
}
BOOL EmbedGameWindow(int index, HWND hGameWnd) {
    if (!hGameWnd || !IsWindow(hGameWnd)) {
        return FALSE;
    }
    
    g_games[index].hGameWnd = hGameWnd;
    DWORD gameThreadId = GetWindowThreadProcessId(hGameWnd, &g_games[index].processId);
    DWORD launcherThreadId = GetCurrentThreadId();
    
    BOOL needAttach = (gameThreadId != launcherThreadId);
    if (needAttach) AttachThreadInput(gameThreadId, launcherThreadId, TRUE);
    
    char originalTitle[256];
    GetWindowText(hGameWnd, originalTitle, sizeof(originalTitle));
    ShowWindow(hGameWnd, SW_HIDE);
    
    LONG_PTR style = GetWindowLongPtr(hGameWnd, GWL_STYLE);
    style &= ~(WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_POPUP);
    style |= WS_CHILD | WS_CLIPSIBLINGS;
    SetWindowLongPtr(hGameWnd, GWL_STYLE, style);
    
    LONG_PTR exStyle = GetWindowLongPtr(hGameWnd, GWL_EXSTYLE);
    exStyle &= ~(WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_DLGMODALFRAME);
    SetWindowLongPtr(hGameWnd, GWL_EXSTYLE, exStyle);
    
    SetParent(hGameWnd, g_hMainWnd);
    
    //  统一分辨率：新标签嵌进来时按当前统一尺寸（g_gameW/g_gameH）摆好
    if (index > 0 && g_gameW > 0 && g_gameH > 0)
        SetWindowPos(hGameWnd, NULL, 0, 0, g_gameW, g_gameH,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    //  按这个游戏窗口自己的真实分辨率校正外壳尺寸，再把它摆到画面区
    FitShellToGameSize(hGameWnd);
    LayoutGameWindowInShell(hGameWnd);
    
    if (needAttach) AttachThreadInput(gameThreadId, launcherThreadId, FALSE);
    
    if (strlen(originalTitle) > 0 && strlen(originalTitle) < 60) {
        strncpy(g_games[index].title, originalTitle, 63);
        g_games[index].title[63] = '\0';
        SetWindowText(g_games[index].hTabBtn, g_games[index].title);
    }
    
    return TRUE;
}


// ===== helpers for tab drag-out / detach & merge =====
static void DkTabLog(const char* tag, int index, HWND hw, const char* extra)
{
#ifdef GDXY2_RELEASE
    // 发行版：不生成 dk_tabs.log（参数只为保持调用点不变）
    (void)tag; (void)index; (void)hw; (void)extra;
    return;
#else
    FILE* fp = fopen("dk_tabs.log", "a");
    if (!fp) return;
    DWORD pid = (index >= 0 && index < g_gameCount) ? g_games[index].processId : 0;
    fprintf(fp, "[%lu] %s index=%d pid=%lu hwnd=%p %s\n",
            (unsigned long)GetTickCount(), tag, index, (unsigned long)pid,
            (void*)hw, extra ? extra : "");
    fclose(fp);
#endif
}

static BOOL RecreateTabButton(int index)
{
    if (index < 0 || index >= g_gameCount) return FALSE;
    if (g_games[index].hTabBtn && IsWindow(g_games[index].hTabBtn)) return TRUE;
    g_games[index].hTabBtn = CreateWindow("BUTTON", g_games[index].title,
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | BS_PUSHBUTTON,
        LEFT_MARGIN, TITLE_BAR_HEIGHT, TAB_MIN_WIDTH, TAB_HEIGHT,
        g_hMainWnd, (HMENU)(INT_PTR)(TAB_BTN_ID_START + index), g_hInstance, NULL);
    if (!g_games[index].hTabBtn) return FALSE;
    SendMessage(g_games[index].hTabBtn, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    SetWindowSubclass(g_games[index].hTabBtn, TabButtonProc, 0, (DWORD_PTR)index);
    return TRUE;
}

// Tear the embedded game window out of the shell and turn it into a stand-alone
// top-level window. The tab button is destroyed, the GameInstance stays in the
// array (index/pid/title kept) marked detached.
static void DetachGameTab(int index, BOOL atCursor)
{
    if (index < 0 || index >= g_gameCount) return;
    if (g_closeBusy) return;
    //  单标签保护：壳里只剩一个标签时不允许分离，否则主窗口会变成空壳。
    if (ShellTabCount() <= 1) {
        DkTabLog("detach-blocked-single-tab", index, g_games[index].hGameWnd, "");
        return;
    }
    GameInstance* g = &g_games[index];
    HWND hw = g->hGameWnd;
    if (!hw || !IsWindow(hw) || g->detached) return;

    RECT rcWin, rcCli;
    GetWindowRect(hw, &rcWin);
    GetClientRect(hw, &rcCli);
    int cw = rcCli.right  > 0 ? rcCli.right  : (g_gameW > 0 ? g_gameW : 640);
    int ch = rcCli.bottom > 0 ? rcCli.bottom : (g_gameH > 0 ? g_gameH : 480);

    POINT cur;
    if (atCursor) {
        cur = g_tabDragPoint;          // updated from WM_MOUSEMOVE lParam
        if (cur.x == 0 && cur.y == 0) GetCursorPos(&cur);
    } else {
        GetCursorPos(&cur);
    }

    DWORD gameTid = GetWindowThreadProcessId(hw, NULL);
    DWORD myTid   = GetCurrentThreadId();
    BOOL needAttach = (gameTid != myTid);
    if (needAttach) AttachThreadInput(gameTid, myTid, TRUE);

    ShowWindow(hw, SW_HIDE);

    LONG_PTR style = GetWindowLongPtr(hw, GWL_STYLE);
    style &= ~(WS_CHILD | WS_CLIPSIBLINGS);
    style |= WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_THICKFRAME | WS_CLIPCHILDREN;
    SetWindowLongPtr(hw, GWL_STYLE, style);

    LONG_PTR exStyle = GetWindowLongPtr(hw, GWL_EXSTYLE);
    exStyle &= ~(WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_DLGMODALFRAME | WS_EX_TOOLWINDOW);
    exStyle |= WS_EX_APPWINDOW;
    SetWindowLongPtr(hw, GWL_EXSTYLE, exStyle);

    RECT rcAdj = { 0, 0, cw, ch };
    AdjustWindowRectEx(&rcAdj, (DWORD)style, FALSE, (DWORD)exStyle);
    int winW = rcAdj.right - rcAdj.left;
    int winH = rcAdj.bottom - rcAdj.top;
    if (winW < 200) winW = cw;
    if (winH < 120) winH = ch;

    // cursor offset inside the window: keep the same grab point while dragging
    if (atCursor && (rcWin.right - rcWin.left) > 0 && (rcWin.bottom - rcWin.top) > 0) {
        g_tabDragGrab.x = cur.x - rcWin.left;
        g_tabDragGrab.y = cur.y - rcWin.top;
    } else {
        g_tabDragGrab.x = winW / 2;
        g_tabDragGrab.y = 18;
    }
    if (g_tabDragGrab.x < 8) g_tabDragGrab.x = 8;
    if (g_tabDragGrab.y < 8) g_tabDragGrab.y = 18;
    if (g_tabDragGrab.x > winW - 8) g_tabDragGrab.x = winW - 8;
    if (g_tabDragGrab.y > winH - 8) g_tabDragGrab.y = 18;

    SetParent(hw, NULL);
    int left = cur.x - g_tabDragGrab.x;
    int top  = cur.y - g_tabDragGrab.y;
    if (!atCursor) {
        // menu / auto detach: keep the window inside the work area
        RECT rcWork;
        if (SystemParametersInfo(SPI_GETWORKAREA, 0, &rcWork, 0)) {
            if (left < rcWork.left) left = rcWork.left;
            if (top  < rcWork.top)  top  = rcWork.top;
            if (left + winW > rcWork.right)  left = rcWork.right - winW;
            if (top  + winH > rcWork.bottom) top  = rcWork.bottom - winH;
            if (left < rcWork.left) left = rcWork.left;
            if (top  < rcWork.top)  top  = rcWork.top;
        }
    }
    SetWindowPos(hw, HWND_TOP, left, top,
                 winW, winH, SWP_FRAMECHANGED | SWP_SHOWWINDOW | SWP_NOACTIVATE);

    if (needAttach) AttachThreadInput(gameTid, myTid, FALSE);

    ShowWindow(hw, SW_SHOW);
    //  SDL 默认会在失焦时自己最小化窗口（拖成独立窗口那一刻必然失焦），
    //  先把已经被最小化的恢复出来，否则看起来就是"没画面、藏在后台"。
    if (IsIconic(hw)) ShowWindow(hw, SW_RESTORE);
    if (!atCursor) KeepDetachedWindowClearOfShell(hw);
    if (!atCursor) RaiseWindowAboveShell(hw);
    // own title bar: show the character name instead of SDL's default title
    if (g->title[0]) SetWindowTextA(hw, g->title);

    g->detached = TRUE;

    if (g->hTabBtn) {
        RemoveWindowSubclass(g->hTabBtn, TabButtonProc, 0);
        DestroyWindow(g->hTabBtn);
        g->hTabBtn = NULL;
    }

    //  这个窗口要是还挂在别的标签上（重复标签），一并收掉，
    //  否则拖出去以后外壳里会剩一个点不开的空标签。
    //  收掉别的标签会让下标整体前移，收完按窗口句柄把自己重新定位回来。
    DedupeGameTabs(index);
    {
        int keep = FindTabIndexByWindow(hw, -1);
        if (keep >= 0) index = keep;
    }

    if (g_activeIndex == index) {
        g_activeIndex = -1;
        for (int i = 0; i < g_gameCount; i++) {
            if (i == index) continue;
            if (g_games[i].active && !g_games[i].detached &&
                g_games[i].hGameWnd && IsWindow(g_games[i].hGameWnd)) {
                SwitchToTab(i);
                break;
            }
        }
    }

    g_lastMergeGuardTick[index] = GetTickCount();
    GetWindowRect(hw, &g_detachRect[index]);
    SweepOrphanTabButtons();
    RearrangeAllTabs();
    InvalidateRect(g_hMainWnd, NULL, TRUE);
    UpdateWindow(g_hMainWnd);
    DkTabLog("detach", index, hw, atCursor ? "drag" : "menu");
}

// Put a detached window back into the shell as a tab.
static void AttachGameTab(int index)
{
    if (index < 0 || index >= g_gameCount) return;
    if (g_closeBusy) return;
    if (!g_hMainWnd || !IsWindow(g_hMainWnd)) return;
    GameInstance* g = &g_games[index];
    HWND hw = g->hGameWnd;
    if (!hw || !IsWindow(hw) || !g->detached) return;

    RECT rcCli;
    GetClientRect(hw, &rcCli);
    int cw = g_gameW > 0 ? g_gameW : (rcCli.right  > 0 ? rcCli.right  : 640);
    int ch = g_gameH > 0 ? g_gameH : (rcCli.bottom > 0 ? rcCli.bottom : 480);

    DWORD gameTid = GetWindowThreadProcessId(hw, NULL);
    DWORD myTid   = GetCurrentThreadId();
    BOOL needAttach = (gameTid != myTid);
    if (needAttach) AttachThreadInput(gameTid, myTid, TRUE);

    ShowWindow(hw, SW_HIDE);

    LONG_PTR style = GetWindowLongPtr(hw, GWL_STYLE);
    style &= ~(WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU);
    style |= WS_CHILD | WS_CLIPSIBLINGS;
    SetWindowLongPtr(hw, GWL_STYLE, style);

    LONG_PTR exStyle = GetWindowLongPtr(hw, GWL_EXSTYLE);
    exStyle &= ~(WS_EX_APPWINDOW | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_DLGMODALFRAME);
    SetWindowLongPtr(hw, GWL_EXSTYLE, exStyle);

    SetParent(hw, g_hMainWnd);
    SetWindowPos(hw, NULL, 0, 0, cw, ch,
                 SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);

    if (needAttach) AttachThreadInput(gameTid, myTid, FALSE);

    g->detached = FALSE;
    g_lastMergeGuardTick[index] = GetTickCount();

    if (!RecreateTabButton(index)) {
        DkTabLog("attach-no-tab", index, hw, "");
        return;
    }
    RearrangeAllTabs();
    g_activeIndex = -1;
    SwitchToTab(index);
    InvalidateRect(g_hMainWnd, NULL, TRUE);
    DkTabLog("attach", index, hw, "");
}

// Poll (every 500ms, TIMER_FIT_SHELL) whether a detached window's title bar was
// dragged onto the shell tab strip; only then merge it back into a tab.
static void CheckDetachedWindowMerge(void)
{
    if (!g_isRunning || !g_hMainWnd || !IsWindow(g_hMainWnd)) return;
    if (g_closeBusy) return;
    if (GetAsyncKeyState(VK_LBUTTON) & 0x8000) return;   // still dragging
    for (int i = 0; i < g_gameCount; i++) {
        GameInstance* g = &g_games[i];
        if (!g->active || !g->detached) continue;
        HWND hw = g->hGameWnd;
        if (!hw || !IsWindow(hw) || IsIconic(hw)) continue;
        if (GetTickCount() - g_lastMergeGuardTick[i] < 800) continue;
        RECT rc;
        if (!GetWindowRect(hw, &rc)) continue;
        // menu detach keeps the window where it was: do not swallow it back
        // until the user actually moved the window towards the shell
        if (rc.left == g_detachRect[i].left && rc.top == g_detachRect[i].top)
            continue;
        //  标题栏真的压到标签栏上才并回；只是把窗口挪到外壳旁边不并
        if (WindowTitleOverTabStrip(hw)) {
            AttachGameTab(i);
            break;
        }
    }
}

// Self test hook: GDXY2_AUTODETACH=1
//   +3s detach tab #2, +2s dump its window state, +2s attach it back to the shell.
static void AutoTestDetachMerge(void)
{
    static int   stage = -1;
    static DWORD t0 = 0;
    if (!getenv("GDXY2_AUTODETACH")) return;
    DWORD now = GetTickCount();
    if (stage < 0) { stage = 0; t0 = now; DkTabLog("auto-start", -1, NULL, ""); return; }
    if (stage == 0) {
        if (g_gameCount > 1 && now - t0 > 3000) {      // wait for the 2nd tab
            DkTabLog("auto-detach-begin", 1, g_games[1].hGameWnd, "");
            DetachGameTab(1, FALSE);
            stage = 1; t0 = now;
        }
    } else if (stage == 1 && now - t0 > 6000) {
        if (g_gameCount > 1 && g_games[1].hGameWnd) {
            HWND hw = g_games[1].hGameWnd;
            RECT rc;
            GetWindowRect(hw, &rc);
            char buf[300];
            snprintf(buf, sizeof(buf),
                     "detached=%d parent=%p style=%08lX rect=%ld,%ld,%ld,%ld",
                     g_games[1].detached ? 1 : 0, (void*)GetParent(hw),
                     (unsigned long)GetWindowLongPtr(hw, GWL_STYLE),
                     rc.left, rc.top, rc.right, rc.bottom);
            DkTabLog("auto-check", 1, hw, buf);
        }
        stage = 2; t0 = now;
    } else if (stage == 2 && now - t0 > 6000) {
        if (g_gameCount > 1 && g_games[1].detached && g_games[1].hGameWnd) {
            // simulate the user dragging the detached window back over the shell
            RECT rcShell, rcWin;
            GetWindowRect(g_hMainWnd, &rcShell);
            GetWindowRect(g_games[1].hGameWnd, &rcWin);
            int w = rcWin.right - rcWin.left, h = rcWin.bottom - rcWin.top;
            int x = (rcShell.left + rcShell.right) / 2 - w / 2;
            int y = (rcShell.top + rcShell.bottom) / 2 - h / 2;
            SetWindowPos(g_games[1].hGameWnd, HWND_TOP, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
            DkTabLog("auto-move-to-shell", 1, g_games[1].hGameWnd, "");
        }
        stage = 3; t0 = now;
    } else if (stage == 3 && now - t0 > 3000) {
        if (g_gameCount > 1 && g_games[1].hGameWnd) {
            char buf[200];
            snprintf(buf, sizeof(buf), "detached=%d parent=%p", g_games[1].detached ? 1 : 0,
                     (void*)GetParent(g_games[1].hGameWnd));
            DkTabLog("auto-final", 1, g_games[1].hGameWnd, buf);
        }
        stage = 4; t0 = now;
    }
}


static void OnAddNewGameImpl(HWND hWnd) {
    if (g_gameCount >= MAX_GAMES) {
        MessageBox(hWnd, "最多支持8个游戏窗口", "提示", MB_OK);
        return;
    }
    
    char gameDir[MAX_PATH] = {0};
    if (strlen(g_firstGameDir) > 0) {
        strcpy(gameDir, g_firstGameDir);
    } else if (g_gameCount > 0 && g_games[0].hGameWnd) {
        if (!GetGameDirectoryFromWindow(g_games[0].hGameWnd, gameDir, MAX_PATH)) {
            GetModuleFileName(g_hInstance, gameDir, MAX_PATH);
            char* lastSlash = strrchr(gameDir, '\\');
            if (lastSlash) *lastSlash = '\0';
        }
    } else {
        GetModuleFileName(g_hInstance, gameDir, MAX_PATH);
        char* lastSlash = strrchr(gameDir, '\\');
        if (lastSlash) *lastSlash = '\0';
    }
    
    HWND hNewWnd = NULL;
    if (!LaunchGameProcess(gameDir, &hNewWnd)) {
        MessageBox(hWnd, "无法启动游戏进程", "错误", MB_OK);
        return;
    }
    
    Sleep(500);

    //  这段时间里子进程自己的 WM_ADD_REMOTE_GAME 可能已经被派发处理掉，
    //  它已经把窗口并成标签了；此时再建一个标签就是同一个窗口两个标签，
    //  拖走其中一个，另一个就留在外壳里点不开。先按窗口/进程查一遍。
    {
        int existIndex = FindTabIndexByWindow(hNewWnd, -1);
        if (existIndex < 0) {
            DWORD newPid = 0;
            GetWindowThreadProcessId(hNewWnd, &newPid);
            existIndex = FindTabIndexByProcess(newPid, -1);
        }
        if (existIndex >= 0) {
            g_games[existIndex].detached = FALSE;
            SwitchToTab(existIndex);
            RearrangeAllTabs();
            DkTabLog("add-already-tabbed", existIndex, hNewWnd, "");
            return;
        }
    }

    //  先把下标占住：EmbedGameWindow 里会抽一次消息，子进程的 WM_COPYDATA 可能
    //  在这期间插进来并标签；不先占位的话它会抢用同一个下标，外壳里就会多出一个
    //  谁也认领不了的空槽（看着就是一个关不掉的残留标签）。
    int slotIdx = g_gameCount;
    g_gameCount++;

    if (!CreateGameTab(slotIdx)) {
        g_gameCount--;
        MessageBox(hWnd, "创建标签失败", "错误", MB_OK);
        return;
    }

    if (!EmbedGameWindow(slotIdx, hNewWnd)) {
        if (g_games[slotIdx].hTabBtn) {
            RemoveWindowSubclass(g_games[slotIdx].hTabBtn, TabButtonProc, 0);
            DestroyWindow(g_games[slotIdx].hTabBtn);
            g_games[slotIdx].hTabBtn = NULL;
        }
        memset(&g_games[slotIdx], 0, sizeof(GameInstance));
        g_gameCount--;
        MessageBox(hWnd, "嵌入游戏窗口失败", "错误", MB_OK);
        return;
    }

    UpdateAddButtonPosition();

    //  子进程可能已经把自己并成了标签（同一个窗口 / 同一个进程），这时新建的这格
    //  是重复的：撤掉它，只留子进程并进来的那个。
    {
        DWORD newPid = g_games[slotIdx].processId;
        int dup = FindTabIndexByWindow(hNewWnd, slotIdx);
        if (dup < 0) dup = FindTabIndexByProcess(newPid, slotIdx);
        if (dup >= 0) {
            RemoveGameTab(slotIdx);
            int keep = FindTabIndexByWindow(hNewWnd, -1);
            if (keep < 0) keep = FindTabIndexByProcess(newPid, -1);
            if (keep >= 0) {
                g_games[keep].detached = FALSE;
                SwitchToTab(keep);
            }
            RearrangeAllTabs();
            if (g_hMainWnd) InvalidateRect(g_hMainWnd, NULL, TRUE);
            DkTabLog("add-dup-rollback", keep, hNewWnd, "");
            return;
        }
    }

    SwitchToTab(slotIdx);
    //  「+」这条路和子进程的 WM_COPYDATA 会各建一个标签，先查重再显示
    if (g_gameCount > 1) DedupeGameTabs(slotIdx);
    DkTabLog("add-tab", slotIdx, g_games[slotIdx].hGameWnd, "");
}

//  「+」这条路上（LaunchGameProcess 里 Sleep、子进程 WM_COPYDATA 回流）会把消息
//  再抽一次，导致 OnAddNewGame 重入、同一个下标被建两次按钮。这里加个闸。
void OnAddNewGame(HWND hWnd) {
    static BOOL s_addingGame = FALSE;
    if (s_addingGame) {
        DkTabLog("add-reentry-blocked", -1, hWnd, "");
        return;
    }
    s_addingGame = TRUE;
    OnAddNewGameImpl(hWnd);
    s_addingGame = FALSE;
}

void OnMenuButtonClick(HWND hWnd) {
    // 多开开关：菜单项文字按 gdxy2.ini 当前 [Launcher] Enable 显示（关闭多开 / 开启多开），
    //   点一下就把新值写回 ini，下次启动客户端生效（当前这个外壳进程不受影响）。
    int launcherEn = 1;
    IniConfig::ReadInt("gdxy2.ini", "Launcher", "Enable", &launcherEn);

    HMENU hMenu = CreatePopupMenu();
    AppendMenu(hMenu, MF_STRING, 1, launcherEn ? "关闭多开" : "开启多开");
    AppendMenu(hMenu, MF_STRING, 4, "自动登录");
    AppendMenu(hMenu, MF_STRING, 2, "关于");
    AppendMenu(hMenu, MF_STRING, 5, "合并已分离窗口");
    AppendMenu(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenu(hMenu, MF_STRING, 3, "退出");

    RECT rc;
    GetWindowRect(g_hBtnMenu, &rc);

    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN,
                            rc.left, rc.bottom, 0, hWnd, NULL);
    DestroyMenu(hMenu);


    switch (cmd) {
        case 1: { // 关闭多开 / 开启多开 → д gdxy2.ini 的 [Launcher] Enable（不再写已废弃的 [Setting] 多开）
            const int next = launcherEn ? 0 : 1;
            if (IniConfig::SetInt("gdxy2.ini", "Launcher", "Enable", next))
                MessageBox(hWnd, next ? "已开启多开（gdxy2.ini [Launcher] Enable = 1），重启客户端生效"
                                      : "已关闭多开（gdxy2.ini [Launcher] Enable = 0），重启客户端生效",
                           "提示", MB_OK);
            else
                MessageBox(hWnd, "写入 gdxy2.ini 失败：文件只读或被占用", "提示", MB_OK);
            break;
        }
        case 2: // 关于
            MessageBox(hWnd, "踏雪多开器 v1.0", "关于", MB_OK);
            break;
        case 5:   // merge all detached windows back into tabs
            for (int i = 0; i < g_gameCount; i++)
                if (g_games[i].active && g_games[i].detached) AttachGameTab(i);
            break;
        case 3: // 退出
            PostMessage(hWnd, WM_CLOSE, 0, 0);
            break;
        case 4: { // 自动登录
            // char buf[256];
            // sprintf(buf, "g_gameCount = %d", g_gameCount);
            // MessageBox(hWnd, buf, "提示", MB_OK);
            
            // 增加安全边界检查
            if (g_gameCount <= 0) {
                MessageBox(hWnd, "当前没有游戏窗口", "提示", MB_OK);
                break;
            }
            
            if (g_activeIndex < 0 || g_activeIndex >= MAX_GAMES) {
                char buf[256];
                sprintf(buf, "g_activeIndex 异常: %d (有效范围 0-%d)", g_activeIndex, MAX_GAMES - 1);
                MessageBox(hWnd, buf, "调试", MB_OK);
                break;
            }
            
            if (g_activeIndex >= g_gameCount) {
                char buf[256];
                sprintf(buf, "g_activeIndex=%d 超出 g_gameCount=%d", g_activeIndex, g_gameCount);
                MessageBox(hWnd, buf, "调试", MB_OK);
                break;
            }
            
            if (!g_games[g_activeIndex].active) {
                MessageBox(hWnd, "当前标签未激活", "提示", MB_OK);
                break;
            }
            
            if (g_pAutoLoginCallback) {
                g_pAutoLoginCallback(
                    g_activeIndex,
                    g_games[g_activeIndex].processId,
                    g_games[g_activeIndex].title
                );
            } else {
                MessageBox(hWnd, "未设置自动登录回调函数", "提示", MB_OK);
            }
            break;
        }
    }
}

static HWND FindLauncherMainWindow(void) {
    HWND hWnd = NULL;
    while ((hWnd = FindWindowEx(NULL, hWnd, "Jcxy", NULL)) != NULL) {
        if (IsWindowVisible(hWnd)) return hWnd;
    }
    return NULL;
}

static int UpdateTabInfoByProcessId(DWORD processId, const char* title, const char* iconPath) {
    if (!title || !title[0] || !g_isRunning || !g_hMainWnd) return 0;
    
    char finalIconPath[MAX_PATH] = {0};
    if (iconPath && iconPath[0]) {
        strncpy(finalIconPath, iconPath, MAX_PATH - 1);
    } else {
        char defaultPath[MAX_PATH];
        FindDefaultIconPath(finalIconPath, MAX_PATH);   // assets\loge.ico 优先
    }
    
    for (int i = 0; i < g_gameCount; i++) {
        if (g_games[i].active && g_games[i].processId == processId) {
            strncpy(g_games[i].title, title, sizeof(g_games[i].title) - 1);
            g_games[i].title[sizeof(g_games[i].title) - 1] = '\0';
            
            if (g_games[i].hIconBitmap) SafeDeleteBitmap(i);
            
            if (iconPath && strcmp(iconPath, ICON_NONE) == 0) {
                //  "NONE"：清空标签图标（登录页/创建角色页还没主角头像）
                g_games[i].iconPath[0] = '\0';
                g_games[i].iconWidth = 0;
                g_games[i].iconHeight = 0;
                if (g_games[i].hTabBtn && IsWindow(g_games[i].hTabBtn)) {
                    SetWindowText(g_games[i].hTabBtn, g_games[i].title);
                    InvalidateRect(g_games[i].hTabBtn, NULL, TRUE);
                    RearrangeAllTabs();
                }
                return 1;
            }
            
            strncpy(g_games[i].iconPath, finalIconPath, sizeof(g_games[i].iconPath) - 1);
            g_games[i].hIconBitmap = LoadTabIcon(finalIconPath, &g_games[i].iconWidth, &g_games[i].iconHeight);
            
            if (!g_games[i].hIconBitmap && iconPath)
                g_games[i].hIconBitmap = LoadTabIcon(finalIconPath, &g_games[i].iconWidth, &g_games[i].iconHeight);
            
            if (g_games[i].hTabBtn && IsWindow(g_games[i].hTabBtn)) {
                SetWindowText(g_games[i].hTabBtn, g_games[i].title);
                InvalidateRect(g_games[i].hTabBtn, NULL, TRUE);
                RearrangeAllTabs();
            }
            return 1;
        }
    }
    return 0;
}

static int UpdateTabColorByProcessId(DWORD processId, int colorType) {
    if (!g_isRunning || !g_hMainWnd) return 0;

    if (g_activeIndex >= 0 && g_activeIndex < g_gameCount) {
        if (g_games[g_activeIndex].active &&
            g_games[g_activeIndex].processId == processId) {
            if (colorType == 0) {
                // 激活的标签退出战斗也必须清标记，否则切走后还残留战斗色
                g_games[g_activeIndex].useCustomColor = FALSE;
                InvalidateRect(g_games[g_activeIndex].hTabBtn, NULL, TRUE);
                return 1;
            }
            // 激活的标签进战斗不改颜色（原逻辑）
            return 0;
        }
    }

    for (int i = 0; i < g_gameCount; i++) {
        if (g_games[i].active && g_games[i].processId == processId) {
            if (colorType == 0) {
                g_games[i].useCustomColor = FALSE;
            } else {
                g_games[i].useCustomColor = TRUE;
                g_games[i].customColor = GetColorByType(colorType);
            }
            
            if (g_games[i].hTabBtn && IsWindow(g_games[i].hTabBtn)) {
                InvalidateRect(g_games[i].hTabBtn, NULL, TRUE);
            }
            return 1;
        }
    }
    return 0;
}

//  gdxy2.ini [Launcher] StartMerge：
//    缺省 1 = 手动多开的客户端也直接并成标签（缺一个就补一个，最多 8 个）；
//    0 = 手动启动的客户端保持独立窗口，不并标签。
static BOOL StartupMergeEnabled(void)
{
    int v = 1;
    if (!IniConfig::ReadInt("gdxy2.ini", "Launcher", "StartMerge", &v)) return TRUE;
    return v ? TRUE : FALSE;
}

//  本进程是不是外壳用「+」拉起来的（外壳启动子进程时带 --tab 参数）。
//  只有这种进程才自动并成标签；用户自己双击开的客户端保持独立窗口。
static BOOL IsTabLaunchRequested(void)
{
    const char* cmd = GetCommandLineA();
    if (!cmd || !cmd[0]) return FALSE;
    return strstr(cmd, "--tab") ? TRUE : FALSE;
}

//  宿主进程的“外壳独跑”模式：它自己的游戏已经退出（存档/世界同步都做完），
//  但外壳里还有别的游戏标签在跑，进程不能就这么结束 —— 一旦结束，外壳窗口
//  跟着消失，别的标签也就全没了。
//  这里接着跑外壳消息循环，直到用户把外壳关掉。
//  返回 0 = 外壳已经关闭，调用方可以正常返回退出进程。
__declspec(dllexport) int JcRunShellLoop(void)
{
    if (!g_hMainWnd || !IsWindow(g_hMainWnd)) return 0;
    if (g_gameCount <= 0) {                     //  壳里一个标签都不剩：直接关壳
        DestroyWindow(g_hMainWnd);
        return 0;
    }
    DkTabLog("host-shell-only", -1, g_hMainWnd, "run");
    MSG msg;
    DWORD lastTickLog = GetTickCount();
    while (g_hMainWnd && IsWindow(g_hMainWnd))
    {
        if (GetTickCount() - lastTickLog > 5000) {
            lastTickLog = GetTickCount();
            char tb[64] = {0};
            snprintf(tb, sizeof(tb), "tabs=%d busy=%d quit=%d", g_gameCount, (int)g_closeBusy, (int)g_quitPending);
            DkTabLog("shell-loop-tick", -1, g_hMainWnd, tb);
        }
        if (g_gameCount <= 0) {                 //  壳里最后一个标签也没了：收尾关壳
            DkTabLog("shell-loop-empty-destroy", -1, g_hMainWnd, "");
            DestroyWindow(g_hMainWnd);
            break;
        }
        if (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
            //  SDL 退出时可能留下 WM_QUIT，不能让它把外壳一起带走
            if (msg.message == WM_QUIT) continue;
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        } else {
            MsgWaitForMultipleObjects(0, NULL, FALSE, 20, QS_ALLINPUT);
        }
    }
    return 0;
}
__declspec(dllexport) int StartJc(const char* gameDir, HWND hGameWnd) {
    // Only ONE shell may exist per desktop session. If a shell is already running,
    // hand this client's window over to it as a new tab (or, if that fails, let the
    // caller show its own plain window) - never create a second shell.
    if (IsLauncherRunning()) {
        //  「+」拉起来的进程（带 --tab）一定并成标签；手动多开的客户端只有
        //  ini 里 StartMerge=1 才会被合并，否则自己亮一个独立窗口。
        if ((IsTabLaunchRequested() || StartupMergeEnabled()) &&
            hGameWnd && IsWindow(hGameWnd) &&
            RequestRemoteAddGameTab(hGameWnd)) {
            DkTabLog("tab-launch", -1, hGameWnd, "");
            return 1;
        }
        DkTabLog("standalone-client", -1, hGameWnd, IsTabLaunchRequested() ? "tab-launch-failed" : "manual-launch");
        return 0;
    }
    
    if (gameDir && gameDir[0] && !g_firstGameDir[0])
        strncpy(g_firstGameDir, gameDir, MAX_PATH - 1);
    
    if (g_isRunning && g_hMainWnd && IsWindow(g_hMainWnd)) {
        if (g_gameCount >= MAX_GAMES) return 0;
        if (hGameWnd && IsWindow(hGameWnd)) {
            if (CreateGameTab(g_gameCount) && EmbedGameWindow(g_gameCount, hGameWnd)) {
                g_gameCount++;
                UpdateAddButtonPosition();
                SwitchToTab(g_gameCount - 1);
                return 1;
            }
            return 0;
        } else {
            OnAddNewGame(g_hMainWnd);
            return 1;
        }
    }
    
    if (!CreateLauncherMutex()) {
        return 0;
    }
    g_isLauncher = TRUE;
    CreateSharedMemory();
    g_hKeyboardHook = SetWindowsHookEx(WH_KEYBOARD_LL, KeyboardHookProc, g_hInstance, 0);
    GdiplusStartupInput input;
    GdiplusStartupOutput output;
    ULONG_PTR token;
    memset(&input, 0, sizeof(input));
    input.GdiplusVersion = 1;
    GdiplusStartup(&token, &input, &output);
    WNDCLASSEX wc = {0};
    wc.cbSize = sizeof(WNDCLASSEX);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = g_hInstance;
    wc.lpszClassName = "Jcxy";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    
    if (!RegisterClassEx(&wc)) {
        return 0;
    }
    
    // 真实游戏画面尺寸：外壳按「游戏宽+8 / 游戏高+61」自适应，
    //   游戏本身按它现在的尺寸塞进去，不缩不放（保证画面是正常尺寸）
    if (hGameWnd && IsWindow(hGameWnd)) {
        RECT rcGame;
        if (GetClientRect(hGameWnd, &rcGame) && rcGame.right > 0 && rcGame.bottom > 0) {
            g_gameW = rcGame.right;
            g_gameH = rcGame.bottom;
        }
    }
    g_winWidth  = g_gameW + WIN_MARGIN_X;
    g_winHeight = g_gameH + WIN_MARGIN_Y;
    
    int screenWidth = GetSystemMetrics(SM_CXSCREEN);
    int screenHeight = GetSystemMetrics(SM_CYSCREEN);
    
    g_hMainWnd = CreateWindowEx(
        WS_EX_APPWINDOW | WS_EX_CONTROLPARENT,
        "Jcxy",
        "大话西游2多开器",
        WS_POPUP | WS_MINIMIZEBOX | WS_CLIPCHILDREN,   // 隐藏创建，首帧就绪后由 JcRevealLauncher 显示
        (screenWidth - MAIN_WINDOW_WIDTH) / 2,
        (screenHeight - MAIN_WINDOW_HEIGHT) / 2,
        MAIN_WINDOW_WIDTH, MAIN_WINDOW_HEIGHT,
        NULL, NULL, g_hInstance, NULL);
    
    if (!g_hMainWnd) {
        return 0;
    }
    
    
    g_hBrushBg = CreateSolidBrush(COLOR_BG_LIGHT);
    g_hBrushNormal = CreateSolidBrush(COLOR_BG_NORMAL);
    g_hBrushHover = CreateSolidBrush(COLOR_BG_HOVER);
    g_hBrushActive = CreateSolidBrush(COLOR_BG_ACTIVE);
    g_hBrushTitleBar = CreateSolidBrush(COLOR_BG_TITLE);
    g_hBrushTabBar = CreateSolidBrush(COLOR_BG_TABBAR);
    
    g_hFontNormal = CreateFont(14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, "Microsoft YaHei");
    
    g_hFontBold = CreateFont(14, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, "Microsoft YaHei");
    
    LoadTitleIcon();
    ApplyLauncherWindowIcon();   // 任务栏 / Alt-Tab 图标也用同一份 ico
    LoadAddButtonImages();
    
    CreateMenuButton();
    CreateAddButton();
    
    //  分辨率跟随：跨进程收不到子窗口的 WM_SIZE，用 500ms 定时器轮询
    SetTimer(g_hMainWnd, TIMER_FIT_SHELL, 500, NULL);
    
    if (hGameWnd && IsWindow(hGameWnd)) {
        if (CreateGameTab(0) && EmbedGameWindow(0, hGameWnd)) {
            g_gameCount++;
            UpdateAddButtonPosition();
            SwitchToTab(0);
        }
    }
    
    g_isRunning = TRUE;
    return 1;
}

__declspec(dllexport) int SetName(const char* title, const char* iconPath) {
    if (!title || !title[0]) return 0;
    const BYTE* pixelData = NULL;
    int memWidth = 0, memHeight = 0;
    char fullIconPath[MAX_PATH] = {0};
    BOOL isMemoryTexture = FALSE;
    //  清空图标：iconPath == "NONE"（没有主角头像时用），此时不解析任何图片路径
    BOOL clearIcon = (iconPath && strcmp(iconPath, ICON_NONE) == 0);
    
    if (!clearIcon && iconPath && iconPath[0]) {
        if (strncmp(iconPath, MEM_PREFIX, 4) == 0) {
            //  指针先读进 long long（"%lld" 是 8 字节），再缩成 intptr_t：
            //  32 位下直接往 intptr_t* 里写 %lld 会踩栈，导致 MEM: 被误判成文件路径。
            long long ptr64 = 0;
            if (sscanf(iconPath + 4, "%lld:%d:%d", &ptr64, &memWidth, &memHeight) == 3) {
                intptr_t ptr = (intptr_t)ptr64;
                if (ptr > 0 && memWidth > 0 && memHeight > 0) {
                    pixelData = (const BYTE*)ptr;
                    isMemoryTexture = TRUE;
                }
            }
        }
        if (!isMemoryTexture) {
            char modulePath[MAX_PATH];
            GetModuleFileName(g_hInstance, modulePath, MAX_PATH);
            char* lastSlash = strrchr(modulePath, '\\');
            if (lastSlash) {
                *(lastSlash + 1) = '\0';
            } else {
                strcpy(modulePath, ".\\");
            }
            if (strchr(iconPath, '\\') || strchr(iconPath, '/')) {
                strncpy(fullIconPath, iconPath, MAX_PATH - 1);
            } else {
                snprintf(fullIconPath, sizeof(fullIconPath), "%s..\\Data\\%s", modulePath, iconPath);
            }
            if (GetFileAttributes(fullIconPath) == INVALID_FILE_ATTRIBUTES) {
                FindDefaultIconPath(fullIconPath, sizeof(fullIconPath));
            }
        }
    } else {
        char modulePath[MAX_PATH];
        GetModuleFileName(g_hInstance, modulePath, MAX_PATH);
        char* lastSlash = strrchr(modulePath, '\\');
        if (lastSlash) {
            *(lastSlash + 1) = '\0';
        }
        FindDefaultIconPath(fullIconPath, sizeof(fullIconPath));
    }

    DWORD currentProcessId = GetCurrentProcessId();
    
    if (g_isLauncher && g_isRunning && g_hMainWnd && IsWindow(g_hMainWnd)) {
        int targetIndex = -1;
        if (g_activeIndex >= 0 && g_activeIndex < g_gameCount && 
            g_games[g_activeIndex].active &&
            g_games[g_activeIndex].processId == currentProcessId) {
            targetIndex = g_activeIndex;
        } else {
            for (int i = 0; i < g_gameCount; i++) {
                if (g_games[i].active && g_games[i].processId == currentProcessId) {
                    targetIndex = i;
                    break;
                }
            }
        }
        if (targetIndex < 0) return 0;
        strncpy(g_games[targetIndex].title, title, sizeof(g_games[targetIndex].title) - 1);
        g_games[targetIndex].title[sizeof(g_games[targetIndex].title) - 1] = '\0';
        int iconResult = 0;
        if (clearIcon) {
            SafeDeleteBitmap(targetIndex);
            g_games[targetIndex].iconPath[0] = '\0';
            iconResult = 1;
        } else if (isMemoryTexture && pixelData) {
            iconResult = UpdateTabIconFromMemory(targetIndex, pixelData, memWidth, memHeight);
        } else {
            SafeDeleteBitmap(targetIndex);
            g_games[targetIndex].hIconBitmap = LoadTabIcon(fullIconPath, 
                &g_games[targetIndex].iconWidth, 
                &g_games[targetIndex].iconHeight);
            strncpy(g_games[targetIndex].iconPath, fullIconPath, sizeof(g_games[targetIndex].iconPath) - 1);
            iconResult = (g_games[targetIndex].hIconBitmap != NULL) ? 1 : 0;
        }
        
        if (g_games[targetIndex].hTabBtn && IsWindow(g_games[targetIndex].hTabBtn)) {
            SetWindowText(g_games[targetIndex].hTabBtn, g_games[targetIndex].title);
            InvalidateRect(g_games[targetIndex].hTabBtn, NULL, TRUE);
            RearrangeAllTabs();
        }
        return 1;
    }
    
    HWND hLauncherWnd = FindLauncherMainWindow();
    if (!hLauncherWnd) return 0;
    if (!clearIcon && isMemoryTexture && pixelData) {
        int dataSize = memWidth * memHeight * 4;
        int totalSize = sizeof(TabTitleUpdateRequest) + dataSize;
        char tempPath[MAX_PATH];
        GetTempPath(MAX_PATH, tempPath);
        snprintf(tempPath, sizeof(tempPath), "%sJcxy_Icon_%lu.tmp", tempPath, currentProcessId);
        // ================== 调试 ==================
        // char debugFilePath[MAX_PATH];
        // GetCurrentDirectory(MAX_PATH, debugFilePath);
        // strncat(debugFilePath, "\\debug.txt", MAX_PATH - strlen(debugFilePath) - 1);

        // FILE* pDebugFile2 = fopen(debugFilePath, "a");
        // if (pDebugFile2) {
        //     fprintf(pDebugFile2, "生成的临时文件路径在 PID %lu: %s\n", currentProcessId, tempPath);
        //     fclose(pDebugFile2);
        // }
        // ================== 调试代码结束 ==================
        FILE* fp = fopen(tempPath, "wb");
        if (fp) {
            fwrite(&memWidth, sizeof(int), 1, fp);
            fwrite(&memHeight, sizeof(int), 1, fp);
            fwrite(pixelData, 1, dataSize, fp);
            fclose(fp);
            char memFilePath[MAX_PATH + 10];
            snprintf(memFilePath, sizeof(memFilePath), "TMP:%s", tempPath);
            
            TabTitleUpdateRequest req;
            ZeroMemory(&req, sizeof(req));
            req.processId = currentProcessId;
            strncpy(req.title, title, sizeof(req.title) - 1);
            strncpy(req.iconPath, memFilePath, sizeof(req.iconPath) - 1);
            
            COPYDATASTRUCT cds;
            cds.dwData = WM_UPDATE_TAB_TITLE;
            cds.cbData = sizeof(TabTitleUpdateRequest);
            cds.lpData = &req;
            
            int result = (int)SendMessage(hLauncherWnd, WM_COPYDATA, 0, (LPARAM)&cds);
            
            // DeleteFile(tempPath);
            
            return result;
        }
        return 0;
    }
    TabTitleUpdateRequest req;
    ZeroMemory(&req, sizeof(req));
    req.processId = currentProcessId;
    strncpy(req.title, title, sizeof(req.title) - 1);
    req.title[sizeof(req.title) - 1] = '\0';
    strncpy(req.iconPath, clearIcon ? ICON_NONE : fullIconPath, sizeof(req.iconPath) - 1);
    req.iconPath[sizeof(req.iconPath) - 1] = '\0';
    
    COPYDATASTRUCT cds;
    cds.dwData = WM_UPDATE_TAB_TITLE;
    cds.cbData = sizeof(TabTitleUpdateRequest);
    cds.lpData = &req;
    
    return (int)SendMessage(hLauncherWnd, WM_COPYDATA, 0, (LPARAM)&cds);
}

__declspec(dllexport) int Setbq(int colorType) {
    if (colorType < 0 || colorType > 2) return 0;
    
    DWORD currentProcessId = GetCurrentProcessId();
    
    if (g_isLauncher && g_isRunning && g_hMainWnd && IsWindow(g_hMainWnd)) {

        if (g_activeIndex >= 0 && g_activeIndex < g_gameCount) {
            if (g_games[g_activeIndex].active &&
                g_games[g_activeIndex].processId == currentProcessId) {
                if (colorType == 0) {
                    // 激活的标签退出战斗也必须清标记，否则切走后还残留战斗色
                    g_games[g_activeIndex].useCustomColor = FALSE;
                    InvalidateRect(g_games[g_activeIndex].hTabBtn, NULL, TRUE);
                    return 1;
                }
                // 激活的标签进战斗不改颜色（原逻辑）
                return 0;
            }
        }

        for (int i = 0; i < g_gameCount; i++) {
            if (g_games[i].active && g_games[i].processId == currentProcessId) {
                if (colorType == 0) {
                    g_games[i].useCustomColor = FALSE;
                } else {
                    g_games[i].useCustomColor = TRUE;
                    g_games[i].customColor = GetColorByType(colorType);
                }
                
                if (g_games[i].hTabBtn && IsWindow(g_games[i].hTabBtn)) {
                    InvalidateRect(g_games[i].hTabBtn, NULL, TRUE);
                }
                return 1;
            }
        }
        return 0;
    }
    
    HWND hLauncherWnd = FindLauncherMainWindow();
    if (!hLauncherWnd) return 0;
    
    TabColorUpdateRequest req;
    ZeroMemory(&req, sizeof(req));
    req.processId = currentProcessId;
    req.colorType = colorType;
    
    COPYDATASTRUCT cds;
    cds.dwData = WM_UPDATE_TAB_COLOR;
    cds.cbData = sizeof(TabColorUpdateRequest);
    cds.lpData = &req;
    
    return (int)SendMessage(hLauncherWnd, WM_COPYDATA, 0, (LPARAM)&cds);
}

__declspec(dllexport) void Sethd(Bqhd callback) {
    g_pCloseCallbackEx = callback;
}

__declspec(dllexport) void SetAutoLoginCallback(AutoLoginCallback callback) {
    g_pAutoLoginCallback = callback;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    switch (ul_reason_for_call) {
        case DLL_PROCESS_ATTACH:
            g_hInstance = hModule;
            DisableThreadLibraryCalls(hModule);
            break;
        case DLL_PROCESS_DETACH:
            if (g_hKeyboardHook) {
                UnhookWindowsHookEx(g_hKeyboardHook);
                g_hKeyboardHook = NULL;
            }
            break;
    }
    return TRUE;
}
