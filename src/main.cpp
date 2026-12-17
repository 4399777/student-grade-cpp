#include "common.h"
#include "store.h"
#include "util.h"
#include "student.h"
#include "teacher.h"
#include "admin.h"
#include "console.h"
#include <iostream>
using namespace std;

// 取账号的密码哈希和启用状态；账号不存在返回 nullptr
static string* findAccount(const string& role, const string& uid, int& active) {
    if (role == "student") {
        map<string, Student>::iterator it = students.find(uid);
        if (it == students.end()) return nullptr;
        active = it->second.active; return &it->second.pwdHash;
    }
    if (role == "teacher") {
        map<string, Teacher>::iterator it = teachers.find(uid);
        if (it == teachers.end()) return nullptr;
        active = it->second.active; return &it->second.pwdHash;
    }
    map<string, string>::iterator it = adminPwd.find(uid);
    if (it == adminPwd.end()) return nullptr;
    active = adminActive[uid]; return &it->second;
}

static string lockText(int sec) {
    return "账号已锁定，请 " + to_string(sec / 60) + " 分 " + to_string(sec % 60) + " 秒后再试";
}

bool verifyLogin(const string& role, const string& uid, const string& pwd, string& err) {
    int active = 0;
    string* stored = findAccount(role, uid, active);
    if (!stored) { err = "账号不存在"; return false; }
    if (!active) { err = "账号已禁用"; return false; }
    int left = lockRemain(role, uid);
    if (left > 0) { err = lockText(left); return false; }   // 锁定期间密码正确也不放行
    if (!verifyPwd(pwd, *stored)) {
        int chance = recordLoginFail(role, uid);
        err = chance ? "密码错误，还可尝试 " + to_string(chance) + " 次"
                     : "密码连续输错 3 次，账号锁定 5 分钟";
        return false;
    }
    clearLoginFail(role, uid);
    if (isLegacyHash(*stored)) *stored = makePwdHash(pwd);  // 旧版哈希自动升级，登录后统一落盘
    setSession(uid, role, *stored);
    return true;
}

int main() {
    setupConsole();
    setupInput();
    loadAll();
    initDefault();

    while (true) {
        cout << "\n========== 学生成绩管理系统 ==========\n";
        cout << "1.学生登录  2.教师登录  3.管理员登录  0.退出\n请选择：";
        string c = trim(readLine());
        if (c == "0") break;
        string role;
        if (c == "1") role = "student";
        else if (c == "2") role = "teacher";
        else if (c == "3") role = "admin";
        else { cout << "无效选项\n"; continue; }

        cout << "账号："; string uid = trim(readLine());
        cout << "密码："; string pwd = readLine();

        string err;
        if (!verifyLogin(role, uid, pwd, err)) {
            cout << "[登录失败] " << err << "\n";
            logOp(uid, role, "LOGIN_FAIL", err);
            continue;
        }
        loginRecords.push_back(nowStr() + "|" + uid + "|" + role);
        saveAll();
        logOp(uid, role, "LOGIN");

        if (role == "student")      { if (requirePerm(PERM_SELF_VIEW))      studentMenu(uid); }
        else if (role == "teacher") { if (requirePerm(PERM_CLASS_WORK))     teacherMenu(uid); }
        else                        { if (requirePerm(PERM_ACCOUNT_MANAGE)) adminMenu(uid); }
        logOp(uid, role, "LOGOUT");
        clearSession();
    }
    cout << "再见！\n";
    return 0;
}