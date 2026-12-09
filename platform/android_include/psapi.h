#pragma once
#include "windows.h"
#ifdef __cplusplus
extern "C" {
#endif
BOOL EnumProcesses(DWORD* pProcessIds, DWORD cb, DWORD* pBytesReturned);
DWORD GetModuleBaseNameA(HANDLE, HMODULE, char*, DWORD);
DWORD GetModuleFileNameExA(HANDLE, HMODULE, char*, DWORD);
#ifdef __cplusplus
}
#endif