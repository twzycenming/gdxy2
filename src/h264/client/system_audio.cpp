//system_audio.cpp

#include "system_audio.h"
#include <avrt.h>
#include <cstring>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "avrt.lib")
#pragma comment(lib, "uuid.lib")

class SystemAudioRecorder::Impl {
public:
    Impl() = default;
    ~Impl() { Stop(); }

    bool GetMixFormat(WAVEFORMATEX** ppFormat);
    bool Start(IAudioDataCallback* callback, const wchar_t* filename);
    void Stop();
    bool IsRecording() const { return m_isRecording; }

private:
    bool InitCom();
    void CleanupCom();
    bool WriteWavHeader();
    void FinalizeWavFile();
    static DWORD WINAPI RecordThreadProc(LPVOID param);
    DWORD DoRecord();

    bool                m_comInitialized = false;
    IMMDevice*          m_pDevice        = nullptr;
    IAudioClient*       m_pAudioClient   = nullptr;
    IAudioCaptureClient* m_pCaptureClient = nullptr;
    WAVEFORMATEX*       m_pwfx           = nullptr;

    HANDLE              m_hStopEvent     = nullptr;
    HANDLE              m_hThread        = nullptr;
    volatile bool       m_isRecording    = false;

    HANDLE              m_hFile          = INVALID_HANDLE_VALUE;
    DWORD               m_dataChunkSize  = 0;

    IAudioDataCallback* m_callback       = nullptr;
};

bool SystemAudioRecorder::Impl::InitCom() {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (hr == RPC_E_CHANGED_MODE) {
        hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    }
    if (FAILED(hr)) return false;
    m_comInitialized = true;
    return true;
}

void SystemAudioRecorder::Impl::CleanupCom() {
    if (m_pCaptureClient) { m_pCaptureClient->Release(); m_pCaptureClient = nullptr; }
    if (m_pAudioClient)   { m_pAudioClient->Release();   m_pAudioClient = nullptr; }
    if (m_pDevice)        { m_pDevice->Release();        m_pDevice = nullptr; }
    if (m_pwfx)           { CoTaskMemFree(m_pwfx);       m_pwfx = nullptr; }
    if (m_comInitialized) { CoUninitialize();            m_comInitialized = false; }
}

bool SystemAudioRecorder::Impl::GetMixFormat(WAVEFORMATEX** ppFormat) {
    if (!ppFormat) return false;
    if (!InitCom()) return false;

    HRESULT hr;
    IMMDeviceEnumerator* pEnum = nullptr;
    hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                          __uuidof(IMMDeviceEnumerator), (void**)&pEnum);
    if (FAILED(hr)) { CleanupCom(); return false; }

    IMMDevice* pDev = nullptr;
    hr = pEnum->GetDefaultAudioEndpoint(eRender, eConsole, &pDev);
    pEnum->Release();
    if (FAILED(hr)) { CleanupCom(); return false; }

    IAudioClient* pClient = nullptr;
    hr = pDev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&pClient);
    pDev->Release();
    if (FAILED(hr)) { CleanupCom(); return false; }

    WAVEFORMATEX* pFmt = nullptr;
    hr = pClient->GetMixFormat(&pFmt);
    pClient->Release();
    if (FAILED(hr)) { CleanupCom(); return false; }

    *ppFormat = pFmt;
    CleanupCom();
    return true;
}

bool SystemAudioRecorder::Impl::WriteWavHeader() {
    DWORD fileSize = 0;
    DWORD fmtChunkSize = sizeof(WAVEFORMATEX) + m_pwfx->cbSize;
    DWORD written;
    WriteFile(m_hFile, "RIFF", 4, &written, nullptr);
    WriteFile(m_hFile, &fileSize, 4, &written, nullptr);
    WriteFile(m_hFile, "WAVE", 4, &written, nullptr);
    WriteFile(m_hFile, "fmt ", 4, &written, nullptr);
    WriteFile(m_hFile, &fmtChunkSize, 4, &written, nullptr);
    WriteFile(m_hFile, m_pwfx, fmtChunkSize, &written, nullptr);
    WriteFile(m_hFile, "data", 4, &written, nullptr);
    WriteFile(m_hFile, &m_dataChunkSize, 4, &written, nullptr);
    return true;
}

void SystemAudioRecorder::Impl::FinalizeWavFile() {
    if (m_hFile == INVALID_HANDLE_VALUE || !m_pwfx) return;
    DWORD fmtChunkSize = sizeof(WAVEFORMATEX) + m_pwfx->cbSize;
    DWORD riffSize = 4 + 8 + fmtChunkSize + 8 + m_dataChunkSize;
    DWORD written;
    SetFilePointer(m_hFile, 4, nullptr, FILE_BEGIN);
    WriteFile(m_hFile, &riffSize, 4, &written, nullptr);
    DWORD dataSizeOffset = 24 + fmtChunkSize;
    SetFilePointer(m_hFile, dataSizeOffset, nullptr, FILE_BEGIN);
    WriteFile(m_hFile, &m_dataChunkSize, 4, &written, nullptr);

    CloseHandle(m_hFile);
    m_hFile = INVALID_HANDLE_VALUE;
}

