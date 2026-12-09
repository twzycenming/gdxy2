#ifndef UNICODE
#define UNICODE
#endif

#ifndef _UNICODE
#define _UNICODE
#endif

#define WIN32_LEAN_AND_MEAN

#include "chat_layout.h"
#include "screencapture.h"

#include <windows.h>
#include <windowsx.h>
#include <richedit.h>
#include <richole.h>
#include <ole2.h>
#include <gdiplus.h>

#include <vector>
#include <string>
#include <map>
#include <algorithm>
#include <commdlg.h>

using namespace Gdiplus;

#define IDC_HISTORY 1001
#define IDC_TOOLBAR 1002
#define IDC_INPUT   1003

#define IDC_EMOJI   1101
#define IDC_IMAGE   1102
#define IDC_ZTB     1103
#define IDC_SEND    1104

#define TIMER_GIF   2001

#define DEBUG_CHAT_CLIENT_ID 12345
#define TIMER_DEBUG_REPLY    2002

#define CHAT_MARGIN        8
#define TOOLBAR_HEIGHT     34
#define INPUT_HEIGHT       86
#define SEND_AREA_HEIGHT   40
#define SEND_BUTTON_WIDTH  88
#define SEND_BUTTON_HEIGHT 30
#define TOOL_BUTTON_WIDTH  62
#define TOOL_BUTTON_HEIGHT 28

#define EMOJI_COLS          20
#define EMOJI_ROWS          10
#define EMOJI_SIZE          24
#define EMOJI_CELL_SIZE     30
#define EMOJI_PANEL_PADDING 4

#define EMOJI_PANEL_WIDTH \
    (EMOJI_PANEL_PADDING * 2 + EMOJI_COLS * EMOJI_CELL_SIZE)

#define EMOJI_PANEL_HEIGHT \
    (EMOJI_PANEL_PADDING * 2 + EMOJI_ROWS * EMOJI_CELL_SIZE)

#define MAX_INLINE_IMAGE_WIDTH  160
#define MAX_INLINE_IMAGE_HEIGHT 120

static HINSTANCE g_chatInstance = NULL;
static HMODULE g_hMsftEdit = NULL;
static ULONG_PTR g_gdiplusToken = 0;

static CHAT_BUSINESS_API g_chatApi = {};
static BOOL g_chatInitialized = FALSE;

static const wchar_t* CHAT_WINDOW_CLASS =
    L"MonitorClientChatWindow";

static const wchar_t* CHAT_HISTORY_CLASS =
    L"MonitorClientChatHistory";

static const wchar_t* EMOJI_PANEL_CLASS =
    L"MonitorClientEmojiPanel";

static const CLSID CLSID_RichEditImage =
{
    0x7c74385a,
    0x51a6,
    0x4c73,
    {
        0xa8, 0x2f, 0x12, 0x25,
        0xa3, 0x40, 0x11, 0x90
    }
};

HFONT g_hUIFont = NULL;

static std::wstring AnsiToWide(const char* s)
{
    if (!s || !*s)
        return L"";
    int len = MultiByteToWideChar(CP_ACP,0,s,-1,NULL,0);
    if (len <= 0)
        return L"";
    std::vector<wchar_t> buf(len);
    MultiByteToWideChar(CP_ACP,0,s,-1,buf.data(),len);
    return std::wstring(buf.data());
}

static std::string WideToAnsi(const std::wstring& s)
{
    if (s.empty())
        return std::string();
    int len = WideCharToMultiByte(CP_ACP,0,s.c_str(),-1,NULL,0,NULL,NULL);
    if (len <= 0)
        return std::string();
    std::vector<char> buf(len);
    WideCharToMultiByte(CP_ACP,0,s.c_str(),-1,buf.data(),len,NULL,NULL);
    return std::string(buf.data());
}

enum class MessagePartType
{
    Text,
    Gif
};

struct GifState
{
    Image* image;
    UINT frameCount;
    UINT currentFrame;
    std::vector<UINT> frameDelay;
    DWORD nextFrameTick;
    BOOL paused;

    GifState()
        : image(NULL),
          frameCount(0),
          currentFrame(0),
          nextFrameTick(0),
          paused(FALSE)
    {
    }
};

struct MessagePart
{
    MessagePartType type;
    std::wstring text;
    std::wstring imagePath;

    LONG width;
    LONG height;

    GifState* gif;

    MessagePart()
        : type(MessagePartType::Text),
          width(0),
          height(0),
          gif(NULL)
    {
    }
};

struct ChatMessage
{
    std::vector<MessagePart> parts;

    bool outgoing;

    P2P_CLIENT_ID senderId;
    std::wstring senderName;

    int layoutTop;
    int layoutBottom;

    ChatMessage()
        : outgoing(false),
          senderId(0),
          layoutTop(0),
          layoutBottom(0)
    {
    }
};

//向前声明
static GifState* CreateGifState(const std::wstring& relativePath);
static void DestroyGifState(GifState*& state);
static BOOL ParseRichEditMessage(HWND hRichEdit,ChatMessage& message);
static BOOL ParseEmojiTextToMessage(const std::string& textA,ChatMessage& message);

struct ChatWindowContext
{
    HWND hwnd;
    HWND hHistory;
    HWND hToolbar;
    HWND hInput;
    HWND hSendButton;
    HWND hEmojiButton;
    HWND hImageButton;
    HWND hZtbButton;
    HBITMAP hEmojiButtonBitmap;
    HBITMAP hImageButtonBitmap;
    HBITMAP ztbButtonBitmap;
    int emojiButtonWidth;
    int emojiButtonHeight;
    int imageButtonWidth;
    int imageButtonHeight;
    int ztbButtonWidth;
    int ztbButtonHeight;
    HWND hEmojiPanel;
    P2P_CLIENT_ID targetId;
    std::string accountA;
    std::wstring accountW;
    std::vector<ChatMessage> messages;
    int historyScrollY;
    int historyContentHeight;
    std::vector<std::string> debugReplies;
    size_t debugReplyIndex;
    ChatWindowContext()
        : hwnd(NULL),
            hHistory(NULL),
            hToolbar(NULL),
            hInput(NULL),
            hSendButton(NULL),
            hEmojiButton(NULL),
            hImageButton(NULL),
            hZtbButton(NULL),
            hEmojiButtonBitmap(NULL),
            hImageButtonBitmap(NULL),
            ztbButtonBitmap(NULL),
            emojiButtonWidth(0),
            emojiButtonHeight(0),
            imageButtonWidth(0),
            imageButtonHeight(0),
            ztbButtonWidth(0),
            ztbButtonHeight(0),
            hEmojiPanel(NULL),
            targetId(0),
            historyScrollY(0),
            historyContentHeight(0),
            debugReplyIndex(0)
        {
    }
};



static std::map<P2P_CLIENT_ID, ChatWindowContext*>
    g_chatWindows;

static BOOL CreateChatControls(ChatWindowContext* ctx);

struct EMOJI_MAP
{
    const char* alt;
    const char* file;
};

static EMOJI_MAP g_emojiList[] = {
    {"[微笑]", "100.gif"}, {"[伤心]", "101.gif"}, {"[美女]", "102.gif"},
    {"[发呆]", "103.gif"}, {"[墨镜]", "104.gif"}, {"[哭]", "105.gif"},
    {"[羞]", "106.gif"}, {"[哑]", "107.gif"}, {"[睡]", "108.gif"},
    {"[哭]", "109.gif"}, {"[囧]", "110.gif"}, {"[怒]", "111.gif"},
    {"[调皮]", "112.gif"}, {"[笑]", "113.gif"}, {"[惊讶]", "114.gif"},
    {"[难过]", "115.gif"}, {"[酷]", "116.gif"}, {"[汗]", "117.gif"},
    {"[抓狂]", "118.gif"}, {"[吐]", "119.gif"}, {"[笑]", "120.gif"},
    {"[快乐]", "121.gif"}, {"[奇]", "122.gif"}, {"[傲]", "123.gif"},
    {"[饿]", "124.gif"}, {"[累]", "125.gif"}, {"[吓]", "126.gif"},
    {"[汗]", "127.gif"}, {"[高兴]", "128.gif"}, {"[闲]", "129.gif"},
    {"[努力]", "130.gif"}, {"[骂]", "131.gif"}, {"[疑问]", "132.gif"},
    {"[秘密]", "133.gif"}, {"[乱]", "134.gif"}, {"[疯]", "135.gif"},
    {"[哀]", "136.gif"}, {"[鬼]", "137.gif"}, {"[打击]", "138.gif"},
    {"[bye]", "139.gif"}, {"[汗]", "140.gif"}, {"[抠]", "141.gif"},
    {"[鼓掌]", "142.gif"}, {"[糟糕]", "143.gif"}, {"[恶搞]", "144.gif"},
    {"[什么]", "145.gif"}, {"[什么]", "146.gif"}, {"[累]", "147.gif"},
    {"[看]", "148.gif"}, {"[难过]", "149.gif"}, {"[难过]", "150.gif"},
    {"[坏]", "151.gif"}, {"[亲]", "152.gif"}, {"[吓]", "153.gif"},
    {"[可怜]", "154.gif"}, {"[刀]", "155.gif"}, {"[水果]", "156.gif"},
    {"[酒]", "157.gif"}, {"[篮球]", "158.gif"}, {"[乒乓]", "159.gif"},
    {"[咖啡]", "160.gif"}, {"[美食]", "161.gif"}, {"[动物]", "162.gif"},
    {"[鲜花]", "163.gif"}, {"[枯]", "164.gif"}, {"[唇]", "165.gif"},
    {"[爱]", "166.gif"}, {"[分手]", "167.gif"}, {"[生日]", "168.gif"},
    {"[电]", "169.gif"}, {"[炸弹]", "170.gif"}, {"[刀子]", "171.gif"},
    {"[足球]", "172.gif"}, {"[瓢虫]", "173.gif"}, {"[翔]", "174.gif"},
    {"[月亮]", "175.gif"}, {"[太阳]", "176.gif"}, {"[礼物]", "177.gif"},
    {"[抱抱]", "178.gif"}, {"[拇指]", "179.gif"}, {"[贬低]", "180.gif"},
    {"[握手]", "181.gif"}, {"[剪刀手]", "182.gif"}, {"[抱拳]", "183.gif"},
    {"[勾引]", "184.gif"}, {"[拳头]", "185.gif"}, {"[小拇指]", "186.gif"},
    {"[拇指八]", "187.gif"}, {"[食指]", "188.gif"}, {"[ok]", "189.gif"},
    {"[情侣]", "190.gif"}, {"[爱心]", "191.gif"}, {"[蹦哒]", "192.gif"},
    {"[颤抖]", "193.gif"}, {"[怄气]", "194.gif"}, {"[跳舞]", "195.gif"},
    {"[#1]", "196.gif"},{"[#2]", "197.gif"},{"[#3]", "198.gif"},{"[#4]", "199.gif"},
    {"[#5]", "200.gif"},{"[#6]", "201.gif"},{"[#7]", "202.gif"},{"[#8]", "203.gif"},
    {"[#9]", "204.gif"},{"[#10]", "205.gif"},{"[#11]", "206.gif"},{"[#12]", "207.gif"},
    {"[#13]", "208.gif"},{"[#14]", "209.gif"},{"[#15]", "210.gif"},{"[#16]", "211.gif"},
    {"[#17]", "212.gif"},{"[#18]", "213.gif"},{"[#19]", "214.gif"},{"[#20]", "215.gif"},
    {"[#21]", "216.gif"},{"[#22]", "217.gif"},{"[#23]", "218.gif"},{"[#24]", "219.gif"},
    {"[#25]", "220.gif"},{"[#26]", "221.gif"},{"[#27]", "222.gif"},{"[#28]", "223.gif"},
    {"[#29]", "224.gif"},{"[#30]", "225.gif"},{"[#31]", "226.gif"},{"[#32]", "227.gif"},
    {"[#33]", "228.gif"},{"[#34]", "229.gif"},{"[#35]", "230.gif"},{"[#36]", "231.gif"},
    {"[#37]", "232.gif"},{"[#38]", "233.gif"},{"[#39]", "234.gif"},{"[#40]", "235.gif"},
    {"[#41]", "236.gif"},{"[#42]", "237.gif"},{"[#43]", "238.gif"},{"[#44]", "239.gif"},
    {"[#45]", "240.gif"},{"[#46]", "241.gif"},{"[#47]", "242.gif"},{"[#48]", "243.gif"},
    {"[#49]", "244.gif"},{"[#50]", "245.gif"},{"[#51]", "246.gif"},{"[#52]", "247.gif"},
    {"[#53]", "248.gif"},{"[#54]", "249.gif"},{"[#55]", "250.gif"},{"[#56]", "251.gif"},
    {"[#57]", "252.gif"},{"[#58]", "253.gif"},{"[#59]", "254.gif"},{"[#60]", "255.gif"},
    {"[#61]", "256.gif"},{"[#62]", "257.gif"},{"[#63]", "258.gif"},{"[#64]", "259.gif"},
    {"[#65]", "260.gif"},{"[#66]", "261.gif"},{"[#67]", "262.gif"},{"[#68]", "263.gif"},
    {"[#69]", "264.gif"},{"[#70]", "265.gif"},{"[#71]", "266.gif"},{"[#72]", "267.gif"},
    {"[#73]", "268.gif"},{"[#74]", "269.gif"},{"[#75]", "270.gif"},{"[#76]", "271.gif"},
    {"[#77]", "272.gif"},{"[#78]", "273.gif"},{"[#79]", "274.gif"},{"[#80]", "275.gif"},
    {"[#81]", "276.gif"},{"[#82]", "277.gif"},{"[#83]", "278.gif"},{"[#84]", "279.gif"},
    {"[#85]", "280.gif"},{"[#86]", "281.gif"},{"[#87]", "282.gif"},{"[#88]", "283.gif"},
    {"[#89]", "284.gif"},{"[#90]", "285.gif"},{"[#91]", "286.gif"},{"[#92]", "287.gif"},
    {"[#93]", "288.gif"},{"[#94]", "289.gif"},{"[#95]", "290.gif"},{"[#96]", "291.gif"},
    {"[#97]", "292.gif"},{"[#98]", "293.gif"},{"[#99]", "294.gif"},{"[#100]", "295.gif"},
    {"[#101]", "296.gif"},{"[#102]", "297.gif"},{"[#103]", "298.gif"},{"[#104]", "299.gif"}
};
static const int g_emojiCount = sizeof(g_emojiList) / sizeof(g_emojiList[0]);

