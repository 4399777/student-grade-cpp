// src/student.cpp —— 学生端功能实现
// 负责：个人信息 / 成绩查询 / 统计排名 / 修改密码 / 登录记录 / 导出报表
// 学生端为只读权限：唯一允许的写操作是修改本人密码
//
// 与公共层的边界：
//   总分 / 平均分 / 绩点 / 班级排名 / 单科名次 一律取 rank.h，
//   本文件不再自己算，口径只允许有一个来源。
#include "student.h"
#include "common.h"    // students / scores / SUBJECTS / PASS_LINE / RankItem
#include "store.h"     // saveAll()
#include "util.h"      // trim / readLine / hashPwd / stamp / split / nowStr / logOp
#include "rank.h"      // buildClassRank / scoreToGpa（公共层：排名与绩点）
#include <iostream>
#include <iomanip>
#include <fstream>
#include <vector>
#include <map>
#include <cstdlib>
using namespace std;

// ==================== 小工具 ====================

// 找学生：找不到返回 nullptr。用 find 而不是 students[sid]，
// 后者找不到时会悄悄插入一条空记录。
static const Student* findStudent(const string& sid) {
    map<string, Student>::const_iterator it = students.find(sid);
    return it == students.end() ? nullptr : &it->second;
}

static bool fileExists(const string& path) {
    ifstream f(path.c_str()); // 打开文件流，构造函数里尝试打开文件
    return f.good(); // 流无错误标志时返回 true
}

// 教师端导出到 exports/，学生端保持一致；目录不存在就建
static void ensureExportDir() {
#ifdef _WIN32
    // Windows：cmd 命令，不存在才创建，丢弃标准输出、错误输出，不打印提示
    system("if not exist exports mkdir exports > nul 2>nul");
#else
    // Linux / macOS：mkdir -p 不存在就创建，存在就忽略
    system("mkdir -p exports");
#endif
}

// ==================== 成绩单（实验一）====================
// 总分、平均分、绩点在这里算一次，成绩查询和导出报表
// 成员全是值类型（string / map）

class ScoreSheet {
public:
    explicit ScoreSheet(const string& sid);   // 构造：装载成绩并统计
    ScoreSheet(const ScoreSheet& o);          // 拷贝构造：逐项复制（值语义天然安全）
    ~ScoreSheet();                            // 析构：只做计数，无堆资源要释放

    bool   found() const { return found_; }
    int    total() const { return total_; }
    double avg()   const { return cnt_ ? (double)total_ / cnt_ : 0.0; }
    double gpa()   const { return cnt_ ? gpaSum_ / cnt_ : 0.0; }
    const string& sid()  const { return sid_; }

    // 按下标取单科成绩（下标对应 SUBJECTS），缺考返回 -1
    int operator[](size_t i) const;

    friend ostream& operator<<(ostream& os, const ScoreSheet& s) {
        s.print(os);
        return os;
    }

private:
    void print(ostream& os) const;

    string sid_, name_;
    map<string, int> sc_;
    int total_, cnt_;
    double gpaSum_;
    bool found_;
    static int alive_;                        // 存活对象数（构造与析构配对用）
};

int ScoreSheet::alive_ = 0;                   // 静态成员必须在类外定义一次

ScoreSheet::ScoreSheet(const string& sid)
    : sid_(sid), total_(0), cnt_(0), gpaSum_(0.0), found_(false) {
    map<string, Student>::const_iterator st = students.find(sid);
    if (st != students.end()) { found_ = true; name_ = st->second.name; }

    map<string, map<string, int> >::const_iterator it = scores.find(sid);
    if (it != scores.end()) sc_ = it->second;

    for (size_t i = 0; i < SUBJECTS.size(); ++i) {
        map<string, int>::const_iterator s = sc_.find(SUBJECTS[i]);
        if (s == sc_.end()) continue;          // 缺考不计入总分与平均分
        total_  += s->second;
        gpaSum_ += scoreToGpa(s->second);      // 绩点公式来自公共层，不在这里重写
        ++cnt_;
    }
    ++alive_;
#ifdef SHOW_LIFECYCLE
    cout << "[对象构造] ScoreSheet(" << sid_ << ")  当前存活 " << alive_ << " 个\n";
#endif
}

