#include "system_info.h"
#ifdef _WIN32
#include <windows.h>
#include <winreg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <mfapi.h>
#include <mfidl.h>
#pragma comment(lib,"advapi32.lib")

//=========================================================
// 设备名称
//=========================================================
void get_device_name(SystemInfo* info)
{
    DWORD len;
    len = sizeof(info->device_name);
    if (!GetComputerNameA(info->device_name,&len))
    {
        strcpy(info->device_name,"Unknown");
    }
}

//=========================================================
//内存大小
//=========================================================
void get_memory_info(SystemInfo* info)
{
    MEMORYSTATUSEX mem;
    memset(&mem,0,sizeof(mem));
    mem.dwLength = sizeof(mem);
    if(GlobalMemoryStatusEx(&mem))
    {
        double gb = (double)mem.ullTotalPhys / 1024.0 / 1024.0 / 1024.0;
        sprintf(info->memory_size,"%.2f GB",gb);
    }
    else
    {
        strcpy(info->memory_size,"Unknown");
    }
}
//=========================================================
// CPU
//=========================================================

void get_cpu_info(SystemInfo* info)
{
    HKEY hKey;
    LONG ret = RegOpenKeyExA(HKEY_LOCAL_MACHINE,"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",0,KEY_READ,&hKey);
    if (ret != ERROR_SUCCESS)
    {
        strcpy(info->processor_model,"Unknown");
        return;
    }
    DWORD size = sizeof(info->processor_model);
    ret = RegQueryValueExA(hKey,"ProcessorNameString",NULL,NULL,(LPBYTE)info->processor_model,&size);
    if (ret != ERROR_SUCCESS)
    {
        strcpy(info->processor_model,"Unknown");
    }
    RegCloseKey(hKey);
}

//=========================================================
// Windows版本
//=========================================================

void get_os_info(SystemInfo* info)
{
    HKEY hKey;
    LONG ret = RegOpenKeyExA(HKEY_LOCAL_MACHINE,"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",0,KEY_READ,&hKey);
    if(ret == ERROR_SUCCESS)
    {
        char build[64]={0};
        DWORD size = sizeof(build);
        RegQueryValueExA(hKey,"CurrentBuildNumber",NULL,NULL,(LPBYTE)build,&size);
        int buildNum = atoi(build);
        if(buildNum >= 22000)
        {
            strcpy(info->os_name,"Windows 11");
        }
        else if(buildNum >= 10240)
        {
            strcpy(info->os_name,"Windows 10");
        }
        else
        {
            char product[256]={0};
            size = sizeof(product);
            if(RegQueryValueExA(hKey,"ProductName",NULL,NULL,(LPBYTE)product,&size) == ERROR_SUCCESS)
            {
                strcpy(info->os_name,product);
            }
            else
            {
                strcpy(info->os_name,"Windows");
            }
        }
        RegCloseKey(hKey);
    }
    SYSTEM_INFO si;
    GetNativeSystemInfo(&si);
    if(si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64)
    {
        strcpy(info->os_architecture,"64位");
    }
    else
    {
        strcpy(info->os_architecture,"32位");
    }
}

//=========================================================
// 获取系统盘容量
//=========================================================
void get_disk_size(SystemInfo* info)
{
    DWORD drives = GetLogicalDrives();
    ULONGLONG totalBytesAll = 0;
    char root[] = "A:\\";
    for(int i = 0; i < 26; i++)
    {
        if(drives & (1 << i))
        {
            root[0] = 'A' + i;
            UINT type = GetDriveTypeA(root);
            // 只统计本地硬盘
            if(type != DRIVE_FIXED)
                continue;
            ULARGE_INTEGER freeBytes;
            ULARGE_INTEGER totalBytes;
            ULARGE_INTEGER totalFreeBytes;

            if(GetDiskFreeSpaceExA(root,&freeBytes,&totalBytes,&totalFreeBytes))
            {
                totalBytesAll += totalBytes.QuadPart;
            }
        }
    }
    if(totalBytesAll > 0)
    {
        double gb = (double)totalBytesAll / 1024.0 / 1024.0 / 1024.0;
        sprintf(info->disk_size,"%.2f GB",gb);
    }
    else
    {
        strcpy(info->disk_size,"Unknown");
    }
}

//=========================================================
// 台式机 / 笔记本
//=========================================================
void get_device_type(SystemInfo* info)
{
    SYSTEM_POWER_STATUS sps;
    if(GetSystemPowerStatus(&sps))
    {
        if(sps.BatteryFlag != 128)
        {
            strcpy(info->device_type,"笔记本");
        }
        else
        {
            strcpy(info->device_type,"台式电脑");
        }
    }
    else
    {
        strcpy(info->device_type,"其他");
    }
}

//=========================================================
// 检测摄像头
//=========================================================
static BOOL HasCamera()
{
    IMFAttributes* pAttr = NULL;
    IMFActivate** ppDevices = NULL;
    UINT32 count = 0;

    HRESULT hr = MFCreateAttributes(&pAttr,1);
    if(FAILED(hr))
        return FALSE;

    hr = pAttr->SetGUID(
        MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
        MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);

    if(FAILED(hr))
    {
        pAttr->Release();
        return FALSE;
    }

    hr = MFEnumDeviceSources(
        pAttr,
        &ppDevices,
        &count);

    pAttr->Release();
    if(FAILED(hr))
        return FALSE;
    for(UINT32 i=0;i<count;i++)
    {
        ppDevices[i]->Release();
    }
    CoTaskMemFree(ppDevices);
    return count > 0;
}

void get_camera_info(SystemInfo* info)
{
    if(!info)
        return;
    if(HasCamera())
    {
        strcpy(info->camera_exists,"有");
    }
    else
    {
        strcpy(info->camera_exists,"无");
    }
}

//=========================================================
// 当前Windows登录用户名
//=========================================================
void get_user_name(SystemInfo* info)
{
    if(!info)
        return;
    DWORD size = sizeof(info->user_name);
    if(!GetUserNameA(info->user_name, &size))
    {
        strcpy(info->user_name, "Unknown");
    }
}

//=========================================================
// 判断当前进程是否具有管理员权限
//=========================================================
void get_user_admin_info(SystemInfo* info)
{
    if(!info)
        return;
    BOOL isAdmin = FALSE;
    PSID adminGroup = NULL;
    SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
    if(AllocateAndInitializeSid(&ntAuthority,2,SECURITY_BUILTIN_DOMAIN_RID,DOMAIN_ALIAS_RID_ADMINS,0, 0, 0, 0, 0, 0,&adminGroup))
    {
        if(!CheckTokenMembership(NULL, adminGroup, &isAdmin))
        {
            isAdmin = FALSE;
        }
        FreeSid(adminGroup);
    }
    if(isAdmin)
    {
        strcpy(info->is_admin, "是");
    }
    else
    {
        strcpy(info->is_admin, "否");
    }
}

int get_system_info(SystemInfo* info)
{
    if(!info)
        return -1;
    memset(info,0,sizeof(SystemInfo));
    get_device_name(info);
    get_memory_info(info);
    get_cpu_info(info);
    get_os_info(info);
    get_disk_size(info);
    get_device_type(info);
    get_camera_info(info);
    get_user_name(info);
    get_user_admin_info(info);
    return 0;
}

#endif