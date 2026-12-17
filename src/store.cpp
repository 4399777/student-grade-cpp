// src/store.cpp —— 数据文件读写、初始化、备份与恢复
#include "common.h"
#include "store.h"
#include "util.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>
#include <cstdlib>
#include <cstdio>
using namespace std;

static const vector<string> DEFAULT_SUBJECTS = {"语文","数学","英语","物理","化学"};
vector<string> SUBJECTS = DEFAULT_SUBJECTS;
extern const int PASS_LINE = 60;

map<string, Student>   students;
map<string, Teacher>   teachers;
map<string, ClassInfo> classes;
map<string, string>    adminPwd;
map<string, int>       adminActive;
map<string, map<string,int> > scores;
vector<string>         loginRecords;

// ===================== 读写 =====================
// 先写 .tmp 再替换正式文件：写到一半断电或磁盘满，原来的数据还在
static bool writeFile(const string& path, const string& content) {
    string tmp = path + ".tmp";
    {
        ofstream f(tmp.c_str(), ios::binary);
        f << content;
        f.close();
        if (!f) { remove(tmp.c_str()); return false; }
    }
    remove(path.c_str());                      // Windows 的 rename 不能覆盖已有文件
    return rename(tmp.c_str(), path.c_str()) == 0;
}

static bool readFile(const string& path, string& out) {
    ifstream f(path.c_str(), ios::binary);
    if (!f) return false;
    ostringstream os; os << f.rdbuf();
    out = os.str();
    return true;
}

// 正式文件不在而 .tmp 还在，说明上次恰好在替换时中断，取回 .tmp
static void recoverTmp(const string& path) {
    ifstream f(path.c_str());
    if (f) return;
    rename((path + ".tmp").c_str(), path.c_str());
}

static string joinIds(const vector<string>& v) {
    string r;
    for (size_t i = 0; i < v.size(); i++) { if (i) r += ","; r += v[i]; }
    return r;
}

void saveAll() {
    ostringstream fs, ft, fc, fa, fsc, fl, fj;
    for (map<string,Student>::iterator it = students.begin(); it != students.end(); ++it) {
        Student& s = it->second;
        fs << s.id << "|" << cleanField(s.name) << "|" << cleanField(s.gender) << "|" << cleanField(s.grade) << "|"
           << s.classId << "|" << cleanField(s.phone) << "|" << s.pwdHash << "|" << s.active << "\n";
    }
    for (map<string,Teacher>::iterator it = teachers.begin(); it != teachers.end(); ++it) {
        Teacher& t = it->second;
        ft << t.id << "|" << cleanField(t.name) << "|" << joinIds(t.classIds) << "|"
           << cleanField(t.phone) << "|" << t.pwdHash << "|" << t.active << "\n";
    }
    for (map<string,ClassInfo>::iterator it = classes.begin(); it != classes.end(); ++it) {
        ClassInfo& c = it->second;
        fc << c.id << "|" << cleanField(c.name) << "|" << c.teacherId << "|" << cleanField(c.grade) << "\n";
    }
    for (map<string,string>::iterator it = adminPwd.begin(); it != adminPwd.end(); ++it)
        fa << it->first << "|" << it->second << "|" << adminActive[it->first] << "\n";
    for (size_t i = 0; i < SUBJECTS.size(); i++) fj << SUBJECTS[i] << "\n";
    for (map<string, map<string,int> >::iterator it = scores.begin(); it != scores.end(); ++it) {
        fsc << it->first;
        for (size_t i = 0; i < SUBJECTS.size(); i++) {
            fsc << "|";
            map<string,int>::iterator j = it->second.find(SUBJECTS[i]);
            if (j != it->second.end()) fsc << j->second;
        }
        fsc << "\n";
    }
    for (size_t i = 0; i < loginRecords.size(); i++) fl << loginRecords[i] << "\n";

    bool ok = writeFile("students.txt", fs.str());
    ok = writeFile("teachers.txt", ft.str()) && ok;
    ok = writeFile("classes.txt", fc.str()) && ok;
    ok = writeFile("admins.txt", fa.str()) && ok;
    ok = writeFile("subjects.txt", fj.str()) && ok;
    ok = writeFile("scores.txt", fsc.str()) && ok;
    ok = writeFile("login_records.txt", fl.str()) && ok;
    if (!ok) {
        cout << "[警告] 数据保存失败，请检查磁盘空间，以及数据文件是否被其他程序占用\n";
        logOp("system", "system", "SAVE_FAIL", "数据文件写入失败");
    }
}

