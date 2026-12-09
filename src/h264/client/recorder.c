//recorder.c

#include <windows.h>
#include <mmsystem.h>
#include "recorder.h" 

#pragma comment(lib,"winmm.lib")

#define SAMPLE_RATE      16000
#define CHANNELS         1
#define BITS_PER_SAMPLE  16
#define BUFFER_SIZE      32000

static HWAVEIN hWaveIn = NULL;
static WAVEHDR header;
static char buffer[BUFFER_SIZE];

static int isRecording = 0;
static volatile int isWriting = 0;
static volatile int g_stop = 0;

#ifdef __cplusplus
extern "C"
#endif
void PushAudioFrame(const void* data,int len);

void CALLBACK waveInProc(HWAVEIN hwi,UINT msg,DWORD_PTR dwInstance,DWORD_PTR dwParam1,DWORD_PTR dwParam2)
{
    if(msg == WIM_DATA)
    {
        WAVEHDR* hdr=(WAVEHDR*)dwParam1;
        if(hdr && hdr->dwBytesRecorded > 0)
        {
            PushAudioFrame(hdr->lpData,hdr->dwBytesRecorded);
        }

        if(!g_stop)
        {
            waveInAddBuffer(hWaveIn,hdr,sizeof(WAVEHDR));
        }
    }
}

const char* has_microphone(void)
{
    return waveInGetNumDevs() > 0 ? "有" : "无";
}

int start_record(void)
{
    if(isRecording)
        return -3;
    WAVEFORMATEX wf;
    wf.wFormatTag      = WAVE_FORMAT_PCM;
    wf.nChannels       = CHANNELS;
    wf.nSamplesPerSec  = SAMPLE_RATE;
    wf.wBitsPerSample  = BITS_PER_SAMPLE;
    wf.nBlockAlign =(wf.nChannels * wf.wBitsPerSample) / 8;
    wf.nAvgBytesPerSec =wf.nSamplesPerSec * wf.nBlockAlign;
    wf.cbSize = 0;
    if(waveInOpen(&hWaveIn,WAVE_MAPPER,&wf,(DWORD_PTR)waveInProc,0,CALLBACK_FUNCTION) != MMSYSERR_NOERROR)
    {
        return -1;
    }
    ZeroMemory(&header,sizeof(header));
    header.lpData = buffer;
    header.dwBufferLength = BUFFER_SIZE;
    waveInPrepareHeader(hWaveIn,&header,sizeof(WAVEHDR));
    waveInAddBuffer(hWaveIn,&header,sizeof(WAVEHDR));
    g_stop = 0;
    waveInStart(hWaveIn);
    isRecording = 1;
    return 0;
}

DWORD WINAPI stop_thread(LPVOID param)
{
    isWriting = 1;
    if(!hWaveIn)
    {
        isWriting = 0;
        return 0;
    }
    g_stop = 1;
    Sleep(50);
    waveInStop(hWaveIn);
    waveInReset(hWaveIn);
    waveInUnprepareHeader(hWaveIn,&header,sizeof(WAVEHDR));
    waveInClose(hWaveIn);
    hWaveIn = NULL;
    isRecording = 0;
    isWriting = 0;
    return 0;
}

int stop_record(void)
{
    if(!isRecording)
        return -1;
    HANDLE hThread = CreateThread(NULL,0,stop_thread,NULL,0,NULL);
    if(!hThread)
        return -2;
    CloseHandle(hThread);
    return 0;
}

int is_record_finished(void)
{
    return isWriting == 0;
}