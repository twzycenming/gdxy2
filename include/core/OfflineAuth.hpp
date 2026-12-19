#ifndef OFFLINE_AUTH_HPP
#define OFFLINE_AUTH_HPP

/*
 * 客户端离线授权（PC）：
 *   - 授权码由 tools\授权 的生成器签发：RSA-SHA1 签名，payload 格式 V2|硬盘标识|签发时间|天数
 *   - 客户端用内嵌公钥 + 本机硬盘标识验签，验过后加密保存到 data/offline_auth.dat（不落明文授权码）
 *   - 断网 / 未连服务端时，只要离线授权在有效期内，商城按钮与 F12 GM 面板同样可用
 */

namespace OfflineAuth
{
enum Code
{
    OK              = 0,
    ERR_NO_DISK     = 1,   /* 取不到本机硬盘标识 */
    ERR_FORMAT      = 2,   /* 授权码格式不对 */
    ERR_MACHINE     = 3,   /* 不是本机硬盘的授权码 */
    ERR_EXPIRED     = 4,   /* 已过期 */
    ERR_TIME        = 5,   /* 签发时间在未来（系统时间异常） */
    ERR_SIGNATURE   = 6,   /* 签名校验失败（篡改/伪造） */
    ERR_FILE        = 7,   /* 文件读写失败 / 文件损坏 */
    ERR_NO_FILE     = 8    /* 还没有离线授权文件 */
};

struct Status
{
    int           code;
    bool          hasFile;
    unsigned long issueTime;
    unsigned long expireTime;
    int           daysRemaining;
};

/* 启动时调用：读取 data/offline_auth.dat，用 diskId 解密并验签 */
Status InitAndLoad(const char* diskId);

/* 收到服务端下发的授权码时调用：验签成功后加密写入 data/offline_auth.dat */
Status Install(const char* authCode, const char* diskId);

/* 当前是否存在有效离线授权（每次都会按当前时间复查过期） */
bool IsValid();
int  DaysRemaining();

} // namespace OfflineAuth

#endif // OFFLINE_AUTH_HPP