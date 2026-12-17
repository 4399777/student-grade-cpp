// src/admin.cpp —— 管理员端模块
// 负责：（三）1 全局账号管理 / 2 权限管控 / 3 全量数据维护
//       （四）3 操作日志检索、导出、权限化清空
//       （五）1 数据备份与恢复 / 2 密码安全（散列与锁定在 util.cpp）
#include "admin.h"
#include "common.h"
#include "store.h"
#include "util.h"
#include "rank.h"
#include <iostream>
#include <fstream>
#include <algorithm>
#include <cctype>
#include <set>
using namespace std;

typedef vector<string> Row;
static const char* DEFAULT_PWD = "123456";

// ===================== 小工具 =====================
static void adminLog(const string& action, const string& detail = "") {
    logOp(sessionUid(), "admin", action, detail);
}

static void done(const string& msg) { cout << "  [成功] " << msg << "\n"; pause(); }
static void fail(const string& msg) { cout << "  [失败] " << msg << "\n"; pause(); }

static string num(size_t n) { return to_string((unsigned long)n); }

static string roleName(const string& role) {
    if (role == "student") return "学生";
    if (role == "teacher") return "教师";
    if (role == "admin")   return "管理员";
    return role;
}

// 编号会写进数据文件和文件名，只允许字母、数字、下划线
static bool validId(const string& s) {
    if (s.empty() || s.size() > 20 || s == "all") return false;   // all 是批量操作的关键字
    for (unsigned char c : s) if (c >= 0x80 || (!isalnum(c) && c != '_')) return false;
    return true;
}

static bool validPhone(const string& s) {               // 允许留空，填了就必须是 11 位数字
    if (s.empty()) return true;
    if (s.size() != 11) return false;
    for (unsigned char c : s) if (!isdigit(c)) return false;
    return true;
}

static bool validGrade(const string& s) {
    if (s.size() != 4) return false;
    for (unsigned char c : s) if (!isdigit(c)) return false;
    return true;
}

static bool validSubject(const string& s) {
    return !s.empty() && s.size() <= 30 && s.find_first_of("|,#") == string::npos;
}

static bool idTaken(const string& id) {                 // 三类账号共用一个编号空间，避免混淆
    return students.count(id) || teachers.count(id) || adminPwd.count(id);
}

static string classLabel(const string& cid) {
    map<string, ClassInfo>::iterator it = classes.find(cid);
    return it == classes.end() ? cid + "（不存在）" : cid + " " + it->second.name;
}

static string joinStr(const vector<string>& v, const string& sep) {
    string r;
    for (size_t i = 0; i < v.size(); ++i) { if (i) r += sep; r += v[i]; }
    return r;
}

// 班级与教师的对应关系存了两份（ClassInfo.teacherId 和 Teacher.classIds），只通过这里修改
static void assignTeacher(const string& cid, const string& tid) {
    for (map<string, Teacher>::iterator it = teachers.begin(); it != teachers.end(); ++it) {
        vector<string>& v = it->second.classIds;
        v.erase(remove(v.begin(), v.end(), cid), v.end());
    }
    if (classes.count(cid)) classes[cid].teacherId = tid;
    if (!tid.empty() && teachers.count(tid)) teachers[tid].classIds.push_back(cid);
}

static void eraseLoginRecords(const string& uid) {      // 否则以后重建同号账号会看到旧主人的记录
    vector<string> keep;
    for (size_t i = 0; i < loginRecords.size(); ++i) {
        Row p = split(loginRecords[i], '|');
        if (p.size() < 2 || p[1] != uid) keep.push_back(loginRecords[i]);
    }
    loginRecords.swap(keep);
}

// 批量改动前留一份备份；备份不成功就不继续
static bool autoBackup(const string& reason) {
    string name, err;
    if (backupData(reason, name, err)) { cout << "  已自动备份到 backup/" << name << "\n"; return true; }
    fail("自动备份失败，操作已取消：" + err);
    return false;
}

static string askExistingClass(const string& tip) {     // 返回空串表示取消
    while (true) {
        string c = ui::askField(tip);
        if (c.empty() || classes.count(c)) return c;
        cout << "  [输入无效] 班级不存在，直接回车可取消\n";
    }
}

// ===================== （三）1 账号管理 =====================
static void listAccounts() {
    cout << "\n--- 账号查询 ---\n";
    int t = ui::askInt(0, 3, "  1.学生  2.教师  3.全部  0.返回\n  请选择：");
    if (t == 0) return;
    string key = ui::askField("  关键字（编号 / 姓名 / 班级，直接回车显示全部）：");
    vector<Row> rows;
    if (t != 2)
        for (map<string, Student>::iterator it = students.begin(); it != students.end(); ++it) {
            Student& s = it->second;
            if ((s.id + "|" + s.name + "|" + s.classId).find(key) == string::npos) continue;
            string st = !s.active ? "已禁用" : lockRemain("student", s.id) ? "已锁定" : "正常";
            rows.push_back(Row{s.id, "学生", s.name, s.classId, s.phone, st});
        }
    if (t != 1)
        for (map<string, Teacher>::iterator it = teachers.begin(); it != teachers.end(); ++it) {
            Teacher& s = it->second;
            string cs = joinStr(s.classIds, ",");
            if ((s.id + "|" + s.name + "|" + cs).find(key) == string::npos) continue;
            string st = !s.active ? "已禁用" : lockRemain("teacher", s.id) ? "已锁定" : "正常";
            rows.push_back(Row{s.id, "教师", s.name, cs.empty() ? "-" : cs, s.phone, st});
        }
    ui::table(Row{"编号", "身份", "姓名", "班级", "电话", "状态"}, vector<int>{16, 8, 14, 18, 14, 8}, rows);
    adminLog("QUERY_ACCOUNT", "关键字[" + key + "] 命中 " + num(rows.size()) + " 条");
    pause();
}