ScoreSheet::ScoreSheet(const ScoreSheet& o)
    : sid_(o.sid_), name_(o.name_), sc_(o.sc_), total_(o.total_),
      cnt_(o.cnt_), gpaSum_(o.gpaSum_), found_(o.found_) {
    ++alive_;
#ifdef SHOW_LIFECYCLE
    cout << "[对象拷贝构造] ScoreSheet(" << sid_ << ")  当前存活 " << alive_ << " 个\n";
#endif
}

ScoreSheet::~ScoreSheet() {
    --alive_;
#ifdef SHOW_LIFECYCLE
    cout << "[对象析构] ScoreSheet(" << sid_ << ")  当前存活 " << alive_ << " 个\n";
#endif
}

int ScoreSheet::operator[](size_t i) const {
    if (i >= SUBJECTS.size()) return -1;
    map<string, int>::const_iterator it = sc_.find(SUBJECTS[i]);
    return it == sc_.end() ? -1 : it->second;
}

static void printSubjectRow(ostream& os, const ScoreSheet& s, size_t i) {
    int v = s[i];
    if (v < 0) { os << SUBJECTS[i] << "\t缺考\t-\t-\n"; return; }
    os << SUBJECTS[i] << "\t" << v << "\t"
       << fixed << setprecision(1) << scoreToGpa(v) << "\t"
       << (v >= PASS_LINE ? "及格" : "不及格") << "\n";
}

void ScoreSheet::print(ostream& os) const {
    os << "---- " << name_ << " 的成绩单 ----\n"
       << "科目\t成绩\t绩点\t状态\n";
    for (size_t i = 0; i < SUBJECTS.size(); ++i) printSubjectRow(os, *this, i);
    os << "----------------------------------\n"
       << "总分：" << total_
       << "  平均分：" << fixed << setprecision(1) << avg()
       << "  学期绩点（GPA）：" << setprecision(2) << gpa() << "\n";
}

// ==================== 序号（实验二：前置 ++ 与后置 ++）====================
// 前置 ++ 先自增、返回自身引用；后置 ++ 先返回旧值、再自增。
// 两种形式都有真实调用点：登录记录编号（前置）、导出文件名避重（后置）。

class Seq {
public:
    explicit Seq(int start = 1) : n_(start) {}
    Seq& operator++()    { ++n_; return *this; }    // 前置
    int  operator++(int) { return n_++; }           // 后置：返回旧值，不是引用
    int  value() const   { return n_; }
    friend ostream& operator<<(ostream& os, const Seq& s) { return os << s.n_; }
private:
    int n_;
};

// ==================== 密码（实验二：>> 读入 / << 脱敏 / == 比哈希）====================

class Password {
public:
    Password() : len_(0) {}
    explicit Password(const string& raw) : hash_(hashPwd(raw)), len_(raw.size()) {}

    bool empty() const { return len_ == 0; }
    size_t length() const { return len_; }
    const string& hash() const { return hash_; }

    bool operator==(const Password& o) const {
        return !hash_.empty() && hash_ == o.hash_;
    }

    friend istream& operator>>(istream& is, Password& p) {   
        string s;
        getline(is, s);
        p = Password(s);
        return is;
    }
    friend ostream& operator<<(ostream& os, const Password& p) {
        return os << string(p.len_, '*');                    
    }

private:
    string hash_;
    size_t len_;
};

// ==================== 报表（实验三：抽象类 / 虚函数 / 虚析构）====================

class Report {
public:
    explicit Report(const ScoreSheet& s) : sheet_(s) {}   // 值拷贝，走 ScoreSheet 的拷贝构造
    virtual ~Report() {}                                  // 虚析构：delete 基类指针也能回收派生类

