//mf_recorder.cpp

#include <windows.h>
#include <stdio.h>
#include <vector>
#include <string.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include "mf_recorder.h"

#pragma comment(lib,"mfplat.lib")
#pragma comment(lib,"mf.lib")
#pragma comment(lib,"mfreadwrite.lib")
#pragma comment(lib,"mfuuid.lib")

UINT32 g_videoWidth = 1280;
UINT32 g_videoHeight = 720;
UINT32 g_videoFPS = 30;

bool g_recording = false;
HANDLE g_hThread = NULL;
IMFSourceReader* g_pReader = NULL;
GUID g_videoSubtype = MFVideoFormat_NV12;

static BOOL StartRecord();
static void StopRecord();

typedef void (*CAMERA_FRAME_CALLBACK)(const BYTE* data,DWORD dataSize,int width,int height,LONGLONG timestamp);

static CAMERA_FRAME_CALLBACK g_frameCallback = NULL;

struct CAMERA_MODE
{
    UINT32 width;
    UINT32 height;
    UINT32 fps;
    GUID   subtype;
};

static std::vector<CAMERA_MODE> g_modes;

int EnumCameraModes(std::vector<CAMERA_MODE>& modes)
{
    modes.clear();
    IMFAttributes* pAttr = NULL;
    HRESULT hr = MFCreateAttributes(&pAttr,1);
    if(FAILED(hr))
        return 0;
    pAttr->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
    IMFActivate** ppDevices = NULL;
    UINT32 count = 0;
    hr =MFEnumDeviceSources(pAttr,&ppDevices,&count);
    pAttr->Release();
    if(FAILED(hr) || count==0)
        return 0;
    IMFMediaSource* pSource = NULL;
    hr =ppDevices[0]->ActivateObject(IID_PPV_ARGS(&pSource));
    for(UINT32 i=0;i<count;i++)
        ppDevices[i]->Release();
    CoTaskMemFree(ppDevices);
    if(FAILED(hr))
        return 0;
    IMFSourceReader* pReader = NULL;
    hr =MFCreateSourceReaderFromMediaSource(pSource,NULL,&pReader);
    pSource->Release();
    if(FAILED(hr))
        return 0;
    DWORD index = 0;
    while(TRUE)
    {
        IMFMediaType* pType = NULL;
        hr =pReader->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,index,&pType);
        if(FAILED(hr))
            break;
        CAMERA_MODE mode;
        UINT32 fpsNum=0;
        UINT32 fpsDen=0;
        pType->GetGUID(MF_MT_SUBTYPE,&mode.subtype);
        MFGetAttributeSize(pType,MF_MT_FRAME_SIZE,&mode.width,&mode.height);
        MFGetAttributeRatio(pType,MF_MT_FRAME_RATE,&fpsNum,&fpsDen);
        mode.fps =fpsDen ? fpsNum/fpsDen : 0;
        modes.push_back(mode);
        pType->Release();
        index++;
    }
    pReader->Release();
    return (int)modes.size();
}

const char* GetSubtypeName(const GUID& subtype)
{
    if (subtype == MFVideoFormat_H264)
        return "H264";
    if (subtype == MFVideoFormat_HEVC)
        return "HEVC";
    static char name[16];
    DWORD fourcc = subtype.Data1;
    name[0] = (char)(fourcc & 0xFF);
    name[1] = (char)((fourcc >> 8) & 0xFF);
    name[2] = (char)((fourcc >> 16) & 0xFF);
    name[3] = (char)((fourcc >> 24) & 0xFF);
    name[4] = 0;
    return name;
}

void CleanupRecorder()
{
    if (g_pReader)
    {
        g_pReader->Release();
        g_pReader = NULL;
    }
}