static string askNewId(const string& tip) {
    while (true) {
        string id = ui::askField(tip);
        if (id.empty()) return id;
        if (!validId(id)) cout << "  [输入无效] 编号只能用字母、数字、下划线，最多 20 位\n";
        else if (idTaken(id)) cout << "  [输入无效] 编号 " << id << " 已存在\n";
        else return id;
    }
}

static string askPhone(const string& tip) {
    while (true) {
        string p = ui::askField(tip);
        if (validPhone(p)) return p;
        cout << "  [输入无效] 电话应为 11 位数字\n";
    }
}

static void addStudent() {
    cout << "\n--- 新增学生（学号直接回车取消）---\n";
    if (classes.empty()) { fail("还没有班级，请先在“数据维护”里新增班级"); return; }
    Student s;
    s.id = askNewId("  学号："); if (s.id.empty()) return;
    while ((s.name = ui::askField("  姓名：")).empty()) cout << "  [输入无效] 姓名不能为空\n";
    s.gender = ui::askInt(1, 2, "  性别（1.男  2.女）：") == 1 ? "男" : "女";
    s.classId = askExistingClass("  班级编号（直接回车取消）："); if (s.classId.empty()) return;
    s.grade = classes[s.classId].grade;                 // 年级跟随班级
    s.phone = askPhone("  电话（可留空）：");
    s.pwdHash = makePwdHash(DEFAULT_PWD);
    students[s.id] = s;
    saveAll();
    adminLog("ADD_STUDENT", s.id + " " + s.name + " " + s.classId);
    done("已新增学生 " + s.id + " " + s.name + "，初始密码 " + DEFAULT_PWD);
}

static void addTeacher() {
    cout << "\n--- 新增教师（工号直接回车取消）---\n";
    Teacher t;
    t.id = askNewId("  工号："); if (t.id.empty()) return;
    while ((t.name = ui::askField("  姓名：")).empty()) cout << "  [输入无效] 姓名不能为空\n";
    t.phone = askPhone("  电话（可留空）：");
    t.pwdHash = makePwdHash(DEFAULT_PWD);
    teachers[t.id] = t;
    saveAll();
    adminLog("ADD_TEACHER", t.id + " " + t.name);
    done("已新增教师 " + t.id + " " + t.name + "，初始密码 " + DEFAULT_PWD + "。负责班级请在“数据维护 - 班级”里分配");
}

// 批量新增：先整表校验，有一处错误就整批不导入（与教师端成绩导入的规则一致）
static void importAccounts() {
    cout << "\n--- 批量新增账号（TXT，UTF-8 编码）---\n"
         << "  学生：S|学号|姓名|性别|班级编号|电话\n"
         << "  教师：T|工号|姓名|电话\n"
         << "  # 开头为注释，初始密码统一为 " << DEFAULT_PWD << "\n";
    string path = ui::askField("  文件路径（直接回车用 samples/accounts_demo.txt，0 取消）：");
    if (path == "0") return;
    if (path.empty()) path = "samples/accounts_demo.txt";
    ifstream f(path.c_str());
    if (!f) { adminLog("IMPORT_ACCOUNT_FAIL", path + " 打不开"); fail("打不开文件：" + path); return; }

    vector<Student> ns; vector<Teacher> nt; vector<string> errs;
    set<string> seen;
    string line; int ln = 0;
    while (getline(f, line)) {
        ++ln;
        if (ln == 1 && line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);   // 记事本的 BOM
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        string at = "第 " + to_string(ln) + " 行：";
        if (!isUtf8(line)) { errs.push_back(at + "不是 UTF-8 编码，请把文件另存为 UTF-8"); continue; }
        Row p = split(line, '|');
        for (size_t i = 0; i < p.size(); ++i) p[i] = trim(p[i]);
        bool isS = p[0] == "S" && p.size() == 6, isT = p[0] == "T" && p.size() == 4;
        if (!isS && !isT) { errs.push_back(at + "格式不对，应为 S 开头 6 列或 T 开头 4 列"); continue; }
        if (!validId(p[1])) { errs.push_back(at + "编号 " + p[1] + " 不合法"); continue; }
        if (idTaken(p[1])) { errs.push_back(at + "编号 " + p[1] + " 已存在"); continue; }
        if (!seen.insert(p[1]).second) { errs.push_back(at + "编号 " + p[1] + " 在文件中重复"); continue; }
        if (p[2].empty()) { errs.push_back(at + "姓名为空"); continue; }
        if (!validPhone(p.back())) { errs.push_back(at + "电话应为 11 位数字或留空"); continue; }
        if (isS) {
            if (p[3] != "男" && p[3] != "女") { errs.push_back(at + "性别只能是 男 或 女"); continue; }
            if (!classes.count(p[4])) { errs.push_back(at + "班级 " + p[4] + " 不存在"); continue; }
            Student s; s.id = p[1]; s.name = p[2]; s.gender = p[3]; s.classId = p[4];
            s.grade = classes[p[4]].grade; s.phone = p[5];
            ns.push_back(s);
        } else {
            Teacher t; t.id = p[1]; t.name = p[2]; t.phone = p[3];
            nt.push_back(t);
        }
    }
    if (!errs.empty()) {
        cout << "\n  [校验失败] 共 " << errs.size() << " 处错误，本次不导入任何账号：\n";
        for (size_t i = 0; i < errs.size() && i < 10; ++i) cout << "    - " << errs[i] << "\n";
        if (errs.size() > 10) cout << "    ...（其余 " << errs.size() - 10 << " 处略）\n";
        adminLog("IMPORT_ACCOUNT_FAIL", path + " " + num(errs.size()) + " 处错误");
        pause(); return;
    }
    if (ns.empty() && nt.empty()) { fail("文件中没有可导入的账号"); return; }
    if (!ui::confirm("  将新增学生 " + num(ns.size()) + " 人、教师 " + num(nt.size()) + " 人，确认？")) return;
    for (size_t i = 0; i < ns.size(); ++i) { ns[i].pwdHash = makePwdHash(DEFAULT_PWD); students[ns[i].id] = ns[i]; }
    for (size_t i = 0; i < nt.size(); ++i) { nt[i].pwdHash = makePwdHash(DEFAULT_PWD); teachers[nt[i].id] = nt[i]; }
    saveAll();
    adminLog("IMPORT_ACCOUNT", path + " 学生 " + num(ns.size()) + " 教师 " + num(nt.size()));
    done("已新增学生 " + num(ns.size()) + " 人、教师 " + num(nt.size()) + " 人");
}