void loadAll() {
    students.clear(); teachers.clear(); classes.clear();
    adminPwd.clear(); adminActive.clear(); scores.clear(); loginRecords.clear();
    const char* files[] = {"students.txt", "teachers.txt", "classes.txt", "admins.txt",
                           "subjects.txt", "scores.txt", "login_records.txt"};
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) recoverTmp(files[i]);

    string line;
    SUBJECTS.clear();                          // 成绩按科目顺序存放，必须先读科目
    ifstream fj("subjects.txt");
    while (getline(fj, line)) {
        line = trim(line);
        if (!line.empty() && find(SUBJECTS.begin(), SUBJECTS.end(), line) == SUBJECTS.end())
            SUBJECTS.push_back(line);
    }
    if (SUBJECTS.empty()) SUBJECTS = DEFAULT_SUBJECTS;

    ifstream fs("students.txt");
    while (getline(fs, line)) {
        if (line.empty()) continue;
        vector<string> p = split(line, '|'); if (p.size() < 8) continue;
        Student s;
        s.id = p[0]; s.name = p[1]; s.gender = p[2]; s.grade = p[3];
        s.classId = p[4]; s.phone = p[5]; s.pwdHash = p[6];
        s.active = atoi(p[7].c_str());
        students[s.id] = s;
    }
    ifstream ft("teachers.txt");
    while (getline(ft, line)) {
        if (line.empty()) continue;
        vector<string> p = split(line, '|'); if (p.size() < 6) continue;
        Teacher t;
        t.id = p[0]; t.name = p[1];
        if (!p[2].empty()) t.classIds = split(p[2], ',');
        t.phone = p[3]; t.pwdHash = p[4]; t.active = atoi(p[5].c_str());
        teachers[t.id] = t;
    }
    ifstream fc("classes.txt");
    while (getline(fc, line)) {
        if (line.empty()) continue;
        vector<string> p = split(line, '|'); if (p.size() < 4) continue;
        ClassInfo c;
        c.id = p[0]; c.name = p[1]; c.teacherId = p[2]; c.grade = p[3];
        classes[c.id] = c;
    }
    ifstream fa("admins.txt");
    while (getline(fa, line)) {
        if (line.empty()) continue;
        vector<string> p = split(line, '|'); if (p.size() < 3) continue;
        adminPwd[p[0]] = p[1]; adminActive[p[0]] = atoi(p[2].c_str());
    }
    ifstream fsc("scores.txt");
    while (getline(fsc, line)) {
        if (line.empty()) continue;
        vector<string> p = split(line, '|'); if (p.size() < 2) continue;
        map<string,int> m;
        for (size_t i = 0; i < SUBJECTS.size() && i + 1 < p.size(); i++)
            { int v; if (ui::parseInt(trim(p[i+1]), v)) m[SUBJECTS[i]] = v; }   // 非数字按无成绩处理
        scores[p[0]] = m;
    }
    ifstream fl("login_records.txt");
    while (getline(fl, line)) if (!line.empty()) loginRecords.push_back(line);
}

void initDefault() {
    // 只有全新安装才写演示数据；管理员删光学生或教师后重启，不能把演示数据带回来
    if (!students.empty() || !teachers.empty() || !classes.empty() || !adminPwd.empty()) {
        if (adminPwd.empty()) {                // 管理员文件丢失时补回默认管理员，否则无人能管理
            adminPwd["admin"] = makePwdHash("admin123");
            adminActive["admin"] = 1;
            saveAll();
            cout << "[警告] 未找到管理员账号，已恢复默认管理员 admin，请尽快修改密码\n";
            logOp("system", "system", "INIT_ADMIN", "管理员数据缺失，恢复默认管理员");
        }
        return;
    }

    ClassInfo c1; c1.id = "CS2101"; c1.name = "计算机2101班"; c1.teacherId = "T001"; c1.grade = "2021";
    ClassInfo c2; c2.id = "CS2102"; c2.name = "计算机2102班"; c2.teacherId = "T002"; c2.grade = "2021";
    classes["CS2101"] = c1; classes["CS2102"] = c2;

    Teacher t1; t1.id = "T001"; t1.name = "李明"; t1.phone = "13800000001";
    t1.pwdHash = makePwdHash("123456"); t1.active = 1; t1.classIds.push_back("CS2101");
    Teacher t2; t2.id = "T002"; t2.name = "王芳"; t2.phone = "13800000002";
    t2.pwdHash = makePwdHash("123456"); t2.active = 1; t2.classIds.push_back("CS2102");
    teachers["T001"] = t1; teachers["T002"] = t2;

    adminPwd["admin"] = makePwdHash("admin123");
    adminActive["admin"] = 1;

    const char* names[]   = {"张伟","李娜","王磊","刘静","陈鹏","赵丽","孙浩","周琳","吴迪","郑爽","冯超","何雯"};
    const char* genders[] = {"男","女","男","女","男","女","男","女","男","女","男","女"};
    srand(2021);
    for (int i = 0; i < 12; i++) {
        Student s;
        char b[16]; sprintf(b, "%04d", i + 1);
        s.id = string("2021") + b;
        s.name = names[i]; s.gender = genders[i]; s.grade = "2021";
        s.classId = (i < 6) ? "CS2101" : "CS2102";
        s.phone = string("1380013") + b;
        s.pwdHash = makePwdHash("123456"); s.active = 1;
        students[s.id] = s;
        map<string,int> m;
        for (size_t k = 0; k < SUBJECTS.size(); k++) m[SUBJECTS[k]] = 50 + rand() % 49;
        scores[s.id] = m;
    }
    saveAll();
    logOp("system", "system", "INIT_DATA", "初始化演示数据");
}

