//system_audio.h

#pragma once

#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <cstdint>

class IAudioDataCallback {
public:
    virtual void OnAudioData(
        const BYTE* pData,
        UINT32 numFrames,
        const WAVEFORMATEX* pFormat,
        bool isSilent
    ) = 0;

    virtual void OnCaptureError(HRESULT hr) {}
    virtual ~IAudioDataCallback() = default;
};

class SystemAudioRecorder {
public:
    SystemAudioRecorder();
    ~SystemAudioRecorder();
    SystemAudioRecorder(const SystemAudioRecorder&) = delete;
    SystemAudioRecorder& operator=(const SystemAudioRecorder&) = delete;
    SystemAudioRecorder(SystemAudioRecorder&&) = delete;
    SystemAudioRecorder& operator=(SystemAudioRecorder&&) = delete;
    bool GetMixFormat(WAVEFORMATEX** ppFormat);
    bool Start(IAudioDataCallback* callback, const wchar_t* filename = nullptr);
    void Stop();
    bool IsRecording() const;

private:
    class Impl;
    Impl* m_pImpl;
};

extern "C"
{
    int StartSystemAudio();
    int StopSystemAudio();
}