    // 模板方法（非虚）：表头 → body() → 落盘，流程固定，正文交给派生类
    bool save(const string& path) const;

protected:
    virtual string title() const = 0;                     // 报表名称，纯虚
    virtual void body(ostream& os) const = 0;             // 正文，纯虚
    ScoreSheet sheet_;
};

class AllReport : public Report {                         // 全部科目
public:
    AllReport(const ScoreSheet& s, int rank, int classSize)
        : Report(s), rank_(rank), classSize_(classSize) {}
protected:
    string title() const override { return "个人成绩报表（全部科目）"; }
    void body(ostream& os) const override;
private:
    int rank_, classSize_;
};

class SubjectReport : public Report {                     // 单科（需求：支持筛选单科导出）
public:
    SubjectReport(const ScoreSheet& s, int k) : Report(s), k_(k) {}
protected:
    string title() const override { return "个人成绩报表（单科）"; }
    void body(ostream& os) const override;
private:
    int k_;                                               // SUBJECTS 下标
};

bool Report::save(const string& path) const {
    map<string, Student>::const_iterator it = students.find(sheet_.sid());
    if (it == students.end()) return false;              
    ofstream f(path.c_str());
    if (!f) return false;

    const Student& st = it->second;
    f << "========== " << title() << " ==========\n"
      << "导出时间：" << nowStr() << "\n"
      << "学号：" << st.id << "  姓名：" << st.name << "  性别：" << st.gender << "\n"
      << "年级：" << st.grade << "  联系电话：" << st.phone << "\n";
    map<string, ClassInfo>::const_iterator c = classes.find(st.classId);
    f << "班级：" << (c != classes.end() ? c->second.name : st.classId) << "\n"
      << "----------------------------------\n";
    body(f);
    f.close();
    return true;
}

void AllReport::body(ostream& os) const {
    os << "科目\t成绩\t绩点\t状态\n";
    for (size_t i = 0; i < SUBJECTS.size(); ++i) printSubjectRow(os, sheet_, i);
    os << "----------------------------------\n"
       << "总分：" << sheet_.total()
       << "  平均分：" << fixed << setprecision(1) << sheet_.avg()
       << "  绩点（GPA）：" << setprecision(2) << sheet_.gpa() << "\n"
       << "班级名次：第 " << rank_ << " 名 / 共 " << classSize_ << " 人\n";
}

void SubjectReport::body(ostream& os) const {
    os << "科目\t成绩\t绩点\t状态\n";
    printSubjectRow(os, sheet_, (size_t)k_);
}

static string uniquePath(const string& base) {
    string path = base + ".txt";
    if (!fileExists(path)) return path;
    Seq no(2);
    do { path = base + "_" + to_string(no++) + ".txt"; } while (fileExists(path));
    return path;
}

// ==================== 1. 个人信息（引用参数重载）====================

// 重载1：接收 Student 的常量引用，不复制整个对象
static void showInfo(const Student& s) {
    cout << "\n学号：" << s.id << "  姓名：" << s.name
         << "  性别：" << s.gender << "\n"
         << "年级：" << s.grade << "  联系电话：" << s.phone << "\n";
    // 查找key为 s.classId 的班级信息，若找不到就显示原始 classId
    map<string, ClassInfo>::const_iterator c = classes.find(s.classId);
    // 判断迭代器 c 没有走到容器末尾则表示找到了
    if (c != classes.end())
        cout << "班级：" << c->second.name << "（" << c->first << "）\n";
    else
        cout << "班级：" << s.classId << "\n";
    if (!s.active) cout << "（提示：该账号已被禁用）\n";
}

// 重载2：形参是 const string&，类型不同即构成重载，编译器按实参自动选
static void showInfo(const string& sid) {
    const Student* s = findStudent(sid);
    if (!s) { cout << "未找到学号为 " << sid << " 的学生\n"; return; }
    showInfo(*s);                    // 转调对象版本，复用输出逻辑
    logOp(sid, "student", "QUERY_INFO", "查看个人信息");
}