//检查是否存在摄像头
bool HasCamera()
{
    IMFAttributes* pAttr = NULL;
    HRESULT hr =MFCreateAttributes(&pAttr,1);
    if (FAILED(hr))
        return false;
    pAttr->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
    IMFActivate** ppDevices = NULL;
    UINT32 count = 0;
    hr =MFEnumDeviceSources(pAttr,&ppDevices,&count);
    pAttr->Release();
    if (SUCCEEDED(hr))
    {
        for (UINT32 i = 0; i < count; i++)
            ppDevices[i]->Release();
        CoTaskMemFree(ppDevices);
    }
    return count > 0;
}

//初始化
bool InitRecorder()
{
    HRESULT hr;
    IMFAttributes* pAttr = NULL;
    hr = MFCreateAttributes(&pAttr, 1);
    if (FAILED(hr))
        return false;
    pAttr->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
    IMFActivate** ppDevices = NULL;
    UINT32 count = 0;
    hr = MFEnumDeviceSources(pAttr,&ppDevices,&count);
    pAttr->Release();
    if (FAILED(hr) || count == 0)
        return false;
    IMFMediaSource* pSource = NULL;
    hr = ppDevices[0]->ActivateObject(IID_PPV_ARGS(&pSource));
    for (UINT32 i = 0; i < count; i++)
        ppDevices[i]->Release();
    CoTaskMemFree(ppDevices);
    if (FAILED(hr))
        return false;
    hr = MFCreateSourceReaderFromMediaSource(pSource,NULL,&g_pReader);
    pSource->Release();
    if (FAILED(hr))
        return false;
    IMFMediaType* inType = NULL;
    HRESULT hr2 = MFCreateMediaType(&inType);
    if(FAILED(hr2))
    {
        g_pReader->Release();
        g_pReader = NULL;
        return false;
    }
    inType->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video);
    inType->SetGUID(MF_MT_SUBTYPE,g_videoSubtype);
    MFSetAttributeSize(inType,MF_MT_FRAME_SIZE,g_videoWidth,g_videoHeight);
    MFSetAttributeRatio(inType,MF_MT_FRAME_RATE,g_videoFPS,1);
    hr = g_pReader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,NULL,inType);
    IMFMediaType* pCurrent = NULL;
    if(SUCCEEDED(g_pReader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,&pCurrent)))
    {
        MFGetAttributeSize(pCurrent,MF_MT_FRAME_SIZE,&g_videoWidth,&g_videoHeight);
        pCurrent->Release();
    }
    inType->Release();
    if (FAILED(hr))
        return false;
    return SUCCEEDED(hr);
}

DWORD WINAPI RecordThread(LPVOID)
{
    while (g_recording)
    {
        IMFSample* sample = NULL;
        DWORD stream = 0;
        DWORD flags = 0;
        LONGLONG ts = 0;
        HRESULT hr =g_pReader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM,0,&stream,&flags,&ts,&sample);
        if (FAILED(hr))
        {
            Sleep(1);
            continue;
        }
        if (!sample)
        {
            Sleep(1);
            continue;
        }
        IMFMediaBuffer* pBuffer = NULL;
        hr =sample->ConvertToContiguousBuffer(&pBuffer);
        if (SUCCEEDED(hr))
        {
            BYTE* pData = NULL;
            DWORD maxLen = 0;
            DWORD curLen = 0;
            hr =pBuffer->Lock(&pData,&maxLen,&curLen);
            if (SUCCEEDED(hr))
            {
                // NV12数据回调给客户端模块
                if (g_frameCallback)
                {
                    g_frameCallback(pData,curLen,(int)g_videoWidth,(int)g_videoHeight,ts);
                }
                char dbg[128];
                sprintf(dbg,"Camera Frame %ux%u len=%u\n",g_videoWidth,g_videoHeight,curLen);
                OutputDebugStringA(dbg);
                pBuffer->Unlock();
            }
            pBuffer->Release();
        }
        sample->Release();
    }
    CleanupRecorder();
    return 0;
}

BOOL StartRecord()
{
    if(!InitRecorder())
        return FALSE;
    g_recording = true;
    g_hThread = CreateThread(NULL,0,RecordThread,NULL,0,NULL);
    return g_hThread != NULL;
}