struct EmojiCacheItem
{
    Gdiplus::Image* image = NULL;
    std::wstring relativePath;
};

std::vector<EmojiCacheItem> g_emojiCache;

static ChatWindowContext* GetChatContext(HWND hwnd)
{
    return reinterpret_cast<ChatWindowContext*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
}

static ChatWindowContext* GetContextFromChild(HWND hwnd)
{
    while (hwnd)
    {
        ChatWindowContext* ctx =GetChatContext(hwnd);
        if (ctx)
            return ctx;
        hwnd = GetParent(hwnd);
    }
    return NULL;
}

void SetControlFont(HWND hwnd)
{
    if (hwnd && g_hUIFont)
    {
        SendMessageW(
            hwnd,
            WM_SETFONT,
            (WPARAM)g_hUIFont,
            TRUE
        );
    }
}

BOOL CreateUIFont()
{
    LOGFONTW lf = {};

    lf.lfHeight = -15;

    lf.lfWeight = FW_NORMAL;

    lf.lfCharSet = DEFAULT_CHARSET;

    lstrcpyW(
        lf.lfFaceName,
        L"微软雅黑"
    );


    g_hUIFont =
        CreateFontIndirectW(&lf);


    return g_hUIFont != NULL;
}

SIZEL PixelToHiMetric(
    HWND hwnd,
    LONG width,
    LONG height
)
{
    SIZEL size = {};

    HDC hdc = GetDC(hwnd);

    if (!hdc)
        return size;

    int dpiX = GetDeviceCaps(
        hdc,
        LOGPIXELSX
    );

    int dpiY = GetDeviceCaps(
        hdc,
        LOGPIXELSY
    );

    ReleaseDC(
        hwnd,
        hdc
    );

    if (dpiX <= 0)
        dpiX = 96;

    if (dpiY <= 0)
        dpiY = 96;

    size.cx =
        MulDiv(
            width,
            2540,
            dpiX
        );

    size.cy =
        MulDiv(
            height,
            2540,
            dpiY
        );

    return size;
}

class RichEditImage :public IOleObject,public IViewObject
{
private:
    LONG m_refCount;
    Image* m_image;
    LONG m_width;
    LONG m_height;
    SIZEL m_himetricSize;
    IOleClientSite* m_clientSite;
    std::wstring m_fileName;
public:
    RichEditImage(
        HWND hRichEdit,
        const wchar_t* fileName,
        LONG targetWidth = 0,
        LONG targetHeight = 0
    )
        :
        m_refCount(1),
        m_image(NULL),
        m_width(0),
        m_height(0),
        m_clientSite(NULL),
        m_fileName(fileName ? fileName : L"")
    {
        m_himetricSize.cx = 0;
        m_himetricSize.cy = 0;
        m_image =
            new Image(fileName);


        if (!m_image)
            return;


        if (m_image->GetLastStatus() != Ok)
        {
            delete m_image;
            m_image = NULL;

            return;
        }
        UINT sourceWidth =
            m_image->GetWidth();

        UINT sourceHeight =
            m_image->GetHeight();


        if (sourceWidth == 0 ||
            sourceHeight == 0)
        {
            delete m_image;
            m_image = NULL;

            return;
        }

        LONG displayWidth =targetWidth > 0? targetWidth: (LONG)sourceWidth;
        LONG displayHeight =targetHeight > 0? targetHeight: (LONG)sourceHeight;

        if (
            displayWidth > MAX_INLINE_IMAGE_WIDTH || displayHeight > MAX_INLINE_IMAGE_HEIGHT
        )
        {
            double scaleX =(double)MAX_INLINE_IMAGE_WIDTH /(double)displayWidth;
            double scaleY =(double)MAX_INLINE_IMAGE_HEIGHT /(double)displayHeight;
            double scale =scaleX < scaleY? scaleX: scaleY;
            if (scale < 1.0)
            {
                displayWidth =(LONG)(displayWidth *scale);
                displayHeight =(LONG)(displayHeight *scale);
            }
        }
        if (displayWidth < 1)
            displayWidth = 1;
        if (displayHeight < 1)
            displayHeight = 1;
        m_width =displayWidth;
        m_height =displayHeight;
        UINT dimensionCount =m_image->GetFrameDimensionsCount();
        if (dimensionCount > 0)
        {
            GUID* dimensionIDs =new GUID[dimensionCount];
            if (dimensionIDs)
            {
                Status status =m_image->GetFrameDimensionsList(dimensionIDs,dimensionCount);
                if (status == Ok)
                {
                    for (UINT i = 0;i < dimensionCount;++i)
                    {
                        UINT frameCount =m_image->GetFrameCount(&dimensionIDs[i]);
                        if (frameCount > 0)
                        {
                            m_image->SelectActiveFrame(&dimensionIDs[i],0);
                            break;
                        }
                    }
                }
                delete[] dimensionIDs;
            }
        }
        m_himetricSize =
            PixelToHiMetric(
                hRichEdit,
                m_width,
                m_height
            );
    }
    virtual ~RichEditImage()
    {
        if (m_clientSite)
        {
            m_clientSite->Release();
            m_clientSite = NULL;
        }


        if (m_image)
        {
            delete m_image;
            m_image = NULL;
        }
    }
    BOOL IsValid() const
    {
        return m_image != NULL;
    }

    const std::wstring& GetFileName() const
    {
        return m_fileName;
    }

    LONG GetPixelWidth() const
    {
        return m_width;
    }