// ===================== 备份与恢复 =====================
// 必需文件缺一个就不算有效备份；subjects.txt 是后加的，允许没有（按默认科目处理）
static const char* BACKUP_ROOT = "backup";
static const char* REQUIRED[] = {"students.txt", "teachers.txt", "classes.txt", "admins.txt", "scores.txt"};
static const char* OPTIONAL_FILES[] = {"subjects.txt", "login_records.txt"};
static const char* LOG_FILE = "operation_log.txt";      // 只归档，不参与恢复

bool backupData(const string& reason, string& name, string& err) {
    if (!makeDir(BACKUP_ROOT)) { err = "无法创建 backup 目录"; return false; }
    vector<string> old = listBackups();
    string base = stamp();
    name = base;
    for (int i = 2; find(old.begin(), old.end(), name) != old.end(); i++) name = base + "_" + to_string(i);
    string dir = string(BACKUP_ROOT) + "/" + name;
    if (!makeDir(dir)) { err = "无法创建目录 " + dir; return false; }

    vector<string> files(REQUIRED, REQUIRED + 5);
    files.push_back(OPTIONAL_FILES[0]); files.push_back(OPTIONAL_FILES[1]); files.push_back(LOG_FILE);
    string manifest = "#" + cleanField(reason) + "\n";
    for (size_t i = 0; i < files.size(); i++) {
        string data;
        if (!readFile(files[i], data)) {
            if (i < 5) { err = "读取 " + files[i] + " 失败"; return false; }
            continue;
        }
        if (!writeFile(dir + "/" + files[i], data)) { err = "写入 " + files[i] + " 失败"; return false; }
        manifest += files[i] + "|" + sha256Hex(data) + "\n";
    }
    // 清单最后写：中途失败的备份没有清单，不会被当成有效备份
    if (!writeFile(dir + "/manifest.txt", manifest)) { err = "写入备份清单失败"; return false; }
    return true;
}

vector<string> listBackups() {
    vector<string> v, all = listDir(BACKUP_ROOT);
    for (size_t i = 0; i < all.size(); i++)
        if (all[i][0] >= '0' && all[i][0] <= '9') v.push_back(all[i]);   // 只认时间戳命名的目录
    sort(v.rbegin(), v.rend());
    return v;
}

bool checkBackup(const string& name, string& info) {
    string dir = string(BACKUP_ROOT) + "/" + name + "/", text;
    if (!readFile(dir + "manifest.txt", text)) { info = "备份不完整（缺少清单）"; return false; }
    vector<string> lines = split(text, '\n');
    map<string, string> sums;
    for (size_t i = 0; i < lines.size(); i++) {
        string l = trim(lines[i]);
        if (l.empty()) continue;
        if (l[0] == '#') { info = l.substr(1); continue; }
        vector<string> p = split(l, '|');
        if (p.size() == 2) sums[p[0]] = p[1];
    }
    for (int i = 0; i < 5; i++)
        if (!sums.count(REQUIRED[i])) { info = string("备份不完整（缺少 ") + REQUIRED[i] + "）"; return false; }
    for (map<string, string>::iterator it = sums.begin(); it != sums.end(); ++it) {
        string data;
        if (!readFile(dir + it->first, data) || sha256Hex(data) != it->second) {
            info = it->first + " 已损坏或被改动"; return false;
        }
    }
    return true;
}

static bool copyBack(const string& name) {
    string dir = string(BACKUP_ROOT) + "/" + name + "/", data;
    for (int i = 0; i < 5; i++)
        if (!readFile(dir + REQUIRED[i], data) || !writeFile(REQUIRED[i], data)) return false;
    for (int i = 0; i < 2; i++) {
        if (!readFile(dir + OPTIONAL_FILES[i], data)) remove(OPTIONAL_FILES[i]);
        else if (!writeFile(OPTIONAL_FILES[i], data)) return false;
    }
    return true;
}

bool restoreData(const string& name, string& safety, string& err) {
    if (!checkBackup(name, err)) return false;
    err.clear();
    saveAll();
    if (!backupData("恢复前自动备份", safety, err)) { err = "恢复前备份失败，已取消：" + err; return false; }
    bool ok = copyBack(name);
    loadAll();
    bool hasAdmin = false;
    for (map<string, int>::iterator it = adminActive.begin(); it != adminActive.end(); ++it)
        if (it->second) hasAdmin = true;
    if (ok && hasAdmin) return true;
    err = ok ? "备份中没有可用的管理员账号，已恢复原数据" : "写入数据文件失败，已恢复原数据";
    if (!copyBack(safety)) err = "恢复失败，且自动回滚未完成，请手动从 backup/" + safety + " 取回数据";
    loadAll();
    return false;
}