static int FindSmallestMode(const std::vector<CAMERA_MODE>& modes)
{
    if(modes.empty())
        return -1;
    int best = 0;
    UINT64 bestArea =(UINT64)modes[0].width * modes[0].height;
    for(size_t i=1;i<modes.size();i++)
    {
        UINT64 area = (UINT64)modes[i].width * modes[i].height;
        if(area < bestArea)
        {
            best = (int)i;
            bestArea = area;
        }
    }
    return best;
}

BOOL Camera_SetMode(UINT32 width,UINT32 height,UINT32 fps,const char* subtype)
{
    std::vector<CAMERA_MODE> modes;
    EnumCameraModes(modes);
    if(modes.empty())
        return FALSE;
    //------------------------------------------------
    // 超出限制直接降级到最小模式
    //------------------------------------------------
    if(width > 1280)
    {
        int idx =FindSmallestMode(modes);
        if(idx >= 0)
        {
            g_videoWidth =modes[idx].width;
            g_videoHeight =modes[idx].height;
            g_videoFPS =modes[idx].fps;
            g_videoSubtype =modes[idx].subtype;
            char dbg[256];
            sprintf(dbg,"[Fallback] %ux%u@%u -> %ux%u@%u\n",width,height,fps,g_videoWidth,g_videoHeight,g_videoFPS);
            OutputDebugStringA(dbg);
            return TRUE;
        }
    }
    //------------------------------------------------
    // 查找完全匹配模式
    //------------------------------------------------
    for(size_t i=0;i<modes.size();i++)
    {
        if(modes[i].width  == width && modes[i].height == height && modes[i].fps == fps)
        {
            const char* modeSubtype = GetSubtypeName(modes[i].subtype);
            if(_stricmp(modeSubtype, subtype) == 0)
            {
                g_videoWidth  = modes[i].width;
                g_videoHeight = modes[i].height;
                g_videoFPS    = modes[i].fps;
                g_videoSubtype= modes[i].subtype;
                return TRUE;
            }
        }
    }
    //------------------------------------------------
    // 找不到也降级最小模式
    //------------------------------------------------
    int idx =FindSmallestMode(modes);
    if(idx >= 0)
    {
        g_videoWidth =modes[idx].width;
        g_videoHeight =modes[idx].height;
        g_videoFPS =modes[idx].fps;
        g_videoSubtype =modes[idx].subtype;
        return TRUE;
    }
    return FALSE;
}

void StopRecord()
{
    g_recording = false;
    if(g_hThread)
    {
        WaitForSingleObject(g_hThread,INFINITE);
        CloseHandle(g_hThread);
        g_hThread = NULL;
    }
}

BOOL Camera_Init()
{
    HRESULT hr;
    hr =CoInitializeEx(NULL,COINIT_MULTITHREADED);
    if(FAILED(hr) && hr != RPC_E_CHANGED_MODE)
    {
        return FALSE;
    }
    hr =MFStartup(MF_VERSION);
    return SUCCEEDED(hr);
}

BOOL Camera_HasCamera()
{
    return HasCamera();
}

BOOL Camera_Start()
{
    if(g_recording)
        return TRUE;
    return StartRecord();
}

void Camera_Stop()
{
    StopRecord();
}

void Camera_Uninit()
{
    StopRecord();
    g_frameCallback = NULL;
    MFShutdown();
    CoUninitialize();
}

void SetCameraFrameCallback(CAMERA_FRAME_CALLBACK cb)
{
    g_frameCallback = cb;
}

int Camera_GetModeCount()
{
    EnumCameraModes(g_modes);
    return (int)g_modes.size();
}

BOOL Camera_GetMode(int index,CAMERA_MODE_INFO* info)
{
    if(!info)
        return FALSE;
    if(index<0 || index>=(int)g_modes.size())
    {
        return FALSE;
    }
    info->width =g_modes[index].width;
    info->height =g_modes[index].height;
    info->fps =g_modes[index].fps;
    strcpy(info->subtype,GetSubtypeName(g_modes[index].subtype));
    return TRUE;
}