struct Target { string role, id; };

static string targetName(const Target& t) {
    return t.role == "student" ? students[t.id].name : teachers[t.id].name;
}

// 解析批量目标：单个编号、逗号或空格分隔的多个编号、起止范围 A-B、班级编号（该班全部学生）、all
static vector<Target> askTargets() {
    vector<Target> r;
    cout << "  可输入：编号；多个编号用逗号隔开；范围如 20210001-20210006；\n"
         << "          班级编号（该班全部学生）；all（全部学生和教师）。直接回车取消\n";
    string in = ui::askField("  目标账号：");
    for (size_t p; (p = in.find("，")) != string::npos; ) in.replace(p, 3, ",");
    for (size_t i = 0; i < in.size(); ++i) if (in[i] == ' ') in[i] = ',';

    set<string> got; vector<string> unknown;
    Row parts = split(in, ',');
    for (size_t i = 0; i < parts.size(); ++i) {
        const string& k = parts[i];
        if (k.empty()) continue;
        size_t dash = k.find('-');
        string a = k, b = k;
        if (dash != string::npos) { a = k.substr(0, dash); b = k.substr(dash + 1); }
        bool hit = false;
        for (map<string, Student>::iterator it = students.begin(); it != students.end(); ++it) {
            const string& id = it->first;
            bool in1 = id.size() == a.size() && a.size() == b.size() && id >= a && id <= b;
            if (in1 || k == "all" || it->second.classId == k) {
                hit = true;
                if (got.insert(id).second) r.push_back(Target{"student", id});
            }
        }
        for (map<string, Teacher>::iterator it = teachers.begin(); it != teachers.end(); ++it) {
            const string& id = it->first;
            bool in1 = id.size() == a.size() && a.size() == b.size() && id >= a && id <= b;
            if (in1 || k == "all") {
                hit = true;
                if (got.insert(id).second) r.push_back(Target{"teacher", id});
            }
        }
        if (!hit) unknown.push_back(k);
    }
    if (!unknown.empty()) cout << "  [提示] 没有匹配的账号，已忽略：" << joinStr(unknown, "、") << "\n";
    if (r.empty()) { cout << "  没有选中任何账号\n"; return r; }
    cout << "  已选中 " << r.size() << " 个账号：";
    for (size_t i = 0; i < r.size() && i < 8; ++i) cout << r[i].id << " " << targetName(r[i]) << "  ";
    if (r.size() > 8) cout << "...";
    cout << "\n";
    return r;
}

static string targetLog(const vector<Target>& ts) {
    vector<string> ids;
    for (size_t i = 0; i < ts.size(); ++i) ids.push_back(ts[i].id);
    return num(ts.size()) + " 个：" + joinStr(ids, ",");
}

static void deleteAccounts() {
    cout << "\n--- 删除账号（支持批量）---\n";
    vector<Target> ts = askTargets();
    if (ts.empty()) { pause(); return; }
    if (!ui::confirm("  学生的成绩和登录记录会一并删除，教师负责的班级会变为未分配。确认删除？")) return;
    if (!autoBackup("删除账号前自动备份")) return;
    for (size_t i = 0; i < ts.size(); ++i) {
        const string& id = ts[i].id;
        if (ts[i].role == "student") {
            students.erase(id); scores.erase(id);
        } else {
            for (map<string, ClassInfo>::iterator it = classes.begin(); it != classes.end(); ++it)
                if (it->second.teacherId == id) it->second.teacherId.clear();
            teachers.erase(id);
        }
        eraseLoginRecords(id);
        clearLoginFail(ts[i].role, id);
    }
    saveAll();
    adminLog("DEL_ACCOUNT", targetLog(ts));
    done("已删除 " + num(ts.size()) + " 个账号，误删可用“备份与恢复”找回");
}

static void toggleAccounts() {
    cout << "\n--- 禁用 / 启用账号（支持批量）---\n";
    int c = ui::askInt(0, 2, "  1.禁用  2.启用  0.返回\n  请选择：");
    if (c == 0) return;
    vector<Target> ts = askTargets();
    if (ts.empty()) { pause(); return; }
    string word = c == 1 ? "禁用" : "启用";
    if (!ui::confirm("  确认" + word + "？")) return;
    for (size_t i = 0; i < ts.size(); ++i) {
        if (ts[i].role == "student") students[ts[i].id].active = (c == 2);
        else                         teachers[ts[i].id].active = (c == 2);
    }
    saveAll();
    adminLog(c == 1 ? "DISABLE_ACCOUNT" : "ENABLE_ACCOUNT", targetLog(ts));
    done("已" + word + " " + num(ts.size()) + " 个账号");
}

