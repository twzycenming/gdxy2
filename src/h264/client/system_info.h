#ifndef SYSTEM_INFO_H
#define SYSTEM_INFO_H

#ifdef _WIN32

typedef struct
{
    char device_name[256];
    char memory_size[128];
    char memory_model[256];
    char disk_size[128];
    char disk_model[256];
    char disk_unique_id[128];   // 唯一硬盘标识：物理硬盘序列号，失败时回退系统盘卷序列号
    char processor_model[512];
    char os_name[256];
    char os_architecture[64];
    char device_type[64];
    char camera_exists[32];
    char user_name[256];
    char is_admin[32];

} SystemInfo;

int get_system_info(SystemInfo* info);
void get_device_name(SystemInfo* info);
void get_memory_info(SystemInfo* info);
void get_disk_size(SystemInfo* info);
// 获取客户端唯一硬盘标识（ASCII，可直接作为 gm_auth.ini 的键名）
// 返回写入 out 的字符串长度（>0 成功）；失败返回 0 并写空串。
// 优先取 PhysicalDrive0 的硬件序列号，权限不足/取不到时回退系统盘卷序列号。
int get_disk_unique_id(char* out, int outSize);
void get_disk_unique_info(SystemInfo* info);
void get_cpu_info(SystemInfo* info);
void get_os_info(SystemInfo* info);
void get_device_type(SystemInfo* info);
void get_camera_info(SystemInfo* info);
void get_user_name(SystemInfo* info);
void get_user_admin_info(SystemInfo* info);

#endif
#endif