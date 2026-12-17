// include/util.h —— 公共工具：字符串 / 密码 / 会话与权限 / 登录防护 / 日志 / 交互
#pragma once
#include <string>
#include <vector>

// ---------- 字符串与时间 ----------
std::string trim(const std::string& s);
std::string nowStr();                                   // 2026-12-17 21:49:00
std::string stamp();                                    // 20261217_214900，用于文件名
std::vector<std::string> split(const std::string& s, char d);
std::string cleanField(const std::string& s);           // 去掉会破坏数据文件的 | 和换行
bool isUtf8(const std::string& s);
bool makeDir(const std::string& path);                  // 已存在也返回 true
std::vector<std::string> listDir(const std::string& path);

// ---------- 密码（加盐 SHA-256，存储格式 s1$盐$摘要） ----------
std::string sha256Hex(const std::string& data);
std::string makePwdHash(const std::string& pwd);        // 新密码：每次随机生成盐
bool verifyPwd(const std::string& pwd, const std::string& stored);   // 兼容旧版无盐哈希
bool isLegacyHash(const std::string& stored);           // 旧版 DJB2 哈希，登录成功后自动升级
bool isStrongPwd(const std::string& pwd);               // 至少 6 位，且同时含字母和数字
// 用“当前登录账号的盐”计算哈希，因此可以直接与该账号的 pwdHash 比较。
// 学生端、教师端的改密代码就是这样用的；给别的账号设密码请用 makePwdHash。
std::string hashPwd(const std::string& s);

// ---------- 会话与权限 ----------
enum Perm {
    PERM_SELF_VIEW,        // 查看本人信息与成绩
    PERM_CLASS_WORK,       // 所辖班级的学生信息与成绩
    PERM_ACCOUNT_MANAGE,   // 账号增删、禁用、重置密码
    PERM_DATA_MANAGE,      // 全量数据维护
    PERM_LOG_MANAGE,       // 操作日志检索、导出、清空
    PERM_BACKUP,           // 备份与恢复
    PERM_COUNT
};
void setSession(const std::string& uid, const std::string& role, const std::string& storedHash);
void clearSession();
std::string sessionUid();
bool hasPerm(const std::string& role, Perm p);          // 查固化的权限表
bool requirePerm(Perm p);                               // 检查当前会话，越权则提示并记日志
const char* permName(Perm p);

// ---------- 登录防护：连续 3 次输错锁定 5 分钟（重启程序不会解除） ----------
int  lockRemain(const std::string& role, const std::string& uid);   // 剩余锁定秒数，0 = 未锁定
int  recordLoginFail(const std::string& role, const std::string& uid); // 返回还能再试几次，0 = 已锁定
void clearLoginFail(const std::string& role, const std::string& uid);

// ---------- 输入与日志 ----------
void setupInput();                                      // Windows 控制台中文输入转 UTF-8
std::string readLine();                                 // 输入流结束时正常退出程序
void pause();
void logOp(const std::string& uid, const std::string& role,
           const std::string& action, const std::string& detail = "");

// ---------- 统一交互（放在命名空间里，不与各端的私有同名函数冲突） ----------
namespace ui {
const int PAGE_SIZE = 15;
bool parseInt(const std::string& s, int& v);
int  askInt(int lo, int hi, const std::string& tip);    // 非法输入一律重试
std::string askField(const std::string& tip);           // 读一个字段：拦截 | 和非法编码，可为空
bool confirm(const std::string& tip);                   // 只有 y / Y 算同意
int  width(const std::string& s);                       // 显示宽度，汉字算 2 列
std::string pad(const std::string& s, int w);
// 表格：超过 15 条自动分页，回车下一页，q 退出
void table(const std::vector<std::string>& head, const std::vector<int>& w,
           const std::vector<std::vector<std::string> >& rows);
}