static void resetPasswords() {
    cout << "\n--- 重置密码（支持批量，同时解除登录锁定）---\n";
    vector<Target> ts = askTargets();
    if (ts.empty()) { pause(); return; }
    string pwd;
    while (true) {
        cout << "  新密码（直接回车用默认密码 " << DEFAULT_PWD << "）：";
        pwd = readLine();
        if (pwd.empty()) { pwd = DEFAULT_PWD; break; }
        if (isStrongPwd(pwd)) break;
        cout << "  [输入无效] 密码至少 6 位，且同时包含字母和数字\n";
    }
    if (!ui::confirm("  确认重置？")) return;
    for (size_t i = 0; i < ts.size(); ++i) {
        string& h = ts[i].role == "student" ? students[ts[i].id].pwdHash : teachers[ts[i].id].pwdHash;
        h = makePwdHash(pwd);                           // 每个账号一份独立的盐
        clearLoginFail(ts[i].role, ts[i].id);
    }
    saveAll();
    adminLog("RESET_PWD", targetLog(ts));               // 日志里不记密码
    done("已重置 " + num(ts.size()) + " 个账号的密码");
}

static void accountMenu() {
    while (requirePerm(PERM_ACCOUNT_MANAGE)) {
        cout << "\n====== 账号管理 ======\n"
             << "  1.查询账号      2.新增学生      3.新增教师\n"
             << "  4.批量新增TXT   5.删除账号      6.禁用/启用\n"
             << "  7.重置密码      0.返回\n";
        switch (ui::askInt(0, 7, "请选择：")) {
        case 1: listAccounts(); break;
        case 2: addStudent(); break;
        case 3: addTeacher(); break;
        case 4: importAccounts(); break;
        case 5: deleteAccounts(); break;
        case 6: toggleAccounts(); break;
        case 7: resetPasswords(); break;
        default: return;
        }
    }
}

// ===================== （三）3 全量数据维护 =====================
static void editStudentInfo() {
    cout << "\n--- 修改学生信息 ---\n";
    string id = ui::askField("  学号（直接回车取消）："); if (id.empty()) return;
    map<string, Student>::iterator it = students.find(id);
    if (it == students.end()) { fail("学号不存在"); return; }
    Student& s = it->second;
    cout << "  当前：" << s.name << " | " << s.gender << " | " << s.grade << " 级 | "
         << classLabel(s.classId) << " | " << s.phone << "\n";
    int c = ui::askInt(0, 5, "  1.姓名  2.性别  3.年级  4.班级  5.电话  0.取消\n  请选择：");
    if (c == 0) return;
    string* field[] = {&s.name, &s.gender, &s.grade, &s.classId, &s.phone};
    string nv = c == 4 ? askExistingClass("  新班级编号：") : ui::askField("  新值：");
    if (nv.empty()) { cout << "  已取消\n"; pause(); return; }
    if (c == 2 && nv != "男" && nv != "女") { fail("性别只能是 男 或 女"); return; }
    if (c == 3 && !validGrade(nv)) { fail("年级应为 4 位数字，如 2021"); return; }
    if (c == 5 && !validPhone(nv)) { fail("电话应为 11 位数字"); return; }
    string old = *field[c - 1];
    *field[c - 1] = nv;
    if (c == 4) s.grade = classes[nv].grade;
    saveAll();
    adminLog("EDIT_STUDENT", id + " " + old + "=>" + nv);
    done("已保存");
}

static void editTeacherInfo() {
    cout << "\n--- 修改教师信息 ---\n";
    string id = ui::askField("  工号（直接回车取消）："); if (id.empty()) return;
    map<string, Teacher>::iterator it = teachers.find(id);
    if (it == teachers.end()) { fail("工号不存在"); return; }
    Teacher& t = it->second;
    cout << "  当前：" << t.name << " | " << t.phone << " | 负责班级：" << joinStr(t.classIds, ",") << "\n";
    int c = ui::askInt(0, 2, "  1.姓名  2.电话  0.取消（负责班级请在班级维护里分配）\n  请选择：");
    if (c == 0) return;
    string nv = ui::askField("  新值：");
    if (nv.empty()) { cout << "  已取消\n"; pause(); return; }
    if (c == 2 && !validPhone(nv)) { fail("电话应为 11 位数字"); return; }
    string& f = c == 1 ? t.name : t.phone;
    string old = f;
    f = nv;
    saveAll();
    adminLog("EDIT_TEACHER", id + " " + old + "=>" + nv);
    done("已保存");
}

static int pickSubject() {                              // 返回下标，-1 表示取消
    cout << "  科目：";
    for (size_t i = 0; i < SUBJECTS.size(); ++i) cout << i + 1 << "." << SUBJECTS[i] << " ";
    cout << "0.取消\n";
    return ui::askInt(0, (int)SUBJECTS.size(), "  请选择科目：") - 1;
}