// 采集线程
DWORD WINAPI SystemAudioRecorder::Impl::RecordThreadProc(LPVOID param) {
    return ((Impl*)param)->DoRecord();
}

DWORD SystemAudioRecorder::Impl::DoRecord() {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool threadComInit = SUCCEEDED(hr);
    DWORD taskIndex = 0;
    HANDLE hTask = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
    if (hTask) AvSetMmThreadPriority(hTask, AVRT_PRIORITY_CRITICAL);
    BYTE* pData = nullptr;
    UINT32 numFramesAvailable = 0;
    DWORD flags = 0;
    hr = m_pAudioClient->Start();
    if (FAILED(hr)) {
        if (m_callback) m_callback->OnCaptureError(hr);
        goto Exit;
    }
    while (WaitForSingleObject(m_hStopEvent, 0) != WAIT_OBJECT_0) {
        hr = m_pCaptureClient->GetNextPacketSize(&numFramesAvailable);
        if (FAILED(hr)) {
            if (m_callback) m_callback->OnCaptureError(hr);
            break;
        }
        if (numFramesAvailable == 0) { Sleep(1); continue; }
        hr = m_pCaptureClient->GetBuffer(&pData, &numFramesAvailable, &flags, nullptr, nullptr);
        if (FAILED(hr)) {
            if (m_callback) m_callback->OnCaptureError(hr);
            break;
        }
        bool isSilent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
        UINT32 bytesToWrite = numFramesAvailable * m_pwfx->nBlockAlign;
        if (m_callback) {
            m_callback->OnAudioData(pData, numFramesAvailable, m_pwfx, isSilent);
        }
        if (m_hFile != INVALID_HANDLE_VALUE) {
            DWORD written;
            if (!isSilent && pData) {
                WriteFile(m_hFile, pData, bytesToWrite, &written, nullptr);
            } else {
                BYTE* silence = new BYTE[bytesToWrite]();
                WriteFile(m_hFile, silence, bytesToWrite, &written, nullptr);
                delete[] silence;
            }
            m_dataChunkSize += bytesToWrite;
        }
        m_pCaptureClient->ReleaseBuffer(numFramesAvailable);
    }
    m_pAudioClient->Stop();

Exit:
    if (hTask) AvRevertMmThreadCharacteristics(hTask);
    if (threadComInit) CoUninitialize();
    return 0;
}

SystemAudioRecorder::SystemAudioRecorder()
    : m_pImpl(new Impl()) {}

SystemAudioRecorder::~SystemAudioRecorder() {
    delete m_pImpl;
}

bool SystemAudioRecorder::GetMixFormat(WAVEFORMATEX** ppFormat) {
    return m_pImpl->GetMixFormat(ppFormat);
}

bool SystemAudioRecorder::Start(IAudioDataCallback* callback, const wchar_t* filename) {
    if (!callback) return false;
    if (m_pImpl->IsRecording()) return false;
    return m_pImpl->Start(callback, filename);
}

void SystemAudioRecorder::Stop() {
    m_pImpl->Stop();
}

bool SystemAudioRecorder::IsRecording() const {
    return m_pImpl->IsRecording();
}

bool SystemAudioRecorder::Impl::Start(IAudioDataCallback* callback, const wchar_t* filename) {
    if (m_isRecording || !callback) return false;

    HRESULT hr;
    if (!InitCom()) return false;

    IMMDeviceEnumerator* pEnum = nullptr;
    hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                          __uuidof(IMMDeviceEnumerator), (void**)&pEnum);
    if (FAILED(hr)) goto Error;

    hr = pEnum->GetDefaultAudioEndpoint(eRender, eConsole, &m_pDevice);
    pEnum->Release(); pEnum = nullptr;
    if (FAILED(hr)) goto Error;

    hr = m_pDevice->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&m_pAudioClient);
    if (FAILED(hr)) goto Error;

    hr = m_pAudioClient->GetMixFormat(&m_pwfx);
    if (FAILED(hr)) goto Error;

    hr = m_pAudioClient->Initialize(
        AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_NOPERSIST,
        1000000, 0, m_pwfx, nullptr);
    if (FAILED(hr)) goto Error;

    hr = m_pAudioClient->GetService(__uuidof(IAudioCaptureClient), (void**)&m_pCaptureClient);
    if (FAILED(hr)) goto Error;

    if (filename) {
        m_hFile = CreateFileW(filename, GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (m_hFile == INVALID_HANDLE_VALUE) goto Error;
        m_dataChunkSize = 0;
        if (!WriteWavHeader()) goto Error;
    }

    m_callback = callback;
    m_hStopEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    if (!m_hStopEvent) goto Error;

    m_hThread = CreateThread(nullptr, 0, RecordThreadProc, this, 0, nullptr);
    if (!m_hThread) goto Error;

    m_isRecording = true;
    return true;

Error:
    Stop();
    return false;
}

void SystemAudioRecorder::Impl::Stop() {
    if (m_isRecording) {
        SetEvent(m_hStopEvent);
        WaitForSingleObject(m_hThread, INFINITE);
        CloseHandle(m_hThread);
        CloseHandle(m_hStopEvent);
        m_hThread = nullptr;
        m_hStopEvent = nullptr;
        m_isRecording = false;
        m_callback = nullptr;
    }

    FinalizeWavFile();
    CleanupCom();
}