// ==================== 2. 成绩查询 ====================

static void showScore(const string& sid) {
    ScoreSheet sheet(sid);
    if (!sheet.found()) { cout << "学生不存在\n"; return; }
    cout << "\n" << sheet;           // operator<< 输出整张成绩单
    logOp(sid, "student", "QUERY_SCORE", "查询个人成绩");
}

// ==================== 3. 统计排名 ====================

// 排名、名次、单科名次全部由 buildClassRank 给出。
static void showRank(const string& sid) {
    const Student* me = findStudent(sid);
    if (!me) { cout << "学生不存在\n"; return; }

    vector<RankItem> rows = buildClassRank(me->classId);
    if (rows.empty()) { cout << "本班暂无在册学生\n"; return; }

    cout << "\n---- 班级排名（按总分降序）----\n"
         << "名次\t学号\t姓名\t总分\t平均分\n";
    size_t meIdx = rows.size();
    for (size_t i = 0; i < rows.size(); ++i) {
        cout << rows[i].rankTotal << "\t" << rows[i].id << "\t" << rows[i].name << "\t"
             << rows[i].total << "\t" << fixed << setprecision(1) << rows[i].avg;
        if (rows[i].id == sid) { meIdx = i; cout << "\t<-- 我"; }
        cout << "\n";
    }
    if (meIdx == rows.size()) {      // 本人不在班里（班级被改过的情况）
        cout << "（你已不在该班级名单中）\n";
        return;
    }
    cout << "我的班级名次：第 " << rows[meIdx].rankTotal << " 名 / 共 " << rows.size() << " 人\n";

    cout << "\n---- 我的单科排名 ----\n";
    for (size_t k = 0; k < SUBJECTS.size(); ++k) {
        int r = rows[meIdx].rankSub[SUBJECTS[k]];          // 0 表示无成绩
        if (r == 0) { cout << SUBJECTS[k] << "：缺考\n"; continue; }
        int n = 0;                                          // 该科实际有成绩的人数
        for (size_t i = 0; i < rows.size(); ++i)
            if (rows[i].sc.find(SUBJECTS[k]) != rows[i].sc.end()) ++n;
        cout << SUBJECTS[k] << "：第 " << r << " 名 / 共 " << n << " 人（成绩 "
             << rows[meIdx].sc[SUBJECTS[k]] << "）\n";
    }
    logOp(sid, "student", "QUERY_RANK", "查询班级排名");
}

// ==================== 4. 修改密码 ====================

static void changePwd(const string& sid) {
    map<string, Student>::iterator it = students.find(sid);   // 用 find，[] 会插入空记录
    if (it == students.end()) { cout << "学生不存在\n"; return; }

    cout << "\n请输入原密码：";
    Password oldPwd;
    cin >> oldPwd;
    if (oldPwd.hash() != it->second.pwdHash) {
        cout << "原密码错误，修改失败\n";
        logOp(sid, "student", "CHGPWD_FAIL", "原密码错误");
        return;
    }

    cout << "请输入新密码：";
    Password p1;
    cin >> p1;
    cout << "请再次输入新密码：";
    Password p2;
    cin >> p2;

    if (p1.empty()) {
        cout << "密码不能为空\n";
        logOp(sid, "student", "CHGPWD_FAIL", "新密码为空");
        return;
    }

    if (p1.length() < 6) {
        cout << "密码长度不能少于 6 位\n";
        logOp(sid, "student", "CHGPWD_FAIL", "密码长度不足");
        return;
    }

    if (!(p1 == p2)) {
        cout << "两次输入不一致，修改失败\n";
        logOp(sid, "student", "CHGPWD_FAIL", "两次密码不一致");
        return;
    }
    if (p1 == oldPwd) {                                   // 比哈希，不碰明文
        cout << "新密码不能与原密码相同，请重新设置\n";
        logOp(sid, "student", "CHGPWD_FAIL", "新密码与原密码相同");
        return;
    }

    it->second.pwdHash = p1.hash();
    saveAll();                                            // 落盘，否则重启丢失
    cout << "密码修改成功，新密码为 " << p1 << "（" << p1.length() << " 位）\n";
    logOp(sid, "student", "CHGPWD", "修改个人密码成功");
}