static void scoreMenu() {
    cout << "\n--- 成绩维护（全校）---\n";
    int c = ui::askInt(0, 2, "  1.查询  2.修改 / 删除  0.返回\n  请选择：");
    if (c == 0) return;
    if (c == 1) {
        string key = ui::askField("  关键字（学号 / 姓名 / 班级，直接回车显示全部）：");
        vector<Row> rows;
        for (map<string, Student>::iterator it = students.begin(); it != students.end(); ++it) {
            Student& s = it->second;
            if ((s.id + "|" + s.name + "|" + s.classId).find(key) == string::npos) continue;
            Row r{s.id, s.name, s.classId};
            for (size_t k = 0; k < SUBJECTS.size(); ++k) {
                int v = 0;
                r.push_back(scoreOf(s.id, SUBJECTS[k], v) ? to_string(v) : "-");
            }
            r.push_back(to_string(totalOf(s.id)));
            rows.push_back(r);
        }
        Row head{"学号", "姓名", "班级"};
        vector<int> w{16, 12, 12};
        for (size_t k = 0; k < SUBJECTS.size(); ++k) {
            head.push_back(SUBJECTS[k]);
            w.push_back(max(6, ui::width(SUBJECTS[k]) + 2));
        }
        head.push_back("总分"); w.push_back(6);
        ui::table(head, w, rows);
        adminLog("QUERY_SCORE", "关键字[" + key + "] 命中 " + num(rows.size()) + " 条");
        pause(); return;
    }
    string id = ui::askField("  学号（直接回车取消）："); if (id.empty()) return;
    if (!students.count(id)) { fail("学号不存在"); return; }
    cout << "  " << students[id].name << "：";
    for (size_t k = 0; k < SUBJECTS.size(); ++k) {
        int v = 0;
        cout << SUBJECTS[k] << "=" << (scoreOf(id, SUBJECTS[k], v) ? to_string(v) : "-") << "  ";
    }
    cout << "\n";
    int k = pickSubject(); if (k < 0) return;
    int old = 0, nv = 0;
    bool has = scoreOf(id, SUBJECTS[k], old);
    string from = has ? to_string(old) : "-";
    while (true) {
        string in = ui::askField("  新分数 0~100（d 删除该成绩，直接回车取消）：");
        if (in.empty()) return;
        if (in == "d" || in == "D") {
            if (!has) { fail("该科本来就没有成绩"); return; }
            if (!ui::confirm("  确认删除这条成绩？")) return;
            scores[id].erase(SUBJECTS[k]);
            saveAll();
            adminLog("DEL_SCORE", id + " " + SUBJECTS[k] + " 原 " + from);
            done("已删除"); return;
        }
        if (ui::parseInt(in, nv) && nv >= 0 && nv <= 100) break;
        cout << "  [输入无效] 分数必须是 0~100 的整数\n";
    }
    scores[id][SUBJECTS[k]] = nv;
    saveAll();
    adminLog("SET_SCORE", id + " " + SUBJECTS[k] + " " + from + "=>" + to_string(nv));
    done(students[id].name + " " + SUBJECTS[k] + " = " + to_string(nv));
}

static string askTeacher() {                            // "-" 表示不分配，空串表示取消
    while (true) {
        string t = ui::askField("  班主任工号（- 表示暂不分配，直接回车取消）：");
        if (t.empty() || t == "-" || teachers.count(t)) return t;
        cout << "  [输入无效] 工号不存在\n";
    }
}

static void classMenu() {
    cout << "\n--- 班级维护 ---\n";
    vector<Row> rows;
    for (map<string, ClassInfo>::iterator it = classes.begin(); it != classes.end(); ++it) {
        ClassInfo& c = it->second;
        string t = teachers.count(c.teacherId) ? c.teacherId + " " + teachers[c.teacherId].name : "未分配";
        rows.push_back(Row{c.id, c.name, c.grade, t, num(studentsOfClass(c.id).size())});
    }
    ui::table(Row{"编号", "名称", "年级", "班主任", "人数"}, vector<int>{14, 20, 8, 18, 6}, rows);
    int c = ui::askInt(0, 5, "\n  1.新增  2.改名称  3.改年级  4.分配班主任  5.删除  0.返回\n  请选择：");
    if (c == 0) return;
    if (c == 1) {
        ClassInfo n;
        n.id = ui::askField("  班级编号（直接回车取消）："); if (n.id.empty()) return;
        if (!validId(n.id)) { fail("编号只能用字母、数字、下划线，最多 20 位"); return; }
        if (classes.count(n.id)) { fail("班级编号已存在"); return; }
        n.name = ui::askField("  班级名称："); if (n.name.empty()) { fail("名称不能为空"); return; }
        n.grade = ui::askField("  年级（如 2021）："); if (!validGrade(n.grade)) { fail("年级应为 4 位数字"); return; }
        string t = askTeacher(); if (t.empty()) return;
        classes[n.id] = n;
        assignTeacher(n.id, t == "-" ? "" : t);
        saveAll();
        adminLog("ADD_CLASS", n.id + " " + n.name);
        done("已新增班级 " + n.id); return;
    }
    string id = askExistingClass("  班级编号（直接回车取消）："); if (id.empty()) return;
    ClassInfo& cl = classes[id];
    if (c == 5) {
        size_t n = studentsOfClass(id).size();
        if (n) { fail("该班还有 " + num(n) + " 名学生，请先转班或删除学生"); return; }
        if (!ui::confirm("  确认删除班级 " + id + "？")) return;
        assignTeacher(id, "");
        classes.erase(id);
        saveAll();
        adminLog("DEL_CLASS", id);
        done("已删除班级 " + id); return;
    }
    string old, nv;
    if (c == 4) {
        nv = askTeacher(); if (nv.empty()) return;
        old = cl.teacherId.empty() ? "-" : cl.teacherId;
        assignTeacher(id, nv == "-" ? "" : nv);
    } else if (c == 2) {
        nv = ui::askField("  新名称："); if (nv.empty()) return;
        old = cl.name; cl.name = nv;
    } else {
        nv = ui::askField("  新年级（本班学生的年级会同步修改）："); if (nv.empty()) return;
        if (!validGrade(nv)) { fail("年级应为 4 位数字，如 2021"); return; }
        old = cl.grade; cl.grade = nv;
        vector<string> ids = studentsOfClass(id);
        for (size_t i = 0; i < ids.size(); ++i) students[ids[i]].grade = nv;
    }
    saveAll();
    adminLog("EDIT_CLASS", id + " " + old + "=>" + nv);
    done("已保存");
}

