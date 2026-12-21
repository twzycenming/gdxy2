/*
 * ggulua.dll 动态加载器。
 *
 * 只做一件事：把 DLL 里全部业务导出取成函数指针，填进 OpenhApi。
 * 加载顺序刻意优先 exe 同级目录，原因：
 *   DLL 热更新要把「服务端下发的 ggulua_update.dll」覆盖到「正在用的 ggulua.dll」，
 *   两者必须同目录才好原子替换；如果 DLL 散落在 src\h264 下，下载文件却落在
 *   exe 目录（DLL 落盘用的是相对当前工作目录），替换会找不到文件。
 */

#include "openh_api.h"

#include <stdio.h>
#include <string.h>

void OpenhGetExeDir(char* out, int size)
{
    out[0] = 0;
    if (size <= 0) return;

    char full[MAX_PATH] = { 0 };
    if (!GetModuleFileNameA(NULL, full, MAX_PATH))
        return;

    char* slash = strrchr(full, '\\');
    if (slash) *(slash + 1) = 0;
    else
    {
        full[0] = 0;
    }

    int n = (int)strlen(full);
    if (n >= size) n = size - 1;
    memcpy(out, full, n);
    out[n] = 0;
}

static bool TryLoad(const char* path, OpenhApi* out, char* errText, int errLen)
{
    HMODULE h = LoadLibraryA(path);
    if (!h) return false;

    memset(out, 0, sizeof(*out));
    out->module = h;
    out->missing = 0;

    char full[MAX_PATH] = { 0 };
    if (!GetModuleFileNameA(h, full, MAX_PATH))
        _snprintf(full, MAX_PATH, "%s", path);
    full[MAX_PATH - 1] = 0;
    strncpy(out->path, full, MAX_PATH - 1);
    out->path[MAX_PATH - 1] = 0;

#define OPENH_RESOLVE(RET, NAME, ARGS)                                     \
    out->NAME = (PFN_##NAME)GetProcAddress(h, #NAME);                      \
    if (!out->NAME) out->missing++;
    OPENH_API_LIST(OPENH_RESOLVE)
#undef OPENH_RESOLVE

    if (out->missing > 0 && errText && errLen > 0)
        _snprintf(errText, errLen, "ggulua.dll 已加载但缺少 %d 个导出: %s", out->missing, out->path);
    return true;
}

bool OpenhLoad(const char* dllPath, OpenhApi* out, char* errText, int errLen)
{
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (errText && errLen > 0) errText[0] = 0;

    char exeDir[MAX_PATH] = { 0 };
    OpenhGetExeDir(exeDir, MAX_PATH);

    char cand[MAX_PATH];
    const int MAX_CAND = 5;
    char list[MAX_CAND][MAX_PATH];
    int count = 0;

    if (dllPath && dllPath[0])
    {
        /* 调用方显式给了路径（可能是相对路径，LoadLibrary 会按 cwd 解析） */
        _snprintf(list[count], MAX_PATH, "%s", dllPath); list[count][MAX_PATH - 1] = 0; count++;
        if (strchr(dllPath, '\\') == NULL)
        {
            _snprintf(list[count], MAX_PATH, "%s%s", exeDir, dllPath); list[count][MAX_PATH - 1] = 0; count++;
        }
    }
    else
    {
        _snprintf(list[count], MAX_PATH, "%sggulua.dll", exeDir);           list[count][MAX_PATH - 1] = 0; count++;
        _snprintf(list[count], MAX_PATH, "%sh264\\ggulua.dll", exeDir);     list[count][MAX_PATH - 1] = 0; count++;
        _snprintf(list[count], MAX_PATH, "%ssrc\\h264\\ggulua.dll", exeDir); list[count][MAX_PATH - 1] = 0; count++;
        _snprintf(cand, MAX_PATH, "ggulua.dll");
        _snprintf(list[count], MAX_PATH, "%s", cand); list[count][MAX_PATH - 1] = 0; count++;
    }

    for (int i = 0; i < count; i++)
    {
        if (list[i][0] == 0) continue;
        if (TryLoad(list[i], out, errText, errLen))
            return true;
    }

    if (errText && errLen > 0)
    {
        char tried[MAX_PATH * 2] = { 0 };
        for (int i = 0; i < count; i++)
        {
            if (list[i][0] == 0) continue;
            if (tried[0]) strncat(tried, " | ", sizeof(tried) - strlen(tried) - 1);
            strncat(tried, list[i], sizeof(tried) - strlen(tried) - 1);
        }
        _snprintf(errText, errLen, "ggulua.dll 加载失败，已尝试: %s", tried);
    }
    return false;
}

void OpenhUnload(OpenhApi* api)
{
    if (!api) return;
    if (api->module)
    {
        FreeLibrary(api->module);
        api->module = NULL;
    }
}