// ==================== 5. 登录记录 ====================

static void showLoginLog(const string& sid) {
    cout << "\n---- 我的登录记录 ----\n";
    Seq no(0);                                   // 前置 ++ 作序号
    for (size_t i = 0; i < loginRecords.size(); ++i) {
        vector<string> p = split(loginRecords[i], '|');   // 时间|账号|角色
        if (p.size() < 3 || p[1] != sid) continue;
        cout << ++no << ". " << p[0] << "\n";
    }
    if (no.value() == 0) cout << "暂无登录记录\n";
    logOp(sid, "student", "QUERY_LOGINLOG", "查看登录记录");
}

// ==================== 6. 导出报表 ====================

static void exportReport(const string& sid) {
    const Student* me = findStudent(sid);
    if (!me) { cout << "学生不存在\n"; return; }

    ScoreSheet sheet(sid);

    cout << "\n导出范围：1.全部科目  2.单科\n请选择：";
    // readLine()：读取一行输入（读到换行为止）；
    // trim(...)：去掉这行字符串首尾的空白（空格、制表符等）
    string c = trim(readLine());

    int subject = -1;
    if (c == "2") {
        cout << "可选科目：";
        for (size_t i = 0; i < SUBJECTS.size(); ++i)
            cout << (i + 1) << "." << SUBJECTS[i] << "  ";
        cout << "\n请选择：";
        int idx = atoi(trim(readLine()).c_str());
        if (idx < 1 || idx > (int)SUBJECTS.size()) { cout << "无效科目\n"; return; }
        subject = idx - 1;
        if (sheet[(size_t)subject] < 0) { cout << "该科缺考，没有可导出的成绩\n"; return; }
    } else if (c != "1") {
        cout << "无效选项\n";
        return;
    }

    // 名次同样取公共层，导出时算一次
    vector<RankItem> rows = buildClassRank(me->classId);
    int myRank = 0;
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].id == sid) myRank = rows[i].rankTotal;

    // 基类指针指向派生类对象，save() 里调虚函数 body() 决定正文内容
    Report* r = (subject < 0)
        ? static_cast<Report*>(new AllReport(sheet, myRank, (int)rows.size()))
        : static_cast<Report*>(new SubjectReport(sheet, subject));

    ensureExportDir();
    string path = uniquePath("exports/report_" + sid + "_" + stamp());
    bool ok = r->save(path);
    delete r;                                     // 虚析构：派生类部分也会被回收

    if (!ok) { cout << "文件创建失败，导出中止\n"; return; }
    cout << "导出成功：" << path << "\n";
    logOp(sid, "student", "EXPORT", path);
}

// ==================== 菜单主循环（唯一对外接口）====================

void studentMenu(const string& sid) {
    while (true) {
        cout << "\n========== 学生端（学号 " << sid << "）==========\n"
             << "1.个人信息   2.成绩查询   3.统计排名\n"
             << "4.修改密码   5.登录记录   6.导出报表\n"
             << "0.退出登录\n"
             << "请选择：";
        string c = trim(readLine());
        if      (c == "0") { cout << "已退出登录\n"; break; }
        else if (c == "1") showInfo(sid);
        else if (c == "2") showScore(sid);
        else if (c == "3") showRank(sid);
        else if (c == "4") changePwd(sid);
        else if (c == "5") showLoginLog(sid);
        else if (c == "6") exportReport(sid);
        else               cout << "无效选项，请重新输入\n";
    }
}
