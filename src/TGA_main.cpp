#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
#include <windowsx.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

namespace fs = std::filesystem;
struct Image { int w=0,h=0,bpp=0; std::vector<uint8_t> bgra; };
static HWND win=nullptr, list=nullptr, status=nullptr;
static std::vector<fs::path> files;
static Image img;
static std::vector<uint8_t> displayPixels; // cached alpha compositing, not recalculated per mouse move
static int selected=-1, sidebar=260, topHeight=42;
static double zoom=1, panX=0, panY=0;
static bool fit=true, dragging=false;
static POINT dragStart{};
static double startX=0,startY=0;
static const int BOTTOM=26;
static std::wstring errorText;
static constexpr int ID_OPEN=101, ID_FOLDER=102, ID_PREV=103, ID_NEXT=104, ID_FIT=105, ID_LIST=106, ID_PNG=107, ID_JPEG=108;
static bool loadTGA(const fs::path& path,Image& out,std::wstring& err) {
    std::ifstream f(path,std::ios::binary);
    if(!f){err=L"无法打开文件";return false;}
    uint8_t h[18]{}; if(!f.read((char*)h,18)){err=L"TGA 文件头不完整";return false;}
    auto u16=[&](int i)->uint16_t{return uint16_t(h[i]|(uint16_t(h[i+1])<<8));};
    int idlen=h[0], cmap=h[1], type=h[2], cmfirst=u16(3), cmlen=u16(5), cmbits=h[7];
    int w=u16(12), height=u16(14), depth=h[16], desc=h[17];
    bool indexed=(type==1||type==9), gray=(type==3||type==11), rle=(type==9||type==10||type==11);
    if(!(indexed||gray||type==2||type==10) || w<=0||height<=0 || (desc&0xC0)) {err=L"不支持的 TGA 类型或尺寸";return false;}
    if((indexed && (!cmap || (depth!=8&&depth!=16))) || (!indexed&&cmap) ||
       (gray && depth!=8 && depth!=16) || (!indexed&&!gray&&depth!=16&&depth!=24&&depth!=32)) {
        err=L"不支持的色深或颜色表";return false;
    }
    if((uint64_t)w*height>50000000ULL){err=L"图片过大（超过 5000 万像素）";return false;}
    f.seekg(idlen,std::ios::cur); if(!f){err=L"无效的图像 ID";return false;}
    auto readExact=[&](uint8_t* p,int n)->bool {return bool(f.read((char*)p,n));};
    auto color=[&](const uint8_t* p,int bits,bool isGray)->uint32_t {
        uint8_t b=0,g=0,r=0,a=255;
        if(isGray){b=g=r=p[0];if(bits==16)a=p[1];}
        else if(bits==15||bits==16){uint16_t v=uint16_t(p[0]|(p[1]<<8));
            b=uint8_t(((v)&31)*255/31);g=uint8_t(((v>>5)&31)*255/31);r=uint8_t(((v>>10)&31)*255/31);
            if(bits==16 && (desc&15)>0) a=(v&0x8000)?255:0;
        } else {b=p[0];g=p[1];r=p[2];if(bits==32)a=p[3];}
        return uint32_t(b)|(uint32_t(g)<<8)|(uint32_t(r)<<16)|(uint32_t(a)<<24);
    };
    std::vector<uint32_t> palette;
    if(indexed){
        if(cmlen==0 || cmlen>65535 || !(cmbits==15||cmbits==16||cmbits==24||cmbits==32)){
            err=L"不支持的调色板";return false;
        }
        palette.resize(size_t(cmfirst)+cmlen,0);
        int n=(cmbits+7)/8;uint8_t px[4]{};
        for(int i=0;i<cmlen;i++){
            if(!readExact(px,n)){err=L"调色板数据不完整";return false;}
            palette[cmfirst+i]=color(px,cmbits,false);
        }
    }
    int n=(depth+7)/8; uint8_t px[4]{};
    Image temp;temp.w=w;temp.h=height;temp.bpp=depth;
    temp.bgra.resize(size_t(w)*height*4);
    bool right=(desc&0x10)!=0, top=(desc&0x20)!=0;
    size_t total=size_t(w)*height, pos=0;
    auto put=[&]()->bool {
        if(!readExact(px,n))return false;
        uint32_t v;
        if(indexed){unsigned ix=px[0]|(depth==16?unsigned(px[1])<<8:0);
            if(ix>=palette.size()||ix<static_cast<unsigned>(cmfirst))return false;
            v=palette[ix];
        }else v=color(px,depth,gray);
        size_t row=pos/w,col=pos%w;
        size_t y=top?row:height-1-row, x=right?w-1-col:col;
        size_t o=(y*w+x)*4;
        temp.bgra[o]=uint8_t(v);temp.bgra[o+1]=uint8_t(v>>8);
        temp.bgra[o+2]=uint8_t(v>>16);temp.bgra[o+3]=uint8_t(v>>24);
        ++pos;return true;
    };
    if(!rle){while(pos<total){if(!put()){err=L"像素数据不完整或调色板索引无效";return false;}}}
    else while(pos<total){
        uint8_t header=0;if(!readExact(&header,1)){err=L"RLE 数据不完整";return false;}
        size_t count=(header&127)+1;
        if(count>total-pos){err=L"RLE 数据越界";return false;}
        if(header&128){
            if(!readExact(px,n)){err=L"RLE 像素不完整";return false;}
            // Duplicate the encoded pixel by rewinding to its beginning for each destination.
            auto where=f.tellg();f.seekg(-n,std::ios::cur);
            for(size_t j=0;j<count;j++){
                if(!put()){err=L"RLE 像素或调色板无效";return false;}
                if(j+1<count)f.seekg(-n,std::ios::cur);
            }
            f.seekg(where);
        }else for(size_t j=0;j<count;j++)if(!put()){err=L"RLE 数据不完整或调色板无效";return false;}
    }
    out=std::move(temp);return true;
}
static RECT canvasRect(){RECT r{};GetClientRect(win,&r);r.left=sidebar;r.top=topHeight;r.bottom=std::max(r.top,r.bottom-BOTTOM);return r;}
static void setStatus(){
    std::wstring s;
    if(selected>=0&&selected<(int)files.size()){
        s=files[selected].filename().wstring()+L"  |  "+std::to_wstring(img.w)+L" x "+std::to_wstring(img.h)+
          L"  |  "+std::to_wstring(img.bpp)+L" bit  |  "+std::to_wstring(int(zoom*100+0.5))+L"%  |  "+
          std::to_wstring(selected+1)+L" / "+std::to_wstring(files.size());
    }else s=errorText.empty()?L"拖入 TGA 文件，或点击“打开文件夹”":errorText;
    SetWindowTextW(status,s.c_str());
}
static void rebuildDisplayPixels(){
    displayPixels.resize(img.bgra.size());
    for(int yy=0;yy<img.h;yy++)for(int xx=0;xx<img.w;xx++){
        size_t k=(size_t(yy)*img.w+xx)*4;int a=img.bgra[k+3];
        int c=(((xx/12)+(yy/12))&1)?175:215;
        for(int t=0;t<3;t++)displayPixels[k+t]=uint8_t((img.bgra[k+t]*a+c*(255-a)+127)/255);
        displayPixels[k+3]=255;
    }
}
static void fitImage(){
    if(img.w<=0)return;
    RECT r=canvasRect();double cw=std::max(1L,r.right-r.left),ch=std::max(1L,r.bottom-r.top);
    zoom=std::clamp(std::min(cw/img.w,ch/img.h),0.01,32.0);
    panX=panY=0;fit=true;setStatus();InvalidateRect(win,nullptr,FALSE);
}
static void chooseIndex(int ix){
    if(ix<0||ix>=(int)files.size())return;
    Image next;std::wstring err;
    if(!loadTGA(files[ix],next,err)){
        errorText=L"加载失败: "+files[ix].filename().wstring()+L" : "+err;
        MessageBoxW(win,errorText.c_str(),L"TGA Viewer",MB_ICONERROR);setStatus();return;
    }
    img=std::move(next);rebuildDisplayPixels();selected=ix;errorText.clear();
    SendMessageW(list,LB_SETCURSEL,ix,0);fitImage();
}
static bool isTGA(const fs::path& p){auto e=p.extension().wstring();std::transform(e.begin(),e.end(),e.begin(),towlower);return e==L".tga";}
static void refreshList(){SendMessageW(list,LB_RESETCONTENT,0,0);
    for(auto& p:files)SendMessageW(list,LB_ADDSTRING,0,(LPARAM)p.filename().c_str());
}
static void loadFolder(const fs::path& folder){
    std::vector<fs::path> found;
    try {for(const auto& entry:fs::directory_iterator(folder))if(entry.is_regular_file()&&isTGA(entry.path()))found.push_back(entry.path());}
    catch(const fs::filesystem_error&){MessageBoxW(win,L"无法读取目录",L"错误",MB_ICONERROR);return;}
    std::sort(found.begin(),found.end(),[](const fs::path&a,const fs::path&b){return _wcsicmp(a.filename().c_str(),b.filename().c_str())<0;});
    files=std::move(found);selected=-1;img=Image{};displayPixels.clear();errorText.clear();refreshList();
    if(!files.empty())chooseIndex(0);
    else {errorText=L"目录中没有 .tga 文件";setStatus();InvalidateRect(win,nullptr,TRUE);}
}
static void addFiles(const std::vector<fs::path>& paths){
    int first=-1;
    for(const auto& p:paths){
        if(!isTGA(p))continue;
        auto it=std::find(files.begin(),files.end(),p);
        if(it==files.end()){if(first<0)first=(int)files.size();files.push_back(p);}
        else if(first<0)first=(int)(it-files.begin());
    }
    if(first>=0){refreshList();chooseIndex(first);}
}
static bool exportImage(const fs::path& path,bool jpeg,std::wstring& err){
    if(img.w<=0||img.h<=0){err=L"请先打开图片";return false;}
    IWICImagingFactory* factory=nullptr;
    IWICStream* stream=nullptr;
    IWICBitmapEncoder* encoder=nullptr;
    IWICBitmapFrameEncode* frame=nullptr;
    IPropertyBag2* props=nullptr;
    HRESULT hr=CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory));
    if(SUCCEEDED(hr))hr=factory->CreateStream(&stream);
    if(SUCCEEDED(hr))hr=stream->InitializeFromFilename(path.c_str(),GENERIC_WRITE);
    GUID container=jpeg?GUID_ContainerFormatJpeg:GUID_ContainerFormatPng;
    if(SUCCEEDED(hr))hr=factory->CreateEncoder(container,nullptr,&encoder);
    if(SUCCEEDED(hr))hr=encoder->Initialize(stream,WICBitmapEncoderNoCache);
    if(SUCCEEDED(hr))hr=encoder->CreateNewFrame(&frame,&props);
    if(SUCCEEDED(hr))hr=frame->Initialize(props);
    if(SUCCEEDED(hr))hr=frame->SetSize((UINT)img.w,(UINT)img.h);
    GUID pixelFormat=jpeg?GUID_WICPixelFormat24bppBGR:GUID_WICPixelFormat32bppBGRA;
    if(SUCCEEDED(hr))hr=frame->SetPixelFormat(&pixelFormat);
    if(SUCCEEDED(hr)){
        if(jpeg){
            // JPEG has no alpha: composite transparent pixels on white.
            std::vector<uint8_t> bgr(size_t(img.w)*img.h*3);
            for(size_t i=0;i<size_t(img.w)*img.h;i++){
                int a=img.bgra[i*4+3];
                for(int c=0;c<3;c++)bgr[i*3+c]=uint8_t((img.bgra[i*4+c]*a+255*(255-a)+127)/255);
            }
            hr=frame->WritePixels((UINT)img.h,(UINT)img.w*3,(UINT)bgr.size(),bgr.data());
        }else{
            hr=frame->WritePixels((UINT)img.h,(UINT)img.w*4,(UINT)img.bgra.size(),img.bgra.data());
        }
    }
    if(SUCCEEDED(hr))hr=frame->Commit();
    if(SUCCEEDED(hr))hr=encoder->Commit();
    if(props) { props->Release(); }
    if(frame) { frame->Release(); }
    if(encoder) { encoder->Release(); }
    if(stream) { stream->Release(); }
    if(factory) { factory->Release(); }
    if(FAILED(hr)){err=L"导出失败，Windows WIC 错误码: "+std::to_wstring((unsigned long)hr);return false;}
    return true;
}
static void saveAs(bool jpeg){
    if(img.w<=0){MessageBoxW(win,L"请先打开 TGA 图片",L"提示",MB_OK);return;}
    wchar_t path[32768]{};
    fs::path suggested=files[selected];suggested.replace_extension(jpeg?L".jpg":L".png");
    wcsncpy(path,suggested.c_str(),32767);
    OPENFILENAMEW of{};of.lStructSize=sizeof(of);of.hwndOwner=win;
    of.lpstrFile=path;of.nMaxFile=32768;
    of.lpstrFilter=jpeg?L"JPEG 图片 (*.jpg)\0*.jpg\0所有文件 (*.*)\0*.*\0":
                           L"PNG 图片 (*.png)\0*.png\0所有文件 (*.*)\0*.*\0";
    of.lpstrDefExt=jpeg?L"jpg":L"png";
    of.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_EXPLORER;
    if(GetSaveFileNameW(&of)){
        std::wstring err;
        if(!exportImage(path,jpeg,err))MessageBoxW(win,err.c_str(),L"导出失败",MB_ICONERROR);
        else MessageBoxW(win,L"图片已成功导出",L"导出完成",MB_OK);
    }
}
static void openFile(){wchar_t name[32768]{};
    OPENFILENAMEW of{};of.lStructSize=sizeof(of);of.hwndOwner=win;of.lpstrFile=name;of.nMaxFile=32768;
    of.lpstrFilter=L"TGA 图片 (*.tga)\0*.tga\0所有文件 (*.*)\0*.*\0";
    of.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_EXPLORER;
    if(GetOpenFileNameW(&of))addFiles({fs::path(name)});
}
static void openFolder(){BROWSEINFOW bi{};bi.hwndOwner=win;bi.lpszTitle=L"选择包含 TGA 图片的文件夹";
    bi.ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE id=SHBrowseForFolderW(&bi);
    if(id){wchar_t path[MAX_PATH]{};if(SHGetPathFromIDListW(id,path))loadFolder(path);CoTaskMemFree(id);}
}
static void paint(HDC hdc){RECT client{};GetClientRect(win,&client);
    HBRUSH bg=CreateSolidBrush(RGB(35,38,44));FillRect(hdc,&client,bg);DeleteObject(bg);
    RECT area=canvasRect();
    if(img.w>0){
        int cw=area.right-area.left,ch=area.bottom-area.top;
        double dw=img.w*zoom,dh=img.h*zoom;
        int x=int(area.left+(cw-dw)/2+panX),y=int(area.top+(ch-dh)/2+panY);
        int dx=std::max(1,int(std::round(dw))),dy=std::max(1,int(std::round(dh)));
        int saved=SaveDC(hdc);IntersectClipRect(hdc,area.left,area.top,area.right,area.bottom);
        BITMAPINFO bmi{};bmi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth=img.w;bmi.bmiHeader.biHeight=-img.h;
        bmi.bmiHeader.biPlanes=1;bmi.bmiHeader.biBitCount=32;bmi.bmiHeader.biCompression=BI_RGB;
        SetStretchBltMode(hdc,HALFTONE);SetBrushOrgEx(hdc,0,0,nullptr);
        StretchDIBits(hdc,x,y,dx,dy,0,0,img.w,img.h,displayPixels.data(),&bmi,DIB_RGB_COLORS,SRCCOPY);
        RestoreDC(hdc,saved);
    }else{
        SetBkMode(hdc,TRANSPARENT);SetTextColor(hdc,RGB(220,220,220));
        DrawTextW(hdc,L"拖放 TGA 图片到窗口\n或点击顶部按钮打开文件 / 文件夹",-1,&area,DT_CENTER|DT_VCENTER);
    }
}
static void layout(){
    RECT r{};GetClientRect(win,&r);
    int width=r.right, height=r.bottom;
    sidebar=std::clamp(width/4,140,260);
    const int ids[]={ID_OPEN,ID_FOLDER,ID_PREV,ID_NEXT,ID_FIT,ID_PNG,ID_JPEG};
    const int widths[]={90,108,85,85,90,100,105};
    int x=6,y=5;
    for(int i=0;i<7;i++){
        if(x+widths[i]+6>width && x>6){x=6;y+=36;}
        HWND b=GetDlgItem(win,ids[i]);
        MoveWindow(b,x,y,widths[i],30,TRUE);
        x+=widths[i]+6;
    }
    topHeight=y+37;
    MoveWindow(list,0,topHeight,sidebar,std::max(0,height-topHeight-BOTTOM),TRUE);
    MoveWindow(status,0,std::max(0,height-BOTTOM),width,BOTTOM,TRUE);
    if(fit)fitImage();
    InvalidateRect(win,nullptr,FALSE);
}
static void changeZoom(double factor,POINT at){
    if(img.w<=0)return;
    RECT r=canvasRect();double cx=(r.left+r.right)/2.0,cy=(r.top+r.bottom)/2.0;
    double old=zoom;zoom=std::clamp(zoom*factor,0.01,32.0);
    panX=(at.x-cx)-(at.x-cx-panX)*zoom/old;
    panY=(at.y-cy)-(at.y-cy-panY)*zoom/old;
    fit=false;setStatus();InvalidateRect(win,nullptr,FALSE);
}
static LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    switch(msg){
    case WM_CREATE:{
        win=h;HINSTANCE inst=(HINSTANCE)GetWindowLongPtrW(h,GWLP_HINSTANCE);
        list=CreateWindowExW(WS_EX_CLIENTEDGE,L"LISTBOX",L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT,
            0,topHeight,sidebar,400,h,(HMENU)(INT_PTR)ID_LIST,inst,nullptr);
        status=CreateWindowW(L"STATIC",L"",WS_CHILD|WS_VISIBLE|SS_LEFT,0,0,100,BOTTOM,h,nullptr,inst,nullptr);
        const wchar_t* names[]={L"打开图片",L"打开文件夹",L"上一张",L"下一张",L"适应窗口",L"导出 PNG",L"导出 JPEG"};
        const int ids[]={ID_OPEN,ID_FOLDER,ID_PREV,ID_NEXT,ID_FIT,ID_PNG,ID_JPEG};
        for(int i=0;i<7;i++)CreateWindowW(L"BUTTON",names[i],WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,0,0,90,30,h,(HMENU)(INT_PTR)ids[i],inst,nullptr);
        DragAcceptFiles(h,TRUE);setStatus();return 0;
    }
    case WM_SIZE:layout();return 0;
    case WM_COMMAND:{int id=LOWORD(wp);
        if(id==ID_OPEN)openFile();else if(id==ID_FOLDER)openFolder();
        else if(id==ID_PREV)chooseIndex(selected-1);else if(id==ID_NEXT)chooseIndex(selected+1);
        else if(id==ID_FIT)fitImage();
        else if(id==ID_PNG)saveAs(false);else if(id==ID_JPEG)saveAs(true);
        else if(id==ID_LIST&&HIWORD(wp)==LBN_SELCHANGE)chooseIndex((int)SendMessageW(list,LB_GETCURSEL,0,0));
        return 0;
    }
    case WM_DROPFILES:{HDROP d=(HDROP)wp;UINT n=DragQueryFileW(d,0xFFFFFFFF,nullptr,0);
        std::vector<fs::path> incoming;fs::path folder;
        for(UINT i=0;i<n;i++){
            UINT len=DragQueryFileW(d,i,nullptr,0);std::wstring s(len+1,L'\0');
            DragQueryFileW(d,i,s.data(),len+1);s.resize(len);fs::path p(s);
            std::error_code ec;if(fs::is_directory(p,ec))folder=p;else incoming.push_back(p);
        }
        DragFinish(d);if(!folder.empty())loadFolder(folder);if(!incoming.empty())addFiles(incoming);return 0;
    }
    case WM_MOUSEWHEEL:{POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};ScreenToClient(h,&pt);
        if(pt.x>=sidebar&&pt.y>=topHeight)changeZoom(std::pow(1.12,GET_WHEEL_DELTA_WPARAM(wp)/120.0),pt);
        return 0;
    }
    case WM_LBUTTONDOWN:{POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        if(p.x>=sidebar&&p.y>=topHeight&&p.y<canvasRect().bottom&&img.w>0){dragging=true;dragStart=p;startX=panX;startY=panY;SetCapture(h);}return 0;
    }
    case WM_MOUSEMOVE:if(dragging){panX=startX+GET_X_LPARAM(lp)-dragStart.x;
        panY=startY+GET_Y_LPARAM(lp)-dragStart.y;fit=false;InvalidateRect(h,nullptr,FALSE);}return 0;
    case WM_LBUTTONUP:if(dragging){dragging=false;ReleaseCapture();}return 0;
    case WM_CAPTURECHANGED:dragging=false;return 0;
    case WM_KEYDOWN:
        if(wp==VK_RIGHT)chooseIndex(selected+1);else if(wp==VK_LEFT)chooseIndex(selected-1);
        else if(wp=='0'&&(GetKeyState(VK_CONTROL)&0x8000))fitImage();
        else if(wp=='O'&&(GetKeyState(VK_CONTROL)&0x8000)){
            if(GetKeyState(VK_SHIFT)&0x8000)openFolder();else openFile();
        }return 0;
    case WM_PAINT:{
        PAINTSTRUCT ps{};HDC dc=BeginPaint(h,&ps);
        RECT rc{};GetClientRect(h,&rc);
        int w=rc.right-rc.left,hh=rc.bottom-rc.top;
        if(w>0&&hh>0){
            HDC mem=CreateCompatibleDC(dc);
            HBITMAP bitmap=CreateCompatibleBitmap(dc,w,hh);
            if(mem&&bitmap){
                HGDIOBJ old=SelectObject(mem,bitmap);
                paint(mem);
                BitBlt(dc,0,0,w,hh,mem,0,0,SRCCOPY);
                SelectObject(mem,old);
            }else paint(dc);
            if(bitmap)DeleteObject(bitmap);
            if(mem)DeleteDC(mem);
        }
        EndPaint(h,&ps);return 0;
    }
    case WM_ERASEBKGND:return 1;
    case WM_DESTROY:PostQuitMessage(0);return 0;
    }return DefWindowProcW(h,msg,wp,lp);
}
int WINAPI wWinMain(HINSTANCE inst,HINSTANCE,LPWSTR cmd,int show){
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    WNDCLASSW wc{};wc.lpfnWndProc=proc;wc.hInstance=inst;wc.lpszClassName=L"TGAViewerNativeWindow";
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=LoadIconW(nullptr,IDI_APPLICATION);
    if(!RegisterClassW(&wc))return 1;
    RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    int availableW=std::max(320,static_cast<int>(work.right-work.left));
    int availableH=std::max(240,static_cast<int>(work.bottom-work.top));
    int initialW=std::min(1100,availableW);
    int initialH=std::min(560,std::max(240,availableH*80/100));
    HWND h=CreateWindowExW(WS_EX_TOPMOST,wc.lpszClassName,L"TGA Viewer - C++",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        work.left+(availableW-initialW)/2,work.top+(availableH-initialH)/2,
        initialW,initialH,nullptr,nullptr,inst,nullptr);
    if(!h)return 2;
    ShowWindow(h,show);
    UpdateWindow(h);
    int argc=0;LPWSTR* argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(argv){if(argc>1){fs::path p(argv[1]);std::error_code ec;
        if(fs::is_directory(p,ec))loadFolder(p);else addFiles({p});}LocalFree(argv);}
    MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){
        if((GetKeyState(VK_CONTROL)&0x8000) && msg.message==WM_KEYDOWN &&
           (msg.wParam=='O'||msg.wParam=='0')){SendMessageW(h,msg.message,msg.wParam,msg.lParam);continue;}
        if(msg.message==WM_KEYDOWN&&(msg.wParam==VK_LEFT||msg.wParam==VK_RIGHT)){
            SendMessageW(h,msg.message,msg.wParam,msg.lParam);continue;
        }
        TranslateMessage(&msg);DispatchMessageW(&msg);
    }
    CoUninitialize();return (int)msg.wParam;
}