static void subjectMenu() {
    cout << "\n--- 科目维护 ---\n  当前科目：" << joinStr(SUBJECTS, "、") << "\n";
    int c = ui::askInt(0, 3, "  1.新增  2.改名  3.删除  0.返回\n  请选择：");
    if (c == 0) return;
    if (c == 3) {
        if (SUBJECTS.size() <= 1) { fail("至少要保留一个科目"); return; }
        int k = pickSubject(); if (k < 0) return;
        string name = SUBJECTS[k];
        size_t n = 0;
        for (map<string, map<string, int> >::iterator it = scores.begin(); it != scores.end(); ++it)
            n += it->second.count(name);
        if (!ui::confirm("  “" + name + "”的 " + num(n) + " 条成绩会一并删除，确认？")) return;
        if (!autoBackup("删除科目前自动备份")) return;
        SUBJECTS.erase(SUBJECTS.begin() + k);
        for (map<string, map<string, int> >::iterator it = scores.begin(); it != scores.end(); ++it)
            it->second.erase(name);
        saveAll();
        adminLog("DEL_SUBJECT", name + " 及 " + num(n) + " 条成绩");
        done("已删除科目 " + name); return;
    }
    int k = -1;
    if (c == 2) { k = pickSubject(); if (k < 0) return; }
    string name = ui::askField("  科目名称（直接回车取消）："); if (name.empty()) return;
    if (!validSubject(name)) { fail("名称过长，或包含 | , #"); return; }
    if (find(SUBJECTS.begin(), SUBJECTS.end(), name) != SUBJECTS.end()) { fail("科目已存在"); return; }
    if (c == 1) {
        SUBJECTS.push_back(name);
        adminLog("ADD_SUBJECT", name);
    } else {
        string old = SUBJECTS[k];
        SUBJECTS[k] = name;
        for (map<string, map<string, int> >::iterator it = scores.begin(); it != scores.end(); ++it) {
            map<string, int>::iterator j = it->second.find(old);
            if (j == it->second.end()) continue;
            int v = j->second;
            it->second.erase(j);
            it->second[name] = v;
        }
        adminLog("EDIT_SUBJECT", old + "=>" + name);
    }
    saveAll();
    done("已保存，当前科目：" + joinStr(SUBJECTS, "、"));
}

// 扫描无效数据。apply=false 只列问题，apply=true 时同时修正
static vector<string> scanInvalid(bool apply) {
    vector<string> r;
    for (map<string, map<string, int> >::iterator it = scores.begin(); it != scores.end(); ) {
        if (!students.count(it->first)) {
            r.push_back("成绩：学号 " + it->first + " 不存在，删除其全部成绩");
            if (apply) { scores.erase(it++); continue; }
        } else {
            for (map<string, int>::iterator j = it->second.begin(); j != it->second.end(); ) {
                if (j->second < 0 || j->second > 100) {
                    r.push_back("成绩：" + it->first + " " + j->first + " = " + to_string(j->second) + " 超出 0~100，删除");
                    if (apply) { it->second.erase(j++); continue; }
                }
                ++j;
            }
        }
        ++it;
    }
    for (map<string, ClassInfo>::iterator it = classes.begin(); it != classes.end(); ++it)
        if (!it->second.teacherId.empty() && !teachers.count(it->second.teacherId)) {
            r.push_back("班级：" + it->first + " 的班主任 " + it->second.teacherId + " 不存在，改为未分配");
            if (apply) it->second.teacherId.clear();
        }
    for (map<string, Teacher>::iterator it = teachers.begin(); it != teachers.end(); ++it) {
        vector<string> keep;
        for (size_t i = 0; i < it->second.classIds.size(); ++i) {
            const string& cid = it->second.classIds[i];
            if (classes.count(cid) && classes[cid].teacherId == it->first &&
                find(keep.begin(), keep.end(), cid) == keep.end()) { keep.push_back(cid); continue; }
            r.push_back("教师：" + it->first + " 名下的班级 " + cid + " 不存在、重复或已归他人，移除");
        }
        if (apply) it->second.classIds = keep;
    }
    for (map<string, ClassInfo>::iterator it = classes.begin(); it != classes.end(); ++it) {
        map<string, Teacher>::iterator t = teachers.find(it->second.teacherId);
        if (t == teachers.end()) continue;
        vector<string>& v = t->second.classIds;
        if (find(v.begin(), v.end(), it->first) == v.end()) {
            r.push_back("教师：" + t->first + " 名下缺少班级 " + it->first + "，补上");
            if (apply) v.push_back(it->first);
        }
    }
    vector<string> keepRec;
    for (size_t i = 0; i < loginRecords.size(); ++i) {
        Row p = split(loginRecords[i], '|');
        if (p.size() == 3 && idTaken(p[1])) keepRec.push_back(loginRecords[i]);
    }
    if (keepRec.size() != loginRecords.size()) {
        r.push_back("登录记录：" + num(loginRecords.size() - keepRec.size()) + " 条格式错误或账号已不存在，删除");
        if (apply) loginRecords.swap(keepRec);
    }
    return r;
}