    LONG GetPixelHeight() const
    {
        return m_height;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(
        REFIID riid,
        void** ppvObject
    ) override
    {
        if (!ppvObject)
            return E_POINTER;


        *ppvObject = NULL;


        if (IsEqualIID(
                riid,
                IID_IUnknown))
        {
            *ppvObject =
                static_cast<IOleObject*>(this);
        }

        else if (IsEqualIID(
                     riid,
                     IID_IOleObject))
        {
            *ppvObject =
                static_cast<IOleObject*>(this);
        }

        else if (IsEqualIID(
                     riid,
                     IID_IViewObject))
        {
            *ppvObject =
                static_cast<IViewObject*>(this);
        }

        else
        {
            return E_NOINTERFACE;
        }


        AddRef();

        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return (ULONG)
            InterlockedIncrement(
                &m_refCount
            );
    }

    ULONG STDMETHODCALLTYPE Release() override
    {
        LONG ref =
            InterlockedDecrement(
                &m_refCount
            );


        if (ref == 0)
        {
            delete this;

            return 0;
        }


        return (ULONG)ref;
    }

    HRESULT STDMETHODCALLTYPE SetClientSite(
        IOleClientSite* pClientSite
    ) override
    {
        if (m_clientSite ==
            pClientSite)
        {
            return S_OK;
        }


        if (m_clientSite)
        {
            m_clientSite->Release();
            m_clientSite = NULL;
        }


        m_clientSite =
            pClientSite;


        if (m_clientSite)
            m_clientSite->AddRef();


        return S_OK;
    }


    HRESULT STDMETHODCALLTYPE GetClientSite(
        IOleClientSite** ppClientSite
    ) override
    {
        if (!ppClientSite)
            return E_POINTER;


        *ppClientSite =
            m_clientSite;


        if (*ppClientSite)
            (*ppClientSite)->AddRef();


        return S_OK;
    }


    HRESULT STDMETHODCALLTYPE SetHostNames(
        LPCOLESTR,
        LPCOLESTR
    ) override
    {
        return S_OK;
    }


    HRESULT STDMETHODCALLTYPE Close(
        DWORD
    ) override
    {
        return S_OK;
    }


    HRESULT STDMETHODCALLTYPE SetMoniker(
        DWORD,
        IMoniker*
    ) override
    {
        return E_NOTIMPL;
    }


    HRESULT STDMETHODCALLTYPE GetMoniker(
        DWORD,
        DWORD,
        IMoniker**
    ) override
    {
        return E_NOTIMPL;
    }


    HRESULT STDMETHODCALLTYPE InitFromData(
        IDataObject*,
        BOOL,
        DWORD
    ) override
    {
        return E_NOTIMPL;
    }


    HRESULT STDMETHODCALLTYPE GetClipboardData(
        DWORD,
        IDataObject**
    ) override
    {
        return E_NOTIMPL;
    }


    HRESULT STDMETHODCALLTYPE DoVerb(
        LONG,
        LPMSG,
        IOleClientSite*,
        LONG,
        HWND,
        LPCRECT
    ) override
    {
        return E_NOTIMPL;
    }


    HRESULT STDMETHODCALLTYPE EnumVerbs(
        IEnumOLEVERB**
    ) override
    {
        return E_NOTIMPL;
    }


    HRESULT STDMETHODCALLTYPE Update() override
    {
        return S_OK;
    }


    HRESULT STDMETHODCALLTYPE IsUpToDate() override
    {
        return S_OK;
    }


    HRESULT STDMETHODCALLTYPE GetUserClassID(
        CLSID* pClsid
    ) override
    {
        if (!pClsid)
            return E_POINTER;


        *pClsid =
            CLSID_RichEditImage;


        return S_OK;
    }


    HRESULT STDMETHODCALLTYPE GetUserType(
        DWORD,
        LPOLESTR*
    ) override
    {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE SetExtent(
        DWORD dwDrawAspect,
        SIZEL* psizel
    ) override
    {
        if (dwDrawAspect !=
            DVASPECT_CONTENT)
        {
            return DV_E_DVASPECT;
        }


        if (!psizel)
            return E_POINTER;


        m_himetricSize =
            *psizel;


        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetExtent(
        DWORD dwDrawAspect,
        SIZEL* psizel
    ) override
    {
        if (dwDrawAspect !=
            DVASPECT_CONTENT)
        {
            return DV_E_DVASPECT;
        }


        if (!psizel)
            return E_POINTER;


        *psizel =
            m_himetricSize;


        return S_OK;
    }


    HRESULT STDMETHODCALLTYPE Advise(
        IAdviseSink*,
        DWORD*
    ) override
    {
        return OLE_E_ADVISENOTSUPPORTED;
    }


    HRESULT STDMETHODCALLTYPE Unadvise(
        DWORD
    ) override
    {
        return OLE_E_ADVISENOTSUPPORTED;
    }


    HRESULT STDMETHODCALLTYPE EnumAdvise(
        IEnumSTATDATA**
    ) override
    {
        return OLE_E_ADVISENOTSUPPORTED;
    }


    HRESULT STDMETHODCALLTYPE GetMiscStatus(
        DWORD,
        DWORD* pdwStatus
    ) override
    {
        if (pdwStatus)
            *pdwStatus = 0;


        return S_OK;
    }


    HRESULT STDMETHODCALLTYPE SetColorScheme(
        LOGPALETTE*
    ) override
    {
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Draw(
        DWORD dwDrawAspect,
        LONG,
        void*,
        DVTARGETDEVICE*,
        HDC,
        HDC hdcDraw,
        LPCRECTL lprcBounds,
        LPCRECTL,
        BOOL (CALLBACK*)(
            ULONG_PTR
        ),
        ULONG_PTR
    ) override
    {
        if (dwDrawAspect !=
            DVASPECT_CONTENT)
        {
            return DV_E_DVASPECT;
        }


        if (!m_image ||
            !hdcDraw ||
            !lprcBounds)
        {
            return E_FAIL;
        }

        INT x =
            (INT)lprcBounds->left;

        INT y =
            (INT)lprcBounds->top;

        INT width =
            (INT)(
                lprcBounds->right -
                lprcBounds->left
            );

        INT height =
            (INT)(
                lprcBounds->bottom -
                lprcBounds->top
            );


        if (width <= 0 ||
            height <= 0)
        {
            return S_OK;
        }

        Graphics graphics(
            hdcDraw
        );


        graphics.SetInterpolationMode(
            InterpolationModeHighQualityBicubic
        );


        Status status =
            graphics.DrawImage(
                m_image,

                Rect(
                    x,
                    y,
                    width,
                    height
                ),

                0,
                0,

                m_image->GetWidth(),
                m_image->GetHeight(),

                UnitPixel
            );


        if (status != Ok)
            return E_FAIL;


        return S_OK;
    }


    HRESULT STDMETHODCALLTYPE GetColorSet(
        DWORD,
        LONG,
        void*,
        DVTARGETDEVICE*,
        HDC,
        LOGPALETTE**
    ) override
    {
        return E_NOTIMPL;
    }


    HRESULT STDMETHODCALLTYPE Freeze(
        DWORD,
        LONG,
        void*,
        DWORD*
    ) override
    {
        return E_NOTIMPL;
    }


    HRESULT STDMETHODCALLTYPE Unfreeze(
        DWORD
    ) override
    {
        return E_NOTIMPL;
    }


    HRESULT STDMETHODCALLTYPE SetAdvise(
        DWORD,
        DWORD,
        IAdviseSink*
    ) override
    {
        return S_OK;
    }


    HRESULT STDMETHODCALLTYPE GetAdvise(
        DWORD*,
        DWORD*,
        IAdviseSink**
    ) override
    {
        return E_NOTIMPL;
    }
};

BOOL InsertImageOle(HWND hRichEdit,const wchar_t* fileName,LONG width = 0,LONG height = 0)
{
    IRichEditOle* pRichEditOle = NULL;
    IOleClientSite* pClientSite = NULL;
    RichEditImage* pImageObject = NULL;
    HRESULT hr = E_FAIL;
    BOOL result = FALSE;
    DWORD attr =GetFileAttributesW(fileName);
    if (attr ==INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY))
    {
        wchar_t buffer[1024];
        swprintf(buffer,1024,L"图片文件不存在：\r\n\r\n%s",fileName);
        MessageBoxW(hRichEdit,buffer,L"错误",MB_OK | MB_ICONERROR);
        return FALSE;
    }
    SendMessageW(hRichEdit,EM_GETOLEINTERFACE,0,(LPARAM)&pRichEditOle);
    if (!pRichEditOle)
    {
        MessageBoxW(
            hRichEdit,
            L"无法获取 IRichEditOle。",
            L"错误",
            MB_OK |
            MB_ICONERROR
        );

        return FALSE;
    }

    hr =
        pRichEditOle->GetClientSite(
            &pClientSite
        );


    if (FAILED(hr) ||
        !pClientSite)
    {
        MessageBoxW(
            hRichEdit,
            L"GetClientSite 失败。",
            L"错误",
            MB_OK |
            MB_ICONERROR
        );

        goto cleanup;
    }

    pImageObject =
        new RichEditImage(
            hRichEdit,
            fileName,
            width,
            height
        );


    if (!pImageObject)
    {
        MessageBoxW(
            hRichEdit,
            L"创建图片 OLE 对象失败。",
            L"错误",
            MB_OK |
            MB_ICONERROR
        );

        goto cleanup;
    }


    if (!pImageObject->IsValid())
    {
        MessageBoxW(
            hRichEdit,
            L"GDI+ 无法加载图片。\r\n\r\n"
            L"请检查 GIF/PNG/JPG 文件是否有效。",
            L"图片加载失败",
            MB_OK |
            MB_ICONERROR
        );

        goto cleanup;
    }

    pImageObject->SetClientSite(
        pClientSite
    );

    OleSetContainedObject(
        static_cast<IOleObject*>(
            pImageObject
        ),
        TRUE
    );

    CLSID clsid;

    pImageObject->GetUserClassID(
        &clsid
    );

    REOBJECT reobject;

    ZeroMemory(
        &reobject,
        sizeof(reobject)
    );


    reobject.cbStruct =
        sizeof(REOBJECT);

    reobject.clsid =
        clsid;

    reobject.cp =
        REO_CP_SELECTION;


    reobject.dvaspect =
        DVASPECT_CONTENT;


    reobject.dwFlags =
        REO_BELOWBASELINE;


    reobject.dwUser =
        0;


    reobject.poleobj =
        static_cast<IOleObject*>(
            pImageObject
        );


    reobject.polesite =
        pClientSite;

    reobject.pstg =
        NULL;

    pImageObject->GetExtent(
        DVASPECT_CONTENT,
        &reobject.sizel
    );

    hr =
        pRichEditOle->InsertObject(
            &reobject
        );


    if (FAILED(hr))
    {
        wchar_t buffer[256];

        swprintf(
            buffer,
            256,

            L"InsertObject 失败。\r\n"
            L"HRESULT = 0x%08lX",

            (unsigned long)hr
        );


        MessageBoxW(
            hRichEdit,
            buffer,
            L"插入失败",
            MB_OK |
            MB_ICONERROR
        );

        goto cleanup;
    }


    result = TRUE;


cleanup:

    if (pImageObject)
    {
        pImageObject->Release();
        pImageObject = NULL;
    }


    if (pClientSite)
    {
        pClientSite->Release();
        pClientSite = NULL;
    }


    if (pRichEditOle)
    {
        pRichEditOle->Release();
        pRichEditOle = NULL;
    }


    return result;
}

static void SelectAndInsertImage(ChatWindowContext* ctx)
{
    if (!ctx || !ctx->hInput)
        return;

    wchar_t fileName[MAX_PATH] = {};

    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = ctx->hwnd;
    ofn.lpstrFile = fileName;
    ofn.nMaxFile = MAX_PATH;

    ofn.lpstrFilter =
        L"图片文件\0"
        L"*.png;*.jpg;*.jpeg;*.bmp;*.gif\0"
        L"PNG 图片 (*.png)\0"
        L"*.png\0"
        L"JPEG 图片 (*.jpg;*.jpeg)\0"
        L"*.jpg;*.jpeg\0"
        L"BMP 图片 (*.bmp)\0"
        L"*.bmp\0"
        L"GIF 图片 (*.gif)\0"
        L"*.gif\0"
        L"所有文件 (*.*)\0"
        L"*.*\0\0";

    ofn.nFilterIndex = 1;

    ofn.Flags =
        OFN_FILEMUSTEXIST |
        OFN_PATHMUSTEXIST |
        OFN_HIDEREADONLY;

    if (!GetOpenFileNameW(&ofn))
    {
        // 用户取消，不做任何处理
        return;
    }

    // ==========================================
    // 读取图片真实尺寸
    // ==========================================
    Gdiplus::Image image(fileName);

    if (image.GetLastStatus() != Gdiplus::Ok)
    {
        MessageBoxW(
            ctx->hwnd,
            L"无法读取选择的图片。",
            L"图片",
            MB_OK | MB_ICONERROR);

        return;
    }

    UINT srcWidth = image.GetWidth();
    UINT srcHeight = image.GetHeight();

    if (srcWidth == 0 || srcHeight == 0)
        return;

    // ==========================================
    // 获取输入框可用高度
    // ==========================================
    RECT rcInput = {};
    GetClientRect(
        ctx->hInput,
        &rcInput);

    int inputHeight =
        rcInput.bottom - rcInput.top;

    if (inputHeight <= 0)
        return;

    /*
     * 不让图片完全顶满 RichEdit。
     * 上下留一点空间。
     *
     * 例如输入框客户区高度约 80，
     * 最终图片高度大约控制在 64 左右。
     */
    int maxImageHeight =
        inputHeight - 16;

    if (maxImageHeight < 16)
        maxImageHeight = 16;

    // ==========================================
    // 默认保持原尺寸
    // ==========================================
    int displayWidth =
        static_cast<int>(srcWidth);

    int displayHeight =
        static_cast<int>(srcHeight);

    // ==========================================
    // 图片过高时，按高度等比例缩小
    // ==========================================
    if (displayHeight > maxImageHeight)
    {
        double scale =
            static_cast<double>(maxImageHeight) /
            static_cast<double>(displayHeight);

        displayWidth =
            static_cast<int>(
                static_cast<double>(displayWidth) *
                scale);

        displayHeight =
            maxImageHeight;
    }

    // ==========================================
    // 再限制一下宽度
    // 防止超宽图片把 RichEdit 撑得很难看
    // ==========================================
    RECT rcClient = {};
    GetClientRect(
        ctx->hInput,
        &rcClient);

    int maxImageWidth =
        rcClient.right -
        rcClient.left -
        24;

    if (maxImageWidth < 16)
        maxImageWidth = 16;

    if (displayWidth > maxImageWidth)
    {
        double scale =
            static_cast<double>(maxImageWidth) /
            static_cast<double>(displayWidth);

        displayHeight =
            static_cast<int>(
                static_cast<double>(displayHeight) *
                scale);

        displayWidth =
            maxImageWidth;
    }

    if (displayWidth < 1)
        displayWidth = 1;

    if (displayHeight < 1)
        displayHeight = 1;

    // ==========================================
    // 插入到 RichEdit 当前光标位置
    // ==========================================
    SetFocus(ctx->hInput);

    if (!InsertImageOle(
            ctx->hInput,
            fileName,
            displayWidth,
            displayHeight))
    {
        MessageBoxW(
            ctx->hwnd,
            L"图片插入输入框失败。",
            L"图片",
            MB_OK | MB_ICONERROR);

        return;
    }

    SetFocus(ctx->hInput);
}

std::wstring GetExeRelativePath(
    const std::wstring& relativePath
)
{
    wchar_t path[MAX_PATH] = {};

    GetModuleFileNameW(
        NULL,
        path,
        MAX_PATH
    );

    wchar_t* p =
        wcsrchr(
            path,
            L'\\'
        );

    if (p)
    {
        *(p + 1) = L'\0';
    }

    std::wstring result =
        path;

    result +=
        relativePath;

    return result;
}

static HBITMAP LoadToolbarPng(
    const wchar_t* relativePath,
    int& width,
    int& height)
{
    width = 0;
    height = 0;

    if (!relativePath ||
        !*relativePath)
    {
        return NULL;
    }

    std::wstring fullPath =
        GetExeRelativePath(
            relativePath);

    Gdiplus::Bitmap bitmap(
        fullPath.c_str(),
        FALSE);

    if (bitmap.GetLastStatus() !=
        Gdiplus::Ok)
    {
        return NULL;
    }

    UINT imageWidth =
        bitmap.GetWidth();

    UINT imageHeight =
        bitmap.GetHeight();

    if (imageWidth == 0 ||
        imageHeight == 0)
    {
        return NULL;
    }

    HBITMAP hBitmap = NULL;

    Gdiplus::Status status =
        bitmap.GetHBITMAP(
            Gdiplus::Color(
                255,
                255,
                255),
            &hBitmap);

    if (status != Gdiplus::Ok ||
        !hBitmap)
    {
        return NULL;
    }

    /*
     * 按钮尺寸完全来自 PNG。
     */
    width =
        (int)imageWidth;

    height =
        (int)imageHeight;

    return hBitmap;
}

void DestroyEmojiCache()
{
    for (
        size_t i = 0;
        i < g_emojiCache.size();
        ++i
    )
    {
        if (g_emojiCache[i].image)
        {
            delete g_emojiCache[i].image;

            g_emojiCache[i].image =
                NULL;
        }

        g_emojiCache[i].relativePath.clear();
    }

    g_emojiCache.clear();
}

BOOL LoadEmojiCache()
{
    DestroyEmojiCache();

    g_emojiCache.reserve(
        g_emojiCount
    );

    int successCount = 0;

    for (
        int i = 0;
        i < g_emojiCount;
        ++i
    )
    {
        EmojiCacheItem item;
        std::wstring fileName =
            AnsiToWide(
                g_emojiList[i].file
            );

        item.relativePath =
            L"emoji\\";

        item.relativePath +=
            fileName;

        std::wstring fullPath =
            GetExeRelativePath(
                item.relativePath
            );

        item.image =
            Gdiplus::Image::FromFile(
                fullPath.c_str(),
                FALSE
            );

        if (
            item.image &&
            item.image->GetLastStatus() == Gdiplus::Ok
        )
        {
            UINT frameCount =
                item.image->GetFrameCount(
                    &FrameDimensionTime
                );

            if (frameCount > 0)
            {
                item.image->SelectActiveFrame(
                    &FrameDimensionTime,
                    0
                );
            }

            ++successCount;
        }
        else
        {
            if (item.image)
            {
                delete item.image;
                item.image = NULL;
            }
        }
        g_emojiCache.push_back(
            std::move(item)
        );
    }

    return successCount > 0;
}

BOOL InsertEmojiFromPanel(
    ChatWindowContext* ctx,
    int index)
{
    if (!ctx || !ctx->hInput)
        return FALSE;

    if (index < 0 ||
        index >= g_emojiCount)
    {
        return FALSE;
    }

    if (index >=
        (int)g_emojiCache.size())
    {
        return FALSE;
    }
    EmojiCacheItem& item =g_emojiCache[index];
    if (item.relativePath.empty())
        return FALSE;
    BOOL result =InsertImageOle(ctx->hInput,item.relativePath.c_str(),EMOJI_SIZE,EMOJI_SIZE);
    if (result)
    {
        SetFocus(ctx->hInput);
    }
    return result;
}

int HitTestEmoji(int mouseX,int mouseY)
{
    int localX =mouseX -EMOJI_PANEL_PADDING;
    int localY =mouseY -EMOJI_PANEL_PADDING;
    if (localX < 0 || localY < 0)
    {
        return -1;
    }
    int col =localX / EMOJI_CELL_SIZE;
    int row =localY / EMOJI_CELL_SIZE;
    if (
        col < 0 ||
        col >= EMOJI_COLS ||
        row < 0 ||
        row >= EMOJI_ROWS
    )
    {
        return -1;
    }
    int imageOffset =
        (
            EMOJI_CELL_SIZE -
            EMOJI_SIZE
        ) / 2;

    int cellX =
        localX %
        EMOJI_CELL_SIZE;

    int cellY =
        localY %
        EMOJI_CELL_SIZE;

    if (
        cellX < imageOffset ||
        cellX >= imageOffset + EMOJI_SIZE ||
        cellY < imageOffset ||
        cellY >= imageOffset + EMOJI_SIZE
    )
    {
        return -1;
    }

    int index =
        row * EMOJI_COLS +
        col;

    if (
        index < 0 ||
        index >= g_emojiCount
    )
    {
        return -1;
    }

    return index;
}

static const char* FindEmojiCodeByPath(const std::wstring& imagePath)
{
    for (int i = 0;i < g_emojiCount;++i)
    {
        std::wstring fileName =AnsiToWide(g_emojiList[i].file);
        std::wstring expected =L"emoji\\";
        expected +=fileName;
        if (_wcsicmp(imagePath.c_str(),expected.c_str()) == 0)
        {
            return g_emojiList[i].alt;
        }
    }
    return NULL;
}

GifState* CreateGifState(const std::wstring& relativePath)
{
    std::wstring fullPath =GetExeRelativePath(relativePath);
    GifState* state =new GifState();
    if (!state)
        return NULL;
    state->image =Image::FromFile(fullPath.c_str(),FALSE);
    if (!state->image ||state->image->GetLastStatus() != Ok)
    {
        if (state->image)
        {
            delete state->image;
            state->image = NULL;
        }
        delete state;
        return NULL;
    }
    state->frameCount =state->image->GetFrameCount(&FrameDimensionTime);
    if (state->frameCount == 0)
    {
        state->frameCount = 1;
    }
    state->currentFrame = 0;
    state->frameDelay.assign(
        state->frameCount,
        100
    );
    UINT propertySize =
        state->image->
            GetPropertyItemSize(
                PropertyTagFrameDelay
            );

    if (propertySize > 0)
    {
        std::vector<BYTE> buffer(
            propertySize
        );

        PropertyItem* item =
            reinterpret_cast<PropertyItem*>(
                buffer.data()
            );

        if (
            state->image->
                GetPropertyItem(
                    PropertyTagFrameDelay,
                    propertySize,
                    item
                ) == Ok
        )
        {
            UINT* delays =
                reinterpret_cast<UINT*>(
                    item->value
                );

            UINT count =
                item->length /
                sizeof(UINT);

            UINT n =
                count <
                    state->frameCount
                ? count
                : state->frameCount;

            for (
                UINT i = 0;
                i < n;
                ++i
            )
            {
                UINT delay =
                    delays[i] * 10;

                if (delay < 20)
                    delay = 100;

                state->frameDelay[i] =
                    delay;
            }
        }
    }
    state->image->
        SelectActiveFrame(
            &FrameDimensionTime,
            0
        );


    DWORD now =
        GetTickCount();

    state->nextFrameTick =
        now +
        state->frameDelay[0];


    return state;
}

BOOL ParseRichEditMessage(HWND hRichEdit,ChatMessage& message)
{
    message.parts.clear();
    if (!hRichEdit)
        return FALSE;
    int textLength =GetWindowTextLengthW(hRichEdit);
    std::vector<wchar_t> buffer(textLength + 1,L'\0');
    if (textLength > 0)
    {
        GetWindowTextW(hRichEdit,buffer.data(),textLength + 1);
    }
    std::wstring fullText(buffer.data());
    IRichEditOle* richOle =NULL;
    SendMessageW(hRichEdit,EM_GETOLEINTERFACE,0,(LPARAM)&richOle);
    if (!richOle)
    {
        if (!fullText.empty())
        {
            MessagePart part;
            part.type =MessagePartType::Text;
            part.text =fullText;
            message.parts.push_back(std::move(part));
            return TRUE;
        }
        return FALSE;
    }
    LONG objectCount =richOle->GetObjectCount();
    struct OleInfo
    {
        LONG cp;
        std::wstring imagePath;
        LONG width;
        LONG height;
    };
    std::vector<OleInfo> objects;
    for (LONG i = 0;i < objectCount;++i)
    {
        REOBJECT object = {};
        object.cbStruct =sizeof(REOBJECT);
        HRESULT hr =richOle->GetObject(i,&object,REO_GETOBJ_POLEOBJ);
        if (FAILED(hr) ||!object.poleobj)
        {
            continue;
        }
        CLSID clsid = {};
        BOOL isOurImage =FALSE;
        if (SUCCEEDED(object.poleobj->GetUserClassID(&clsid)))
        {
            isOurImage =IsEqualCLSID(clsid,CLSID_RichEditImage);
        }
        if (isOurImage)
        {
            RichEditImage* image =static_cast<RichEditImage*>(object.poleobj);
            OleInfo info;
            info.cp =object.cp;
            info.imagePath =image->GetFileName();
            info.width =image->GetPixelWidth();
            info.height =image->GetPixelHeight();
            objects.push_back(std::move(info));
        }
        object.poleobj->Release();
    }
    richOle->Release();


    for (
        size_t i = 0;
        i < objects.size();
        ++i
    )
    {
        for (
            size_t j = i + 1;
            j < objects.size();
            ++j
        )
        {
            if (
                objects[j].cp <
                objects[i].cp
            )
            {
                OleInfo temp =
                    std::move(
                        objects[i]
                    );

                objects[i] =
                    std::move(
                        objects[j]
                    );

                objects[j] =
                    std::move(
                        temp
                    );
            }
        }
    }

    LONG currentPos = 0;


    for (
        size_t i = 0;
        i < objects.size();
        ++i
    )
    {
        OleInfo& object =
            objects[i];

        if (
            object.cp >
            currentPos
        )
        {
            LONG count =
                object.cp -
                currentPos;

            if (
                currentPos >= 0 &&
                currentPos <
                    (LONG)fullText.size()
            )
            {
                LONG available =
                    (LONG)fullText.size() -
                    currentPos;

                if (count > available)
                    count = available;

                if (count > 0)
                {
                    std::wstring text =
                        fullText.substr(
                            currentPos,
                            count
                        );

                    std::wstring cleanText;

                    for (
                        wchar_t ch :
                        text
                    )
                    {
                        if (ch != 0xFFFC)
                        {
                            cleanText +=
                                ch;
                        }
                    }

                    if (!cleanText.empty())
                    {
                        MessagePart part;

                        part.type =
                            MessagePartType::Text;

                        part.text =
                            cleanText;

                        message.parts.push_back(
                            std::move(part)
                        );
                    }
                }
            }
        }
        MessagePart imagePart;

        imagePart.type =
            MessagePartType::Gif;

        imagePart.imagePath =
            object.imagePath;

        imagePart.width =
            object.width;

        imagePart.height =
            object.height;

        if (imagePart.width <= 0)
            imagePart.width = 32;

        if (imagePart.height <= 0)
            imagePart.height = 32;


        imagePart.gif =
            CreateGifState(
                imagePart.imagePath
            );

        if (imagePart.gif)
        {
            message.parts.push_back(
                std::move(imagePart)
            );
        }

        currentPos =
            object.cp + 1;
    }

    if (
        currentPos <
        (LONG)fullText.size()
    )
    {
        std::wstring text =
            fullText.substr(
                currentPos
            );

        std::wstring cleanText;

        for (
            wchar_t ch :
            text
        )
        {
            if (ch != 0xFFFC)
            {
                cleanText +=
                    ch;
            }
        }

        if (!cleanText.empty())
        {
            MessagePart part;

            part.type =
                MessagePartType::Text;

            part.text =
                cleanText;

            message.parts.push_back(
                std::move(part)
            );
        }
    }

    return !message.parts.empty();
}

void DestroyGifState(GifState*& state)
{
    if (!state)
        return;
    if (state->image)
    {
        delete state->image;
        state->image = NULL;
    }
    state->frameDelay.clear();
    delete state;
    state = NULL;
}

static BOOL SerializeInputToPlainText(HWND hInput,std::string& result)
{
    result.clear();
    ChatMessage parsed;
    if (!ParseRichEditMessage(hInput,parsed))
    {
        return FALSE;
    }
    for (size_t i = 0;i < parsed.parts.size();++i)
    {
        MessagePart& part =parsed.parts[i];
        if (part.type ==MessagePartType::Text)
        {
            result +=WideToAnsi(part.text);
        }
        else if (part.type ==MessagePartType::Gif)        {
            const char* code =FindEmojiCodeByPath(part.imagePath);
            if (code)
            {
                result +=code;
            }
        }
        if (part.gif)
        {
            DestroyGifState(part.gif);
        }
    }
    return !result.empty();
}

LRESULT CALLBACK EmojiPanelProc(HWND hWnd,UINT uMsg,WPARAM wParam,LPARAM lParam)
{
    ChatWindowContext* ctx =reinterpret_cast<ChatWindowContext*>(GetWindowLongPtrW(hWnd,GWLP_USERDATA));
    switch (uMsg)
    {
    case WM_NCCREATE:
    {
        CREATESTRUCTW* cs =reinterpret_cast<CREATESTRUCTW*>(lParam);
        if (!cs)
            return FALSE;
        ctx =reinterpret_cast<ChatWindowContext*>(cs->lpCreateParams);
        if (!ctx)
            return FALSE;
        SetWindowLongPtrW(hWnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(ctx));
        return TRUE;
    }
    case WM_LBUTTONDOWN:
    {
        if (!ctx)
            return 0;

        int mouseX =
            GET_X_LPARAM(lParam);

        int mouseY =
            GET_Y_LPARAM(lParam);

        int index =
            HitTestEmoji(
                mouseX,
                mouseY);

        if (index >= 0)
        {
            ShowWindow(
                hWnd,
                SW_HIDE);

            InsertEmojiFromPanel(
                ctx,
                index);

            if (ctx->hInput)
            {
                SetFocus(
                    ctx->hInput);
            }
        }

        return 0;
    }
    case WM_PAINT:
    {
        PAINTSTRUCT ps = {};

        HDC hdc =
            BeginPaint(
                hWnd,
                &ps
            );

        if (!hdc)
            return 0;

        RECT rc = {};

        GetClientRect(
            hWnd,
            &rc
        );

        int width =
            rc.right -
            rc.left;

        int height =
            rc.bottom -
            rc.top;

        if (
            width <= 0 ||
            height <= 0
        )
        {
            EndPaint(
                hWnd,
                &ps
            );

            return 0;
        }
        HDC memDC =
            CreateCompatibleDC(
                hdc
            );

        if (!memDC)
        {
            EndPaint(
                hWnd,
                &ps
            );

            return 0;
        }

        HBITMAP memBitmap =
            CreateCompatibleBitmap(
                hdc,
                width,
                height
            );

        if (!memBitmap)
        {
            DeleteDC(
                memDC
            );

            EndPaint(
                hWnd,
                &ps
            );

            return 0;
        }

        HBITMAP oldBitmap =
            (HBITMAP)SelectObject(
                memDC,
                memBitmap
            );
        HBRUSH background =
            CreateSolidBrush(
                RGB(
                    255,
                    255,
                    255
                )
            );

        FillRect(
            memDC,
            &rc,
            background
        );

        DeleteObject(
            background
        );
        {
            Gdiplus::Graphics graphics(
                memDC
            );

            graphics.SetInterpolationMode(
                Gdiplus::InterpolationModeHighQualityBicubic
            );

            graphics.SetPixelOffsetMode(
                Gdiplus::PixelOffsetModeHighQuality
            );

            for (
                int i = 0;
                i < g_emojiCount;
                ++i
            )
            {
                if (
                    i >=
                    (int)g_emojiCache.size()
                )
                {
                    break;
                }

                Gdiplus::Image* image =
                    g_emojiCache[i].image;

                if (!image)
                    continue;

                int row =
                    i /
                    EMOJI_COLS;

                int col =
                    i %
                    EMOJI_COLS;

                int cellLeft =
                    EMOJI_PANEL_PADDING +
                    col *
                    EMOJI_CELL_SIZE;

                int cellTop =
                    EMOJI_PANEL_PADDING +
                    row *
                    EMOJI_CELL_SIZE;
                int x =
                    cellLeft +
                    (
                        EMOJI_CELL_SIZE -
                        EMOJI_SIZE
                    ) / 2;

                int y =
                    cellTop +
                    (
                        EMOJI_CELL_SIZE -
                        EMOJI_SIZE
                    ) / 2;
                graphics.DrawImage(
                    image,
                    Gdiplus::Rect(
                        x,
                        y,
                        EMOJI_SIZE,
                        EMOJI_SIZE
                    ),
                    0,
                    0,
                    image->GetWidth(),
                    image->GetHeight(),
                    Gdiplus::UnitPixel
                );
            }
        }
        HPEN borderPen =
            CreatePen(
                PS_SOLID,
                1,
                RGB(
                    210,
                    210,
                    210
                )
            );

        HBRUSH oldBrush =
            (HBRUSH)SelectObject(
                memDC,
                GetStockObject(
                    NULL_BRUSH
                )
            );

        HPEN oldPen =
            (HPEN)SelectObject(
                memDC,
                borderPen
            );

        Rectangle(
            memDC,
            0,
            0,
            width,
            height
        );

        SelectObject(
            memDC,
            oldPen
        );

        SelectObject(
            memDC,
            oldBrush
        );

        DeleteObject(
            borderPen
        );
        BitBlt(
            hdc,
            0,
            0,
            width,
            height,
            memDC,
            0,
            0,
            SRCCOPY
        );
        SelectObject(
            memDC,
            oldBitmap
        );

        DeleteObject(
            memBitmap
        );

        DeleteDC(
            memDC
        );

        EndPaint(
            hWnd,
            &ps
        );

        return 0;
    }
    case WM_ERASEBKGND:
        return 1;


    default:
        break;
    }

    return DefWindowProcW(
        hWnd,
        uMsg,
        wParam,
        lParam
    );
}

BOOL IsChatMessageVisible(ChatWindowContext* ctx,const ChatMessage& message)
{
    if (!ctx || !ctx->hHistory)
        return FALSE;

    RECT rc = {};

    GetClientRect(
        ctx->hHistory,
        &rc);

    int clientHeight =
        rc.bottom - rc.top;

    if (clientHeight <= 0)
        return FALSE;

    int visibleTop =
        ctx->historyScrollY;

    int visibleBottom =
        ctx->historyScrollY +
        clientHeight;

    if (message.layoutBottom <= visibleTop)
        return FALSE;

    if (message.layoutTop >= visibleBottom)
        return FALSE;

    return TRUE;
}

BOOL AdvanceGifFrames(ChatWindowContext* ctx)
{
    if (!ctx->hHistory)
        return FALSE;

    DWORD now =
        GetTickCount();

    BOOL changed =
        FALSE;

    for (
        size_t i = 0;
        i < ctx->messages.size();
        ++i
    )
    {
        ChatMessage& message =
            ctx->messages[i];

        BOOL visible =IsChatMessageVisible(ctx,message);

        for (
            size_t j = 0;
            j < message.parts.size();
            ++j
        )
        {
            MessagePart& part =
                message.parts[j];

            if (
                part.type !=
                    MessagePartType::Gif ||
                !part.gif ||
                !part.gif->image ||
                part.gif->frameCount <= 1
            )
            {
                continue;
            }

            GifState* state =
                part.gif;

            if (!visible)
            {
                state->paused =
                    TRUE;

                continue;
            }
            if (state->paused)
            {
                state->paused =
                    FALSE;

                UINT delay = 100;

                if (
                    state->currentFrame <
                    state->frameDelay.size()
                )
                {
                    delay =
                        state->frameDelay[
                            state->currentFrame
                        ];
                }

                if (delay < 20)
                    delay = 100;

                state->nextFrameTick =
                    now +
                    delay;

                continue;
            }
            if (
                (LONG)(
                    now -
                    state->nextFrameTick
                ) < 0
            )
            {
                continue;
            }
            state->currentFrame++;

            if (
                state->currentFrame >=
                state->frameCount
            )
            {
                state->currentFrame = 0;
            }

            state->image->
                SelectActiveFrame(
                    &FrameDimensionTime,
                    state->currentFrame
                );

            UINT delay =
                state->frameDelay[
                    state->currentFrame
                ];

            if (delay < 20)
                delay = 100;

            state->nextFrameTick =
                now +
                delay;

            changed =
                TRUE;
        }
    }

    return changed;
}

static BOOL ParseEmojiTextToMessage(const std::string& textA,ChatMessage& message)
{
    message.parts.clear();
    if (textA.empty())
        return FALSE;
    size_t pos = 0;
    size_t textStart = 0;
    while (pos < textA.size())
    {
        int matchedEmoji = -1;
        size_t matchedLength = 0;

        for (int i = 0;
             i < g_emojiCount;
             ++i)
        {
            const char* code =
                g_emojiList[i].alt;

            if (!code)
                continue;

            size_t codeLen =
                strlen(code);

            if (codeLen == 0)
                continue;

            if (pos + codeLen >
                textA.size())
            {
                continue;
            }

            if (textA.compare(
                    pos,
                    codeLen,
                    code) == 0)
            {
                matchedEmoji = i;
                matchedLength = codeLen;
                break;
            }
        }

        if (matchedEmoji < 0)
        {
            ++pos;
            continue;
        }
        if (pos > textStart)
        {
            std::string normalText =
                textA.substr(
                    textStart,
                    pos - textStart);

            MessagePart textPart;

            textPart.type =
                MessagePartType::Text;

            textPart.text =
                AnsiToWide(
                    normalText.c_str());

            if (!textPart.text.empty())
            {
                message.parts.push_back(
                    std::move(textPart));
            }
        }
        MessagePart emojiPart;

        emojiPart.type =
            MessagePartType::Gif;

        emojiPart.width =
            EMOJI_SIZE;

        emojiPart.height =
            EMOJI_SIZE;

        std::wstring fileName =
            AnsiToWide(
                g_emojiList[
                    matchedEmoji
                ].file);

        emojiPart.imagePath =L"emoji\\";
        emojiPart.imagePath +=fileName;

        emojiPart.gif =CreateGifState(emojiPart.imagePath);
        if (emojiPart.gif)
        {
            message.parts.push_back(
                std::move(emojiPart));
        }
        else
        {
            MessagePart fallback;

            fallback.type =
                MessagePartType::Text;

            std::string code =
                textA.substr(
                    pos,
                    matchedLength);

            fallback.text =
                AnsiToWide(
                    code.c_str());

            message.parts.push_back(
                std::move(fallback));
        }

        pos +=
            matchedLength;

        textStart =
            pos;
    }
    if (textStart <
        textA.size())
    {
        std::string normalText =
            textA.substr(
                textStart);

        MessagePart textPart;

        textPart.type =
            MessagePartType::Text;

        textPart.text =
            AnsiToWide(
                normalText.c_str());

        if (!textPart.text.empty())
        {
            message.parts.push_back(
                std::move(textPart));
        }
    }

    return !message.parts.empty();
}

void ClearChatMessages(ChatWindowContext* ctx)
{
    if (!ctx)
        return;

    for (size_t i = 0;
         i < ctx->messages.size();
         ++i)
    {
        ChatMessage& message =
            ctx->messages[i];

        for (size_t j = 0;
             j < message.parts.size();
             ++j)
        {
            MessagePart& part =
                message.parts[j];

            if (part.type ==
                    MessagePartType::Gif &&
                part.gif)
            {
                DestroyGifState(part.gif);
            }
        }

        message.parts.clear();
    }

    ctx->messages.clear();
}

int GetUIFontHeight(
    HDC hdc
)
{
    TEXTMETRICW tm = {};

    GetTextMetricsW(
        hdc,
        &tm
    );

    return
        tm.tmHeight +
        tm.tmExternalLeading;
}

int MeasureCharWidth(
    HDC hdc,
    wchar_t ch
)
{
    SIZE size = {};

    GetTextExtentPoint32W(
        hdc,
        &ch,
        1,
        &size
    );

    return size.cx;
}

int DrawChatMessage(
    HDC hdc,
    ChatMessage& message,
    int startY,
    int clientWidth)
{
    /*
     * 类微信左右布局参数。
     */
    const int sideMargin = 20;

    const int bubblePaddingX = 12;
    const int bubblePaddingY = 8;

    /*
     * 一条消息最多占窗口宽度 70%。
     */
    int maxBubbleWidth =
        clientWidth * 70 / 100;

    if (maxBubbleWidth < 80)
        maxBubbleWidth = 80;

    /*
     * 防止小窗口下越界。
     */
    int absoluteMax =
        clientWidth -
        sideMargin * 2;

    if (maxBubbleWidth >
        absoluteMax)
    {
        maxBubbleWidth =
            absoluteMax;
    }

    int textHeight =
        GetUIFontHeight(hdc);

    if (textHeight <= 0)
        textHeight = 20;

    struct LineItem
    {
        MessagePartType type;

        wchar_t ch;

        MessagePart* part;

        int width;
        int height;
    };

    struct MessageLine
    {
        std::vector<LineItem> items;

        int width;
        int height;
    };

    std::vector<MessageLine> lines;

    MessageLine currentLine;

    currentLine.width = 0;
    currentLine.height = textHeight;

    int contentMaxWidth =
        maxBubbleWidth -
        bubblePaddingX * 2;

    if (contentMaxWidth < 10)
        contentMaxWidth = 10;

    /*
     * 把当前行提交到 lines。
     */
    auto flushLine =
        [&]()
    {
        if (currentLine.items.empty())
            return;

        lines.push_back(
            std::move(currentLine));

        currentLine =
            MessageLine();

        currentLine.width = 0;
        currentLine.height =
            textHeight;
    };

    /*
     * ==================================================
     * 第一阶段：
     * 对 Text / Gif 进行 inline 布局。
     * ==================================================
     */
    for (size_t i = 0;
         i < message.parts.size();
         ++i)
    {
        MessagePart& part =
            message.parts[i];

        if (part.type ==
            MessagePartType::Text)
        {
            for (size_t n = 0;
                 n < part.text.size();
                 ++n)
            {
                wchar_t ch =
                    part.text[n];

                if (ch == L'\r')
                    continue;

                if (ch == L'\n')
                {
                    flushLine();
                    continue;
                }

                int charWidth =
                    MeasureCharWidth(
                        hdc,
                        ch);

                /*
                 * 当前行放不下，换行。
                 */
                if (!currentLine.items.empty() &&
                    currentLine.width +
                        charWidth >
                        contentMaxWidth)
                {
                    flushLine();
                }

                LineItem item = {};

                item.type =
                    MessagePartType::Text;

                item.ch = ch;
                item.part = NULL;

                item.width =
                    charWidth;

                item.height =
                    textHeight;

                currentLine.items.push_back(
                    item);

                currentLine.width +=
                    charWidth;
            }
        }
        else if (part.type ==
                 MessagePartType::Gif)
        {
            int imageWidth =
                (int)part.width;

            int imageHeight =
                (int)part.height;

            if (imageWidth <= 0)
                imageWidth = EMOJI_SIZE;

            if (imageHeight <= 0)
                imageHeight = EMOJI_SIZE;

            /*
             * 如果以后有大图片，也限制在气泡宽度内。
             */
            if (imageWidth >
                contentMaxWidth)
            {
                double scale =
                    (double)contentMaxWidth /
                    (double)imageWidth;

                imageWidth =
                    contentMaxWidth;

                imageHeight =
                    (int)(
                        imageHeight *
                        scale);

                if (imageHeight < 1)
                    imageHeight = 1;
            }

            /*
             * Text + GIF 保持同行。
             * 只有剩余宽度不够才换行。
             */
            if (!currentLine.items.empty() &&
                currentLine.width +
                    imageWidth >
                    contentMaxWidth)
            {
                flushLine();
            }

            LineItem item = {};

            item.type =
                MessagePartType::Gif;

            item.ch = 0;

            item.part =
                &part;

            item.width =
                imageWidth;

            item.height =
                imageHeight;

            currentLine.items.push_back(
                item);

            currentLine.width +=
                imageWidth;

            if (imageHeight >
                currentLine.height)
            {
                currentLine.height =
                    imageHeight;
            }
        }
    }

    flushLine();

    if (lines.empty())
        return startY;

    /*
     * ==================================================
     * 第二阶段：
     * 计算真正消息内容尺寸。
     * ==================================================
     */
    int contentWidth = 0;
    int contentHeight = 0;

    for (size_t i = 0;
         i < lines.size();
         ++i)
    {
        if (lines[i].width >
            contentWidth)
        {
            contentWidth =
                lines[i].width;
        }

        contentHeight +=
            lines[i].height;
    }

    int bubbleWidth =
        contentWidth +
        bubblePaddingX * 2;

    int bubbleHeight =
        contentHeight +
        bubblePaddingY * 2;

    if (bubbleWidth < 40)
        bubbleWidth = 40;

    if (bubbleWidth >
        maxBubbleWidth)
    {
        bubbleWidth =
            maxBubbleWidth;
    }

    /*
     * ==================================================
     * 第三阶段：
     * 根据 outgoing 决定左右位置。
     *
     * received:
     *      | [bubble]
     *
     * outgoing:
     *                [bubble] |
     * ==================================================
     */
    int bubbleLeft;

    if (message.outgoing)
    {
        /*
         * 自己发送：
         * 靠右。
         */
        bubbleLeft =
            clientWidth -
            sideMargin -
            bubbleWidth;
    }
    else
    {
        /*
         * 对方发送：
         * 靠左。
         */
        bubbleLeft =
            sideMargin;
    }

    /*
     * 最低边界保护。
     */
    if (bubbleLeft < sideMargin)
    {
        bubbleLeft =
            sideMargin;
    }

    int bubbleTop =
        startY;

    int bubbleRight =
        bubbleLeft +
        bubbleWidth;

    int bubbleBottom =
        bubbleTop +
        bubbleHeight;

    /*
     * ==================================================
     * 第四阶段：
     * 气泡颜色。
     * ==================================================
     */

    COLORREF bubbleColor;

    COLORREF borderColor;

    if (message.outgoing)
    {
        /*
         * 自己：
         * 类微信浅绿色。
         */
        bubbleColor =
            RGB(
                149,
                236,
                105);

        borderColor =
            RGB(
                140,
                220,
                96);
    }
    else
    {
        /*
         * 对方：
         * 白色。
         */
        bubbleColor =
            RGB(
                255,
                255,
                255);

        borderColor =
            RGB(
                232,
                232,
                232);
    }

    HBRUSH bubbleBrush =
        CreateSolidBrush(
            bubbleColor);

    HPEN bubblePen =
        CreatePen(
            PS_SOLID,
            1,
            borderColor);

    HBRUSH oldBrush =
        (HBRUSH)SelectObject(
            hdc,
            bubbleBrush);

    HPEN oldPen =
        (HPEN)SelectObject(
            hdc,
            bubblePen);

    RoundRect(
        hdc,
        bubbleLeft,
        bubbleTop,
        bubbleRight,
        bubbleBottom,
        12,
        12);

    SelectObject(
        hdc,
        oldBrush);

    SelectObject(
        hdc,
        oldPen);

    DeleteObject(
        bubbleBrush);

    DeleteObject(
        bubblePen);

    /*
     * 正文保持深色。
     */
    SetTextColor(
        hdc,
        RGB(
            30,
            30,
            30));

    SetBkMode(
        hdc,
        TRANSPARENT);

    /*
     * GIF 绘制对象。
     */
    Graphics graphics(
        hdc);

    graphics.SetInterpolationMode(
        InterpolationModeHighQualityBicubic);

    /*
     * ==================================================
     * 第五阶段：
     * 绘制 Text + GIF。
     * ==================================================
     */

    int drawY =
        bubbleTop +
        bubblePaddingY;

    for (size_t lineIndex = 0;
         lineIndex < lines.size();
         ++lineIndex)
    {
        MessageLine& line =
            lines[lineIndex];

        /*
         * 内容永远从气泡左 padding 开始。
         *
         * 即使是自己的右侧消息，
         * 内容本身也保持自然左对齐，
         * 只移动整个 bubble。
         */
        int drawX =
            bubbleLeft +
            bubblePaddingX;

        for (size_t itemIndex = 0;
             itemIndex <
                 line.items.size();
             ++itemIndex)
        {
            LineItem& item =
                line.items[
                    itemIndex];

            if (item.type ==
                MessagePartType::Text)
            {
                int textY =
                    drawY +
                    (
                        line.height -
                        textHeight
                    ) / 2;

                TextOutW(
                    hdc,
                    drawX,
                    textY,
                    &item.ch,
                    1);
            }
            else
            {
                MessagePart* part =
                    item.part;

                if (part &&
                    part->gif &&
                    part->gif->image)
                {
                    int imageY =
                        drawY +
                        (
                            line.height -
                            item.height
                        ) / 2;

                    graphics.DrawImage(
                        part->gif->image,
                        drawX,
                        imageY,
                        item.width,
                        item.height);
                }
            }

            drawX +=
                item.width;
        }

        drawY +=
            line.height;
    }

    return bubbleBottom;
}

void ClampHistoryScroll(ChatWindowContext* ctx)
{
    if (!ctx->hHistory)
        return;

    RECT rc = {};

    GetClientRect(
        ctx->hHistory,
        &rc
    );

    int clientHeight =
        rc.bottom -
        rc.top;

    int maxScroll =
        ctx->historyContentHeight -
        clientHeight;

    if (maxScroll < 0)
        maxScroll = 0;

    if (ctx->historyScrollY < 0)
        ctx->historyScrollY = 0;

    if (
        ctx->historyScrollY >
        maxScroll
    )
    {
        ctx->historyScrollY =
            maxScroll;
    }
}

void ScrollHistoryToBottom(ChatWindowContext* ctx)
{
    if (!ctx->hHistory)
        return;

    RECT rc = {};

    GetClientRect(
        ctx->hHistory,
        &rc
    );

    int clientHeight =
        rc.bottom -
        rc.top;

    int maxScroll =
        ctx->historyContentHeight -
        clientHeight;

    if (maxScroll < 0)
        maxScroll = 0;

    ctx->historyScrollY =
        maxScroll;

    InvalidateRect(
        ctx->hHistory,
        NULL,
        FALSE
    );
}

LRESULT CALLBACK ChatHistoryProc(
    HWND hWnd,
    UINT uMsg,
    WPARAM wParam,
    LPARAM lParam)
{
    ChatWindowContext* ctx =
        reinterpret_cast<ChatWindowContext*>(
            GetWindowLongPtrW(
                hWnd,
                GWLP_USERDATA));

    switch (uMsg)
    {
    case WM_NCCREATE:
    {
        CREATESTRUCTW* cs =
            reinterpret_cast<CREATESTRUCTW*>(
                lParam);

        if (!cs)
            return FALSE;

        ctx =
            reinterpret_cast<ChatWindowContext*>(
                cs->lpCreateParams);

        if (!ctx)
            return FALSE;

        SetWindowLongPtrW(
            hWnd,
            GWLP_USERDATA,
            reinterpret_cast<LONG_PTR>(ctx));

        return TRUE;
    }

    case WM_CREATE:
    {
        if (!ctx)
            return -1;

        SetTimer(
            hWnd,
            TIMER_GIF,
            20,
            NULL);

        return 0;
    }
    case WM_TIMER:
    {
        if (!ctx)
            return 0;

        if (wParam == TIMER_GIF)
        {
            if (AdvanceGifFrames(ctx))
            {
                InvalidateRect(
                    hWnd,
                    NULL,
                    FALSE);
            }
        }

        return 0;
    }
    case WM_MOUSEWHEEL:
    {
        int delta =GET_WHEEL_DELTA_WPARAM(wParam);
        int scrollPixels =MulDiv(delta,60,WHEEL_DELTA);
        ctx->historyScrollY -=scrollPixels;
        ClampHistoryScroll(ctx);
        InvalidateRect(hWnd,NULL,FALSE);
        return 0;
    }
    case WM_SIZE:
    {
        ClampHistoryScroll(ctx);
        InvalidateRect(hWnd,NULL,FALSE);
        return 0;
    }
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc =BeginPaint(hWnd,&ps);
        RECT rc = {};
        GetClientRect(hWnd,&rc);
        int width =rc.right -rc.left;
        int height =rc.bottom -rc.top;
        if (width <= 0 ||height <= 0)
        {
            EndPaint(hWnd,&ps);
            return 0;
        }
        HDC memDC =
            CreateCompatibleDC(
                hdc
            );

        if (!memDC)
        {
            EndPaint(
                hWnd,
                &ps
            );

            return 0;
        }

        HBITMAP memBitmap =
            CreateCompatibleBitmap(
                hdc,
                width,
                height
            );

        if (!memBitmap)
        {
            DeleteDC(
                memDC
            );

            EndPaint(
                hWnd,
                &ps
            );

            return 0;
        }

        HBITMAP oldBitmap =
            (HBITMAP)SelectObject(
                memDC,
                memBitmap
            );
        HBRUSH background =
            CreateSolidBrush(
                RGB(
                    245,
                    245,
                    245
                )
            );

        FillRect(
            memDC,
            &rc,
            background
        );

        DeleteObject(
            background
        );
        HFONT oldFont =
            NULL;

        if (g_hUIFont)
        {
            oldFont =
                (HFONT)SelectObject(
                    memDC,
                    g_hUIFont
                );
        }

        SetBkMode(
            memDC,
            TRANSPARENT
        );

        SetTextColor(
            memDC,
            RGB(
                30,
                30,
                30
            )
        );

        int y =16 -ctx->historyScrollY;
        for (size_t i = 0;i < ctx->messages.size();++i)
        {
            ChatMessage& message =ctx->messages[i];
            message.layoutTop =y +ctx->historyScrollY;
            y =DrawChatMessage(memDC,message,y,width);
            message.layoutBottom =y +ctx->historyScrollY;
            y += 12;
        }

        ctx->historyContentHeight =
            y +
            ctx->historyScrollY +
            4;

        if (
            ctx->historyContentHeight <
            0
        )
        {
            ctx->historyContentHeight = 0;
        }
        BitBlt(
            hdc,
            0,
            0,
            width,
            height,
            memDC,
            0,
            0,
            SRCCOPY
        );
        if (oldFont)
        {
            SelectObject(
                memDC,
                oldFont
            );
        }

        SelectObject(
            memDC,
            oldBitmap
        );

        DeleteObject(
            memBitmap
        );

        DeleteDC(
            memDC
        );

        EndPaint(
            hWnd,
            &ps
        );

        return 0;
    }

    case WM_ERASEBKGND:
        return 1;
    case WM_DESTROY:
    {
        KillTimer(hWnd,TIMER_GIF);
        return 0;
    }

    default:
        break;
    }

    return DefWindowProcW(
        hWnd,
        uMsg,
        wParam,
        lParam
    );
}

BOOL RegisterEmojiPanelClass()
{
    WNDCLASSW wc = {};
    wc.lpfnWndProc =EmojiPanelProc;
    wc.hInstance =g_chatInstance;
    wc.lpszClassName =EMOJI_PANEL_CLASS;
    wc.hCursor =LoadCursorW(NULL,IDC_HAND);
    wc.hbrBackground =NULL;
    return RegisterClassW(&wc) != 0;
}


static BOOL CreateEmojiPanel(ChatWindowContext* ctx)
{
    if (!ctx || !ctx->hwnd)
        return FALSE;
    if (ctx->hEmojiPanel && IsWindow(ctx->hEmojiPanel))
    {
        return TRUE;
    }
    ctx->hEmojiPanel =CreateWindowExW(WS_EX_TOOLWINDOW,EMOJI_PANEL_CLASS,L"",WS_POPUP | WS_BORDER,0,0,EMOJI_PANEL_WIDTH,EMOJI_PANEL_HEIGHT,ctx->hwnd,NULL,g_chatInstance,ctx);
    return ctx->hEmojiPanel != NULL;
}

void ShowEmojiPanel(ChatWindowContext* ctx)
{
    if (!ctx ||
        !ctx->hEmojiPanel ||
        !ctx->hEmojiButton)
    {
        return;
    }

    if (IsWindowVisible(
            ctx->hEmojiPanel))
    {
        ShowWindow(
            ctx->hEmojiPanel,
            SW_HIDE);

        return;
    }

    RECT buttonRect = {};

    GetWindowRect(
        ctx->hEmojiButton,
        &buttonRect);

    int x =
        buttonRect.left;

    int y =
        buttonRect.top -
        EMOJI_PANEL_HEIGHT -
        2;

    int screenWidth =
        GetSystemMetrics(
            SM_CXSCREEN);

    int screenHeight =
        GetSystemMetrics(
            SM_CYSCREEN);

    if (x + EMOJI_PANEL_WIDTH >
        screenWidth)
    {
        x =
            screenWidth -
            EMOJI_PANEL_WIDTH;
    }

    if (x < 0)
        x = 0;

    if (y < 0)
    {
        y =
            buttonRect.bottom + 2;
    }

    if (y + EMOJI_PANEL_HEIGHT >
        screenHeight)
    {
        y =
            screenHeight -
            EMOJI_PANEL_HEIGHT;
    }

    if (y < 0)
        y = 0;

    SetWindowPos(
        ctx->hEmojiPanel,
        HWND_TOP,
        x,
        y,
        EMOJI_PANEL_WIDTH,
        EMOJI_PANEL_HEIGHT,
        SWP_SHOWWINDOW |
        SWP_NOACTIVATE);

    InvalidateRect(
        ctx->hEmojiPanel,
        NULL,
        FALSE);
}

BOOL RegisterChatHistoryClass()
{
    WNDCLASSW wc = {};

    wc.lpfnWndProc =
        ChatHistoryProc;

    wc.hInstance =
        g_chatInstance;

    wc.lpszClassName =
        CHAT_HISTORY_CLASS;

    wc.hCursor =
        LoadCursorW(
            NULL,
            IDC_ARROW
        );

    wc.hbrBackground =
        NULL;


    return RegisterClassW(&wc) != 0;
}

static void LayoutChatWindow(ChatWindowContext* ctx)
{
    if (!ctx || !ctx->hwnd)
        return;
    RECT rc = {};
    GetClientRect(ctx->hwnd,&rc);
    int width =rc.right - rc.left;
    int height =rc.bottom - rc.top;
    if (width <= 0 || height <= 0)
        return;
    int bottomHeight =TOOLBAR_HEIGHT +INPUT_HEIGHT +SEND_AREA_HEIGHT;
    int historyHeight =height - bottomHeight;
    if (historyHeight < 80)
        historyHeight = 80;
    MoveWindow(ctx->hHistory,0,0,width,historyHeight,TRUE);
    int toolbarY =historyHeight;
    MoveWindow(ctx->hToolbar,0,toolbarY,width,TOOLBAR_HEIGHT,TRUE);
    int bx = 4;
    if (ctx->hEmojiButton)
    {
        int buttonWidth =ctx->emojiButtonWidth;
        int buttonHeight =ctx->emojiButtonHeight;
        if (buttonWidth <= 0)
            buttonWidth = TOOL_BUTTON_WIDTH;
        if (buttonHeight <= 0)
            buttonHeight = TOOL_BUTTON_HEIGHT;
        int buttonY =toolbarY +(TOOLBAR_HEIGHT -buttonHeight) / 2;
        MoveWindow(ctx->hEmojiButton,bx,buttonY,buttonWidth,buttonHeight,TRUE);
        bx +=buttonWidth + 4;
    }
    if (ctx->hImageButton)
    {
        int buttonWidth = ctx->imageButtonWidth;
        int buttonHeight = ctx->imageButtonHeight;

        if (buttonWidth <= 0)
            buttonWidth = TOOL_BUTTON_WIDTH;

        if (buttonHeight <= 0)
            buttonHeight = TOOL_BUTTON_HEIGHT;

        int buttonY =
            toolbarY +
            (TOOLBAR_HEIGHT - buttonHeight) / 2;

        MoveWindow(
            ctx->hImageButton,
            bx,
            buttonY,
            buttonWidth,
            buttonHeight,
            TRUE);

        bx += buttonWidth + 4;
    }

    if (ctx->hZtbButton)
    {
        int buttonWidth = ctx->ztbButtonWidth;
        int buttonHeight = ctx->ztbButtonHeight;

        if (buttonWidth <= 0)
            buttonWidth = TOOL_BUTTON_WIDTH;

        if (buttonHeight <= 0)
            buttonHeight = TOOL_BUTTON_HEIGHT;

        int buttonY =
            toolbarY +
            (TOOLBAR_HEIGHT - buttonHeight) / 2;

        MoveWindow(
            ctx->hZtbButton,
            bx,
            buttonY,
            buttonWidth,
            buttonHeight,
            TRUE);

        bx += buttonWidth + 4;
    }
    int inputY =toolbarY +TOOLBAR_HEIGHT;
    MoveWindow(ctx->hInput,CHAT_MARGIN,inputY + 3,width -CHAT_MARGIN * 2,INPUT_HEIGHT - 6,TRUE);
    int sendY =inputY +INPUT_HEIGHT;
    MoveWindow(ctx->hSendButton,width -SEND_BUTTON_WIDTH -CHAT_MARGIN,sendY +(SEND_AREA_HEIGHT -SEND_BUTTON_HEIGHT) / 2,SEND_BUTTON_WIDTH,SEND_BUTTON_HEIGHT,TRUE);
}

static void SendCurrentMessage(ChatWindowContext* ctx)
{
    if (!ctx || !ctx->hInput || !g_chatApi.P2PSendMessage)
    {
        return;
    }
    std::string sendText;
    if (!SerializeInputToPlainText(ctx->hInput,sendText))
    {
        return;
    }
    if (sendText.size() > 4096)
    {
        MessageBoxW(ctx->hwnd,L"消息超过 4096 字节，无法发送。",L"聊天",MB_OK | MB_ICONWARNING);
        return;
    }
    int ret = 0;
    if (ctx->targetId ==DEBUG_CHAT_CLIENT_ID)
    {
        ret = 1;
    }
    else
    {
        ret =g_chatApi.P2PSendMessage(ctx->targetId,sendText.c_str());
    }
    if (ret != 1)
    {
        MessageBoxW(ctx->hwnd,L"消息发送失败。\n请检查服务器连接以及当前客户端状态。",L"聊天",MB_OK | MB_ICONWARNING);
        return;
    }
    ChatMessage msg;
    msg.outgoing = true;
    msg.senderId = 0;
    msg.senderName = L"我";
    if (!ParseEmojiTextToMessage(sendText,msg))
    {
        return;
    }
    ctx->messages.push_back(std::move(msg));
    SetWindowTextW(ctx->hInput,L"");
    if (ctx->hHistory)
    {
        InvalidateRect(ctx->hHistory,NULL,FALSE);
        UpdateWindow(ctx->hHistory);
        ScrollHistoryToBottom(ctx);
        UpdateWindow(ctx->hHistory);
    }
    if (ctx->targetId ==DEBUG_CHAT_CLIENT_ID)
    {
        SetTimer(ctx->hwnd,TIMER_DEBUG_REPLY,700,NULL);
    }

    SetFocus(ctx->hInput);
}

HWND ChatLayout_OpenChat(HWND hOwner,P2P_CLIENT_ID targetId,const char* account)
{
    if (!g_chatInitialized)
        return NULL;

    auto it =
        g_chatWindows.find(
            targetId);

    if (it != g_chatWindows.end())
    {
        ChatWindowContext* ctx =
            it->second;

        if (ctx &&
            ctx->hwnd &&
            IsWindow(ctx->hwnd))
        {
            ShowWindow(
                ctx->hwnd,
                SW_RESTORE);

            SetForegroundWindow(
                ctx->hwnd);

            return ctx->hwnd;
        }
    }

    ChatWindowContext* ctx =
        new ChatWindowContext();

    if (!ctx)
        return NULL;

    ctx->targetId =
        targetId;

    if (targetId == DEBUG_CHAT_CLIENT_ID)
    {
        ctx->debugReplies.push_back(
            WideToAnsi(
                L"我在"));

        ctx->debugReplies.push_back(
            WideToAnsi(
                L"刚看到你的消息") +
            std::string(
                g_emojiList[0].alt));

        ctx->debugReplies.push_back(
            WideToAnsi(
                L"在吗？我现在在线"));

        ctx->debugReplies.push_back(
            WideToAnsi(
                L"这个动画表情能看到吗") +
            std::string(
                g_emojiList[0].alt));

        ctx->debugReplies.push_back(
            WideToAnsi(
                L"这是滚动测试消息"));

        ctx->debugReplies.push_back(
            WideToAnsi(L"文字") +
            std::string(
                g_emojiList[0].alt) +
            WideToAnsi(L"文字") +
            std::string(
                g_emojiList[1].alt) +
            WideToAnsi(L"文字"));
    }

    ctx->accountA =account ? account : "";
    ctx->accountW =AnsiToWide(account);
    std::wstring title =L"与 ";
    if (!ctx->accountW.empty())
        title +=ctx->accountW;
    else
        title +=L"用户";
    title +=L" 聊天";
    const int chatWidth =780;
    const int chatHeight =650;
    const int screenMargin =20;
    RECT workArea = {};
    SystemParametersInfoW(SPI_GETWORKAREA,0,&workArea,0);
    int chatX =workArea.right -chatWidth -screenMargin;
    int chatY =workArea.top +screenMargin;
    if (chatX < workArea.left)
    {
        chatX =workArea.left;
    }
    if (chatY < workArea.top)
    {
        chatY =workArea.top;
    }
    HWND hwnd =CreateWindowExW(WS_EX_APPWINDOW,CHAT_WINDOW_CLASS,title.c_str(),WS_OVERLAPPEDWINDOW,chatX,chatY,chatWidth,chatHeight,hOwner,NULL,g_chatInstance,ctx);

    if (!hwnd)
    {
        delete ctx;
        return NULL;
    }
    SetWindowTextW(hwnd,title.c_str());
    g_chatWindows[targetId] =
        ctx;
    ShowWindow(hwnd,SW_SHOW);
    UpdateWindow(hwnd);
    return hwnd;
}

void ChatLayout_SetBusinessApi(const CHAT_BUSINESS_API* api)
{
    ZeroMemory(&g_chatApi,sizeof(g_chatApi));
    if (api)
    {
        g_chatApi =*api;
    }
}

static void AppendIncomingMessage(const P2P_CHAT_MESSAGE& received)
{
    auto it =g_chatWindows.find(received.senderId);
    ChatWindowContext* ctx = NULL;
    if (it == g_chatWindows.end())
    {
        HWND hwnd =ChatLayout_OpenChat(NULL,received.senderId,received.senderAccount);
        if (hwnd)
        {
            ctx =GetChatContext(hwnd);
        }
    }
    else
    {
        ctx =it->second;
    }
    if (!ctx)
        return;
    ChatMessage msg;
    msg.outgoing = false;
    msg.senderId = received.senderId;
    msg.senderName =AnsiToWide(received.senderAccount);
    if (!ParseEmojiTextToMessage(received.text,msg))
    {
        return;
    }
    ctx->messages.push_back(std::move(msg));
    if (ctx->hHistory)
    {
        InvalidateRect(ctx->hHistory,NULL,FALSE);
        UpdateWindow(ctx->hHistory);
        ScrollHistoryToBottom(ctx);
        UpdateWindow(ctx->hHistory);
    }
    if (ctx->hwnd)
    {
        ShowWindow(ctx->hwnd,SW_SHOW);
        if (IsIconic(ctx->hwnd))
        {
            ShowWindow(ctx->hwnd,SW_RESTORE);
        }
    }
}

static void DebugGenerateReply(ChatWindowContext* ctx)
{
    if (!ctx)
        return;
    if (ctx->targetId != DEBUG_CHAT_CLIENT_ID)
        return;
    if (ctx->debugReplies.empty())
        return;
    size_t index =ctx->debugReplyIndex %ctx->debugReplies.size();
    const std::string& reply =ctx->debugReplies[index];
    ctx->debugReplyIndex++;
    P2P_CHAT_MESSAGE received;
    ZeroMemory(&received,sizeof(received));
    received.senderId =DEBUG_CHAT_CLIENT_ID;
    std::string debugAccount =WideToAnsi(L"测试用户");
    strncpy(received.senderAccount,debugAccount.c_str(),sizeof(received.senderAccount) - 1);
    strncpy(received.text,reply.c_str(),sizeof(received.text) - 1);
    received.senderAccount[sizeof(received.senderAccount) - 1] = '\0';
    received.text[sizeof(received.text) - 1] = '\0';
    AppendIncomingMessage(received);
}

static LRESULT CALLBACK ChatWindowProc(HWND hwnd,UINT msg,WPARAM wParam,LPARAM lParam)
{
    ChatWindowContext* ctx = GetChatContext(hwnd);
    switch (msg)
    {
    case WM_TIMER:
    {
        if (!ctx)
            return 0;
        if (wParam ==TIMER_DEBUG_REPLY)
        {
            KillTimer(hwnd,TIMER_DEBUG_REPLY);
            DebugGenerateReply(ctx);
            return 0;
        }
        break;
    }
    case WM_NCCREATE:
    {
        CREATESTRUCTW* cs =reinterpret_cast<CREATESTRUCTW*>(lParam);
        if (!cs)
            return FALSE;
        ChatWindowContext* newCtx =reinterpret_cast<ChatWindowContext*>(cs->lpCreateParams);
        if (!newCtx)
            return FALSE;
        newCtx->hwnd = hwnd;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(newCtx));
        return TRUE;
    }
    case WM_CREATE:
    {
        ctx = GetChatContext(hwnd);
        if (!ctx)
            return -1;
        if (!CreateChatControls(ctx))
            return -1;
        LayoutChatWindow(ctx);
        if (ctx->hInput)
        {
            SetFocus(ctx->hInput);
        }
        return 0;
    }

    case WM_SIZE:
    {
        if (ctx)
        {
            LayoutChatWindow(ctx);
        }
        return 0;
    }

    case WM_COMMAND:
    {
        if (!ctx)
            break;
        int controlId = LOWORD(wParam);
        int notifyCode = HIWORD(wParam);
        if (notifyCode == BN_CLICKED)
        {
            switch (controlId)
            {
            case IDC_SEND:
            {
                SendCurrentMessage(ctx);
                return 0;
            }
            case IDC_EMOJI:
            {
                ShowEmojiPanel(ctx);
                return 0;
            }
            case IDC_IMAGE:
            {
                SelectAndInsertImage(ctx);
                return 0;
            }
            case IDC_ZTB:
            {
                ScreenCaptureTool::ScreenCapture::StartCapture();
                return 0;
            }
            default:
                break;
            }
        }
        break;
    }

    case WM_CLOSE:
    {
        DestroyWindow(hwnd);
        return 0;
    }

    case WM_DESTROY:
    {
        if (ctx)
        {
            std::map<P2P_CLIENT_ID,ChatWindowContext*>::iterator it =g_chatWindows.find(ctx->targetId);
            if (it != g_chatWindows.end() &&it->second == ctx)
            {
                g_chatWindows.erase(it);
            }
            if (ctx->hEmojiPanel &&IsWindow(ctx->hEmojiPanel))
            {
                DestroyWindow(ctx->hEmojiPanel);
                ctx->hEmojiPanel =NULL;
            }
            ClearChatMessages(ctx);
            if (ctx->hEmojiButtonBitmap)
            {
                DeleteObject(ctx->hEmojiButtonBitmap);
                ctx->hEmojiButtonBitmap =NULL;
            }
            if (ctx->hImageButtonBitmap)
            {
                DeleteObject(ctx->hImageButtonBitmap);
                ctx->hImageButtonBitmap =NULL;
            }
            if (ctx->ztbButtonBitmap)
            {
                DeleteObject(ctx->ztbButtonBitmap);
                ctx->ztbButtonBitmap =NULL;
            }
            ctx->hHistory = NULL;
            ctx->hToolbar = NULL;
            ctx->hInput = NULL;
            ctx->hSendButton = NULL;
            ctx->hEmojiButton = NULL;
            ctx->hImageButton = NULL;
            ctx->hZtbButton = NULL;
            ctx->hEmojiPanel = NULL;
            SetWindowLongPtrW(hwnd,GWLP_USERDATA,0);
            delete ctx;
            ctx = NULL;
        }
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd,msg,wParam,lParam);
}

BOOL ChatLayout_Initialize(HINSTANCE hInstance,const CHAT_BUSINESS_API* api)
{
    if (g_chatInitialized)
    {
        ChatLayout_SetBusinessApi(api);
        return TRUE;
    }
    g_chatInstance =hInstance;
    ChatLayout_SetBusinessApi(api);
    g_hMsftEdit =LoadLibraryW(L"Msftedit.dll");
    if (!g_hMsftEdit)
        return FALSE;
    GdiplusStartupInput input;
    if (GdiplusStartup(&g_gdiplusToken,&input,NULL) != Ok)
    {
        FreeLibrary(g_hMsftEdit);
        g_hMsftEdit =NULL;
        return FALSE;
    }
    WNDCLASSW wc = {};
    wc.lpfnWndProc =ChatWindowProc;
    wc.hInstance =g_chatInstance;
    wc.lpszClassName =CHAT_WINDOW_CLASS;
    wc.hCursor =LoadCursorW(NULL,IDC_ARROW);
    wc.hbrBackground =(HBRUSH)(COLOR_WINDOW + 1);
    ATOM atom =RegisterClassW(&wc);
    if (!atom && GetLastError() !=ERROR_CLASS_ALREADY_EXISTS)
    {
        GdiplusShutdown(g_gdiplusToken);
        g_gdiplusToken = 0;
        FreeLibrary(g_hMsftEdit);
        g_hMsftEdit = NULL;
        return FALSE;
    }

    g_chatInitialized =TRUE;

    CreateUIFont();

    if (!RegisterChatHistoryClass())
    {
        DWORD err =
            GetLastError();

        if (err != ERROR_CLASS_ALREADY_EXISTS)
            return FALSE;
    }

    if (!RegisterEmojiPanelClass())
    {
        DWORD err =
            GetLastError();

        if (err != ERROR_CLASS_ALREADY_EXISTS)
            return FALSE;
    }

    LoadEmojiCache();
    return TRUE;
}

void ChatLayout_Uninitialize()
{
    std::vector<HWND> windows;
    for (auto it =
             g_chatWindows.begin();
         it !=
             g_chatWindows.end();
         ++it)
    {
        if (it->second &&
            it->second->hwnd)
        {
            windows.push_back(
                it->second->hwnd);
        }
    }

    for (size_t i = 0;
         i < windows.size();
         ++i)
    {
        if (IsWindow(
                windows[i]))
        {
            DestroyWindow(
                windows[i]);
        }
    }

    g_chatWindows.clear();

    DestroyEmojiCache();

    if (g_hUIFont)
    {
        DeleteObject(
            g_hUIFont);

        g_hUIFont =
            NULL;
    }

    if (g_gdiplusToken)
    {
        GdiplusShutdown(
            g_gdiplusToken);

        g_gdiplusToken = 0;
    }

    if (g_hMsftEdit)
    {
        FreeLibrary(
            g_hMsftEdit);

        g_hMsftEdit =
            NULL;
    }

    ZeroMemory(
        &g_chatApi,
        sizeof(g_chatApi));

    g_chatInitialized =
        FALSE;
}

void ChatLayout_OnClientListChanged()
{

}

void ChatLayout_OnDisconnected()
{

}


void ChatLayout_OnMessageAvailable()
{
    if (!g_chatApi.P2PGetMessage)
        return;
    P2P_CHAT_MESSAGE msg;
    while (true)
    {
        ZeroMemory(&msg,sizeof(msg));
        int ret =g_chatApi.P2PGetMessage(&msg);
        if (ret != 1)
            break;
        msg.senderAccount[sizeof(msg.senderAccount) - 1] = 0;
        msg.text[sizeof(msg.text) - 1] = 0;
        AppendIncomingMessage(msg);
    }
}

static BOOL CreateChatControls(ChatWindowContext* ctx)
{
    if (!ctx || !ctx->hwnd)
        return FALSE;

    ctx->hHistory =
        CreateWindowExW(
            0,
            CHAT_HISTORY_CLASS,
            L"",
            WS_CHILD |
            WS_VISIBLE |
            WS_CLIPCHILDREN,
            0, 0, 100, 100,
            ctx->hwnd,
            (HMENU)IDC_HISTORY,
            g_chatInstance,
            ctx);

    if (!ctx->hHistory)
        return FALSE;

    ctx->hToolbar =
        CreateWindowExW(
            0,
            L"STATIC",
            L"",
            WS_CHILD | WS_VISIBLE,
            0, 0, 100,
            TOOLBAR_HEIGHT,
            ctx->hwnd,
            (HMENU)IDC_TOOLBAR,
            g_chatInstance,
            NULL);

    ctx->hEmojiButtonBitmap =LoadToolbarPng(L"emoji\\t.png",ctx->emojiButtonWidth,ctx->emojiButtonHeight);
    ctx->hImageButtonBitmap =LoadToolbarPng(L"emoji\\e.png",ctx->imageButtonWidth,ctx->imageButtonHeight);
    ctx->ztbButtonBitmap =LoadToolbarPng(L"emoji\\ztb.png",ctx->ztbButtonWidth,ctx->ztbButtonHeight);

    ctx->hEmojiButton =
        CreateWindowExW(
            0,
            L"BUTTON",
            L"",
            WS_CHILD |
            WS_VISIBLE |
            BS_PUSHBUTTON |
            BS_BITMAP,
            0,
            0,
            0,
            0,
            ctx->hwnd,
            (HMENU)IDC_EMOJI,
            g_chatInstance,
            NULL);

    if (!ctx->hEmojiButton)
        return FALSE;

    if (ctx->hEmojiButtonBitmap)
    {
        SendMessageW(
            ctx->hEmojiButton,
            BM_SETIMAGE,
            IMAGE_BITMAP,
            (LPARAM)
                ctx->hEmojiButtonBitmap);
    }

    ctx->hImageButton =
        CreateWindowExW(
            0,
            L"BUTTON",
            L"",
            WS_CHILD |
            WS_VISIBLE |
            BS_PUSHBUTTON |
            BS_BITMAP,
            0,
            0,
            0,
            0,
            ctx->hwnd,
            (HMENU)IDC_IMAGE,
            g_chatInstance,
            NULL);

    if (!ctx->hImageButton)
        return FALSE;

    if (ctx->hImageButtonBitmap)
    {
        SendMessageW(ctx->hImageButton,BM_SETIMAGE,IMAGE_BITMAP,(LPARAM)ctx->hImageButtonBitmap);
    }

    ctx->hZtbButton =
        CreateWindowExW(
            0,
            L"BUTTON",
            L"",
            WS_CHILD |
            WS_VISIBLE |
            BS_PUSHBUTTON |
            BS_BITMAP,
            0,
            0,
            0,
            0,
            ctx->hwnd,
            (HMENU)IDC_ZTB,
            g_chatInstance,
            NULL);

    if (!ctx->hZtbButton)
        return FALSE;
    if (ctx->ztbButtonBitmap)
    {
        SendMessageW(ctx->hZtbButton,BM_SETIMAGE,IMAGE_BITMAP,(LPARAM)ctx->ztbButtonBitmap);
    }

    ctx->hInput = CreateWindowExW(WS_EX_CLIENTEDGE,L"RICHEDIT50W",L"",WS_CHILD | WS_VISIBLE | WS_VSCROLL |
            ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | ES_NOHIDESEL,0, 0, 100, 100,ctx->hwnd,(HMENU)IDC_INPUT,g_chatInstance,NULL);

    if (!ctx->hInput)
        return FALSE;

    ctx->hSendButton =
        CreateWindowExW(
            0,
            L"BUTTON",
            L"发送",
            WS_CHILD |
            WS_VISIBLE |
            WS_TABSTOP |
            BS_PUSHBUTTON,
            0, 0, 0, 0,
            ctx->hwnd,
            (HMENU)IDC_SEND,
            g_chatInstance,
            NULL);

    if (!ctx->hSendButton)
        return FALSE;
    if (!CreateEmojiPanel(ctx))
    {
        return FALSE;
    }
    SendMessageW(ctx->hInput,EM_EXLIMITTEXT,0,4096);
    return TRUE;
}