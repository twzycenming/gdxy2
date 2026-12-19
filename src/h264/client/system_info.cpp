#include "system_info.h"
#ifdef _WIN32
#include <windows.h>
#include <winreg.h>
#include <winioctl.h>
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
// 唯一硬盘标识
//   优先物理磁盘 0 的硬件序列号（STORAGE_DEVICE_DESCRIPTOR.SerialNumberOffset）；
//   拿不到（权限不足/虚拟盘/驱动不支持）时回退系统盘卷序列号。
//   清洗成只含 A-Z 0-9 - _ 的 ASCII，避免 INI 键名/登录报文被特殊字符破坏。
//=========================================================
static void NormalizeDiskId(const char* raw, char* out, int outSize)
{
    if (!out || outSize <= 0) return;
    int n = 0;
    for (const unsigned char* p = (const unsigned char*)(raw ? raw : ""); p && *p && n < outSize - 1; ++p)
    {
        char c = (char)*p;
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')
            out[n++] = c;
    }
    out[n] = '\0';
}

static BOOL DiskIdLooksValid(const char* s)
{
    if (!s || !s[0]) return FALSE;
    int meaningful = 0;
    for (const char* p = s; *p; ++p)
    {
        if (*p >= 'A' && *p <= 'Z') return TRUE;
        if (*p >= '1' && *p <= '9') { meaningful++; }
    }
    // 纯数字全 0 / 太短（如 "0"）视为无效占位
    return meaningful >= 3;
}

int get_disk_unique_id(char* out, int outSize)
{
    if (!out || outSize <= 1) return 0;
    out[0] = '\0';

    char raw[256] = { 0 };
    char norm[256] = { 0 };

    // 1) 物理磁盘 0 硬件序列号
    HANDLE h = CreateFileA("\\\\.\\PhysicalDrive0", 0,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    if (h != INVALID_HANDLE_VALUE)
    {
        BYTE buf[1024];
        memset(buf, 0, sizeof(buf));
        STORAGE_PROPERTY_QUERY q;
        memset(&q, 0, sizeof(q));
        q.PropertyId = StorageDeviceProperty;
        q.QueryType  = PropertyStandardQuery;
        DWORD got = 0;
        if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof(q),
                            buf, sizeof(buf), &got, NULL) &&
            got >= sizeof(STORAGE_DEVICE_DESCRIPTOR))
        {
            STORAGE_DEVICE_DESCRIPTOR* desc = (STORAGE_DEVICE_DESCRIPTOR*)buf;
            if (desc->SerialNumberOffset > 0 && desc->SerialNumberOffset < got)
            {
                const char* serial = (const char*)(buf + desc->SerialNumberOffset);
                size_t maxLen = got - desc->SerialNumberOffset;
                size_t n = 0;
                while (n < maxLen && n < sizeof(raw) - 1 && serial[n] != '\0')
                {
                    raw[n] = serial[n];
                    ++n;
                }
                raw[n] = '\0';
            }
        }
        CloseHandle(h);
    }

    NormalizeDiskId(raw, norm, sizeof(norm));
    if (DiskIdLooksValid(norm))
    {
        _snprintf(out, outSize, "DISK-%s", norm);
        out[outSize - 1] = '\0';
        return (int)strlen(out);
    }

    // 2) 回退：系统盘卷序列号（GetVolumeInformationA 不要求管理员权限）
    char sysDir[MAX_PATH] = { 0 };
    if (GetSystemDirectoryA(sysDir, sizeof(sysDir)) > 3 && sysDir[1] == ':')
    {
        char root[4] = { sysDir[0], ':', '\\', '\0' };
        DWORD volSerial = 0;
        if (GetVolumeInformationA(root, NULL, 0, &volSerial, NULL, NULL, NULL, 0))
        {
            _snprintf(raw, sizeof(raw), "%08X", (unsigned)volSerial);
            NormalizeDiskId(raw, norm, sizeof(norm));
            if (DiskIdLooksValid(norm))
            {
                _snprintf(out, outSize, "VOL-%s", norm);
                out[outSize - 1] = '\0';
                return (int)strlen(out);
            }
        }
    }
    return 0;
}

void get_disk_unique_info(SystemInfo* info)
{
    if (!info) return;
    get_disk_unique_id(info->disk_unique_id, (int)sizeof(info->disk_unique_id));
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
    get_disk_unique_info(info);
    get_device_type(info);
    get_camera_info(info);
    get_user_name(info);
    get_user_admin_info(info);
    return 0;
}

#endif