static void cleanInvalid() {
    cout << "\n--- 清理无效数据 ---\n";
    for (map<string, Student>::iterator it = students.begin(); it != students.end(); ++it)
        if (!classes.count(it->second.classId))         // 学生该去哪个班只能由人决定
            cout << "  [需手动处理] 学生 " << it->first << " 的班级 " << it->second.classId << " 不存在，请修改其班级\n";
    vector<string> r = scanInvalid(false);
    if (r.empty()) { cout << "  没有可自动清理的无效数据\n"; pause(); return; }
    for (size_t i = 0; i < r.size() && i < 30; ++i) cout << "  - " << r[i] << "\n";
    if (r.size() > 30) cout << "  ...（其余 " << r.size() - 30 << " 项略）\n";
    if (!ui::confirm("  共 " + num(r.size()) + " 项，确认处理？")) return;
    if (!autoBackup("清理数据前自动备份")) return;
    scanInvalid(true);
    saveAll();
    adminLog("CLEAN_DATA", "处理 " + num(r.size()) + " 项");
    done("已处理 " + num(r.size()) + " 项");
}

static void dataMenu() {
    while (requirePerm(PERM_DATA_MANAGE)) {
        cout << "\n====== 数据维护 ======\n"
             << "  1.修改学生信息   2.修改教师信息   3.成绩维护\n"
             << "  4.班级维护       5.科目维护       6.清理无效数据\n"
             << "  0.返回（新增、删除学生和教师请到“账号管理”）\n";
        switch (ui::askInt(0, 6, "请选择：")) {
        case 1: editStudentInfo(); break;
        case 2: editTeacherInfo(); break;
        case 3: scoreMenu(); break;
        case 4: classMenu(); break;
        case 5: subjectMenu(); break;
        case 6: cleanInvalid(); break;
        default: return;
        }
    }
}

// ===================== （四）3 操作日志 =====================
static const char* LOG_FILE = "operation_log.txt";

// 每行：时间|账号|角色|操作|详情。详情里可能还有 |，所以只切前四个
static bool parseLog(const string& line, Row& r) {
    r.clear();
    size_t pos = 0;
    for (int i = 0; i < 4; ++i) {
        size_t q = line.find('|', pos);
        if (q == string::npos) return false;
        r.push_back(line.substr(pos, q - pos));
        pos = q + 1;
    }
    r.push_back(trim(line.substr(pos)));
    return true;
}

static vector<Row> searchLogs(string& cond) {
    string day  = ui::askField("  日期（如 2026-12 或 2026-12-17，回车不限）：");
    string uid  = ui::askField("  账号（回车不限）：");
    int role    = ui::askInt(0, 3, "  身份（0.不限  1.学生  2.教师  3.管理员）：");
    string key  = ui::askField("  操作或详情关键字（如 LOGIN，回车不限）：");
    static const char* ROLES[] = {"", "student", "teacher", "admin"};
    cond = "日期[" + day + "] 账号[" + uid + "] 身份[" + ROLES[role] + "] 关键字[" + key + "]";
    vector<Row> out;
    ifstream f(LOG_FILE);
    string line; Row r;
    while (getline(f, line)) {
        if (!parseLog(line, r)) continue;
        if (r[0].compare(0, day.size(), day) != 0) continue;
        if (!uid.empty() && r[1] != uid) continue;
        if (role && r[2] != ROLES[role]) continue;
        if ((r[3] + " " + r[4]).find(key) == string::npos) continue;
        out.push_back(r);
    }
    return out;
}

static void viewLogs() {
    cout << "\n--- 日志检索 ---\n";
    string cond;
    vector<Row> rows = searchLogs(cond);
    reverse(rows.begin(), rows.end());                  // 最新的在前
    for (size_t i = 0; i < rows.size(); ++i) rows[i][2] = roleName(rows[i][2]);
    ui::table(Row{"时间", "账号", "身份", "操作", "详情"}, vector<int>{21, 12, 8, 20, 10}, rows);
    adminLog("QUERY_LOG", cond + " 命中 " + num(rows.size()) + " 条");
    pause();
}

static void exportLogs() {
    cout << "\n--- 日志导出 ---\n";
    string cond;
    vector<Row> rows = searchLogs(cond);
    if (rows.empty()) { fail("没有符合条件的日志"); return; }
    string path = "exports/oplog_" + stamp() + ".txt";
    if (!makeDir("exports")) { fail("无法创建 exports 目录"); return; }
    ofstream f(path.c_str(), ios::binary);
    f << "# 操作日志  导出时间：" << nowStr() << "  导出人：" << sessionUid() << "\n# 条件：" << cond
      << "\n# 时间|账号|身份|操作|详情\n";
    for (size_t i = 0; i < rows.size(); ++i) f << joinStr(rows[i], "|") << "\n";
    f.close();
    if (!f) { fail("写入失败：" + path); return; }
    adminLog("EXPORT_LOG", path + " " + num(rows.size()) + " 条");
    done("已导出 " + num(rows.size()) + " 条到 " + path);
}

static void clearLogs() {
    cout << "\n--- 清空日志 ---\n";
    cout << "  清空前会自动归档到 backup 目录。请输入你的登录密码确认（直接回车取消）：";
    string pwd = readLine();
    if (pwd.empty()) return;
    if (!verifyPwd(pwd, adminPwd[sessionUid()])) {
        adminLog("CLEAR_LOG_FAIL", "密码错误");
        fail("密码错误，日志未清空"); return;
    }
    if (!ui::confirm("  确认清空全部操作日志？")) return;
    string name, err;
    if (!backupData("清空日志前归档", name, err)) { fail("归档失败，日志未清空：" + err); return; }
    { ofstream f(LOG_FILE, ios::trunc); if (!f) { fail("无法写入日志文件"); return; } }
    adminLog("CLEAR_LOG", "原日志归档于 backup/" + name);   // 清空动作本身留痕
    done("日志已清空，原日志保存在 backup/" + name + "/" + LOG_FILE);
}

