// mf_recorder.h

#ifndef MF_RECORDER_H
#define MF_RECORDER_H

#include <windows.h>

typedef void (*CAMERA_FRAME_CALLBACK)(
    const BYTE* data,
    DWORD dataSize,
    int width,
    int height,
    LONGLONG timestamp
);

typedef struct
{
    UINT32 width;
    UINT32 height;
    UINT32 fps;
    char subtype[16];
} CAMERA_MODE_INFO;

// 初始化/反初始化
BOOL Camera_Init(void);
void Camera_Uninit(void);

// 摄像头状态
BOOL Camera_HasCamera(void);

// 启动停止
BOOL Camera_Start(void);
void Camera_Stop(void);

// 数据回调
void SetCameraFrameCallback(CAMERA_FRAME_CALLBACK cb);

// 模式枚举
int  Camera_GetModeCount(void);
BOOL Camera_GetMode(int index, CAMERA_MODE_INFO* info);

// 设置模式
BOOL Camera_SetMode(UINT32 width,UINT32 height,UINT32 fps,const char* subtype);

#endif