static void logMenu() {
    while (requirePerm(PERM_LOG_MANAGE)) {
        cout << "\n====== 操作日志 ======\n  1.检索   2.导出TXT   3.清空   0.返回\n";
        switch (ui::askInt(0, 3, "请选择：")) {
        case 1: viewLogs(); break;
        case 2: exportLogs(); break;
        case 3: clearLogs(); break;
        default: return;
        }
    }
}

// ===================== （五）1 备份与恢复 =====================
static void doBackup() {
    string name, err;
    saveAll();
    if (!backupData("手动备份", name, err)) { adminLog("BACKUP_FAIL", err); fail("备份失败：" + err); return; }
    adminLog("BACKUP", name);
    done("已备份到 backup/" + name);
}

// 返回 false 表示恢复后的数据里当前管理员已不存在，需要重新登录
static bool doRestore() {
    cout << "\n--- 从备份恢复 ---\n";
    vector<string> v = listBackups();
    if (v.empty()) { fail("还没有任何备份"); return true; }
    if (v.size() > 20) { cout << "  只显示最近 20 个备份\n"; v.resize(20); }
    for (size_t i = 0; i < v.size(); ++i) {
        string info;
        bool ok = checkBackup(v[i], info);
        cout << "  " << ui::pad(to_string(i + 1) + ".", 4) << ui::pad(v[i], 20)
             << (ok ? "[完好] " : "[不可用] ") << info << "\n";
    }
    int k = ui::askInt(0, (int)v.size(), "  选择要恢复的备份（0 取消）：");
    if (k == 0) return true;
    if (!ui::confirm("  当前的账号、密码、成绩等数据会被 " + v[k - 1] + " 的内容替换，确认？")) return true;
    string safety, err;
    if (!restoreData(v[k - 1], safety, err)) {
        adminLog("RESTORE_FAIL", v[k - 1] + " " + err);
        fail(err); return true;
    }
    adminLog("RESTORE", v[k - 1] + "，恢复前数据在 " + safety);
    cout << "  恢复前的数据已另存到 backup/" << safety << "\n";
    done("已恢复到 " + v[k - 1]);
    string uid = sessionUid();
    if (!adminPwd.count(uid) || !adminActive[uid]) return false;
    setSession(uid, "admin", adminPwd[uid]);            // 密码的盐可能随恢复改变
    return true;
}

static bool backupMenu() {
    while (requirePerm(PERM_BACKUP)) {
        cout << "\n====== 备份与恢复 ======\n  1.一键备份   2.从备份恢复   0.返回\n";
        int c = ui::askInt(0, 2, "请选择：");
        if (c == 0) return true;
        if (c == 1) doBackup();
        else if (!doRestore()) return false;
    }
    return true;
}

// ===================== （三）2 权限说明 / 修改密码 =====================
static void showPerms() {
    cout << "\n--- 权限体系（固化在程序中，不可修改）---";
    vector<Row> rows;
    for (int i = 0; i < PERM_COUNT; ++i) {
        Perm p = (Perm)i;
        rows.push_back(Row{permName(p), hasPerm("student", p) ? "√" : "-",
                           hasPerm("teacher", p) ? "√" : "-", hasPerm("admin", p) ? "√" : "-"});
    }
    ui::table(Row{"权限", "学生", "教师", "管理员"}, vector<int>{24, 8, 8, 8}, rows);
    int n = 0;
    ifstream f(LOG_FILE);
    string line; Row r;
    while (getline(f, line))
        if (parseLog(line, r) && r[3].find("DENY") != string::npos) ++n;
    cout << "  日志中已拦截的越权操作：" << n << " 次（可在日志检索里用关键字 DENY 查看）\n";
    pause();
}

static void changeAdminPwd() {
    string uid = sessionUid();
    cout << "\n--- 修改密码 ---\n  原密码：";
    string old = readLine();
    if (!verifyPwd(old, adminPwd[uid])) { adminLog("CHG_PWD_FAIL", "原密码错误"); fail("原密码错误"); return; }
    cout << "  新密码："; string a = readLine();
    cout << "  确认新密码："; string b = readLine();
    if (a != b) { fail("两次输入不一致"); return; }
    if (a == old) { fail("新密码不能与原密码相同"); return; }
    if (!isStrongPwd(a)) { fail("密码至少 6 位，且同时包含字母和数字"); return; }
    adminPwd[uid] = makePwdHash(a);
    saveAll();
    setSession(uid, "admin", adminPwd[uid]);
    adminLog("CHG_PWD");
    done("密码已修改，下次登录请使用新密码");
}

// ===================== 主菜单 =====================
void adminMenu(const string& uid) {
    if (uid != sessionUid() || !requirePerm(PERM_ACCOUNT_MANAGE)) return;
    while (true) {
        cout << "\n========== 管理员端 | " << uid << " ==========\n"
             << "  1.账号管理     2.数据维护     3.操作日志\n"
             << "  4.备份与恢复   5.权限说明     6.修改密码\n"
             << "  0.退出登录\n";
        switch (ui::askInt(0, 6, "请选择：")) {
        case 1: accountMenu(); break;
        case 2: dataMenu(); break;
        case 3: logMenu(); break;
        case 4: if (!backupMenu()) { cout << "  当前账号在恢复后的数据中不可用，请重新登录\n"; return; } break;
        case 5: showPerms(); break;
        case 6: changeAdminPwd(); break;
        default: return;
        }
    }
}
