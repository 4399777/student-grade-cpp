// src/teacher.cpp —— 教师端模块
// 负责：（二）1 登录改密 / 2 学生信息查询编辑 / 3 成绩录入与修改
//       4 排名刷新 / 5 班级统计 / 6 数据导出
//       （四）1 批量导入导出（TXT）
#include "teacher.h"
#include "common.h"
#include "store.h"
#include "util.h"
#include "console.h"
#include "rank.h"
#include <iostream>
#include <iomanip>
#include <fstream>
#include <sstream>
#include <cstdlib>
#include <cstdio>
#include <cctype>
#include <vector>
#include <map>
#include <algorithm>
using namespace std;

// 函数模板：把支持 << 的值转成字符串，拼日志时用
template <typename T>
static string toText(const T& v) {
    ostringstream os;
    os << v;
    return os.str();
}

static const int PAGE_SIZE = 15;      // （五）3：超过 15 条分页
static const int EXCELLENT = 85;      // 优秀线
static const char* OUT_DIR = "exports";

// ===================== 输入辅助 =====================
static bool readLineOk(string& s) {
    if (!getline(cin, s)) return false;
    s = trim(s);
    return true;
}

static bool parseInt(const string& s, int& v) {
    if (s.empty()) return false;
    size_t i = 0; bool neg = false;
    if (s[0] == '-') { neg = true; i = 1; if (s.size() == 1) return false; }
    long r = 0;
    for (; i < s.size(); ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        r = r * 10 + (s[i] - '0');
        if (r > 1000000) return false;
    }
    v = neg ? -(int)r : (int)r;
    return true;
}

// 非法输入一律重试，绝不崩溃
static int askInt(int lo, int hi, const char* tip) {
    string line; int v;
    while (true) {
        cout << tip;
        if (!readLineOk(line)) exit(0);
        if (parseInt(line, v) && v >= lo && v <= hi) return v;
        cout << "  [输入无效] 请输入 " << lo << "~" << hi << " 之间的整数\n";
    }
}

static bool pwdStrong(const string& p) {
    if (p.size() < 6) return false;
    bool a = false, d = false;
    for (size_t i = 0; i < p.size(); ++i) {
        unsigned char c = (unsigned char)p[i];
        if (isalpha(c)) a = true;
        if (isdigit(c)) d = true;
    }
    return a && d;
}

// ===================== 中文对齐（按显示宽度，1 个汉字 = 2 列） =====================
static int dispWidth(const string& s) {
    int w = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x80) ++w;
        else if ((c >> 5) == 0x6) { w += 2; i += 1; }
        else if ((c >> 4) == 0xe) { w += 2; i += 2; }
        else if ((c >> 3) == 0x1e) { w += 2; i += 3; }
        else ++w;
    }
    return w;
}

static string padDisp(const string& s, int width) {
    string r = s;
    for (int w = dispWidth(s); w < width; ++w) r += ' ';
    return r;
}

static string numStr(double v, int prec) {
    ostringstream os;
    os << fixed << setprecision(prec) << v;
    return os.str();
}

// ===================== 教师 / 班级 / 学生 =====================
static Teacher* me(const string& tid) {
    map<string, Teacher>::iterator it = teachers.find(tid);
    return (it == teachers.end()) ? NULL : &it->second;
}

// 权限判断：把“当前教师”和对班级/学生的归属检查封装在一起。
// _t 是引用成员，必须在构造函数的初始化列表里绑定。
class AccessGuard {
public:
    explicit AccessGuard(const Teacher& t) : _t(t) { }

    bool ownsClass(const string& cid) const {
        for (size_t i = 0; i < _t.classIds.size(); ++i)
            if (_t.classIds[i] == cid) return true;
        return false;
    }

    bool ownsStudent(const string& sid) const {
        map<string, Student>::const_iterator it = students.find(sid);
        if (it == students.end()) return false;
        return ownsClass(it->second.classId);
    }

private:
    const Teacher& _t;
};

static string classNameOf(const string& cid) {
    map<string, ClassInfo>::iterator it = classes.find(cid);
    return (it == classes.end()) ? string("未知班级") : it->second.name;
}


static void showClasses(const Teacher& t) {
    cout << "  我的班级：\n";
    for (size_t i = 0; i < t.classIds.size(); ++i)
        cout << "    " << (i + 1) << ". " << t.classIds[i] << "  " << classNameOf(t.classIds[i]) << "\n";
}

static string pickClass(const Teacher& t) {
    if (t.classIds.empty()) {
        cout << "  [提示] 你名下没有分配班级，请联系管理员\n";
        return "";
    }
    if (t.classIds.size() == 1) {
        cout << "  当前班级：" << t.classIds[0] << "  " << classNameOf(t.classIds[0]) << "\n";
        return t.classIds[0];
    }
    showClasses(t);
    int idx = askInt(1, (int)t.classIds.size(), "  请选择班级编号：");
    return t.classIds[idx - 1];
}

static void printStudentTable(const vector<string>& ids) {
    if (ids.empty()) { cout << "  （该班级暂无学生）\n"; return; }
    int total = (int)ids.size();
    int pages = (total + PAGE_SIZE - 1) / PAGE_SIZE;
    for (int p = 0; p < pages; ++p) {
        cout << "\n  第 " << (p + 1) << "/" << pages << " 页，共 " << total << " 人\n";
        cout << "  " << padDisp("学号", 12) << padDisp("姓名", 12) << padDisp("性别", 8)
             << padDisp("班级", 12) << padDisp("电话", 16) << "状态\n";
        int s0 = p * PAGE_SIZE, e0 = min(s0 + PAGE_SIZE, total);
        for (int i = s0; i < e0; ++i) {
            Student& st = students[ids[i]];
            cout << "  " << padDisp(st.id, 12) << padDisp(st.name, 12) << padDisp(st.gender, 8)
                 << padDisp(st.classId, 12) << padDisp(st.phone, 16)
                 << (st.active ? "正常" : "已禁用") << "\n";
        }
        if (p + 1 < pages) {
            cout << "  回车看下一页，q 退出：";
            string c;
            if (!readLineOk(c) || c == "q") return;
        }
    }
    pause();
}

static void printRankTable(const vector<RankItem>& rowsIn, int mode, const string& sub) {
    vector<RankItem> rows = rowsIn;
    if (mode == 1) {
        // 单科排名：按该科分数降序重排，无成绩的排最后
        for (size_t i = 0; i + 1 < rows.size(); ++i)
            for (size_t j = 0; j + 1 < rows.size() - i; ++j) {
                int a = -1, b = -1;
                scoreOf(rows[j].id, sub, a);
                scoreOf(rows[j + 1].id, sub, b);
                bool sw = (a < b) || (a == b && rows[j].id > rows[j + 1].id);
                if (sw) { RankItem t = rows[j]; rows[j] = rows[j + 1]; rows[j + 1] = t; }
            }
    }
    cout << "\n  " << padDisp("名次", 8) << padDisp("学号", 12) << padDisp("姓名", 12);
    if (mode == 0) {
        for (size_t k = 0; k < SUBJECTS.size(); ++k) cout << padDisp(SUBJECTS[k], 8);
        cout << padDisp("总分", 8) << padDisp("平均分", 10) << "\n";
    } else {
        cout << padDisp("分数", 8) << padDisp("总分", 8) << "\n";
    }
    for (size_t i = 0; i < rows.size(); ++i) {
        int shownRank = rows[i].rankTotal;
        if (mode == 1) {
            map<string, int>::const_iterator rs = rows[i].rankSub.find(sub);
            shownRank = (rs == rows[i].rankSub.end()) ? 0 : rs->second;
        }
        cout << "  " << padDisp(numStr(shownRank, 0), 8)
             << padDisp(rows[i].id, 12) << padDisp(rows[i].name, 12);
        if (mode == 0) {
            for (size_t k = 0; k < SUBJECTS.size(); ++k) {
                int s = 0;
                cout << padDisp(scoreOf(rows[i].id, SUBJECTS[k], s) ? numStr(s, 0) : string("-"), 8);
            }
            cout << padDisp(numStr(rows[i].total, 0), 8) << padDisp(numStr(rows[i].avg, 1), 10) << "\n";
        } else {
            int s = 0;
            cout << padDisp(scoreOf(rows[i].id, sub, s) ? numStr(s, 0) : string("-"), 8)
                 << padDisp(numStr(rows[i].total, 0), 8) << "\n";
        }
    }
}

// ===================== （二）1 修改密码 =====================
static void changeMyPwd(const string& tid) {
    cout << "\n--- 修改密码 ---\n";
    Teacher* t = me(tid);
    if (!t) return;
    string oldp, n1, n2;
    cout << "  原密码："; if (!readLineOk(oldp)) return;
    if (hashPwd(oldp) != t->pwdHash) {
        cout << "  [失败] 原密码错误\n";
        logOp(tid, "teacher", "CHG_PWD_FAIL", "原密码错误");
        pause(); return;
    }
    cout << "  新密码："; if (!readLineOk(n1)) return;
    cout << "  确认新密码："; if (!readLineOk(n2)) return;
    if (n1 != n2) { cout << "  [失败] 两次输入不一致\n"; logOp(tid, "teacher", "CHG_PWD_FAIL", "两次不一致"); pause(); return; }
    if (n1 == oldp) { cout << "  [失败] 新密码不能与原密码相同\n"; pause(); return; }
    if (!pwdStrong(n1)) { cout << "  [失败] 密码至少 6 位且同时包含字母和数字\n"; logOp(tid, "teacher", "CHG_PWD_FAIL", "强度不足"); pause(); return; }
    t->pwdHash = hashPwd(n1);
    saveAll();
    logOp(tid, "teacher", "CHG_PWD");
    cout << "  [成功] 密码已修改，下次登录请使用新密码\n";
    pause();
}

// ===================== （二）2 学生信息查询 =====================
static void queryStudents(const string& tid) {
    cout << "\n--- 学生信息查询 ---\n";
    Teacher* t = me(tid);
    if (!t) return;
    AccessGuard guard(*t);
    cout << "  1.按学号查询  2.按姓名查询  3.按班级浏览  0.返回\n";
    int c = askInt(0, 3, "  请选择：");
    if (c == 0) return;

    vector<string> hit;
    if (c == 1) {
        string key;
        cout << "  学号："; if (!readLineOk(key)) return;
        if (!guard.ownsStudent(key)) {
            if (students.count(key)) cout << "  [拒绝] 该学生不在你负责的班级内\n";
            else cout << "  [提示] 未找到学号 " << key << "\n";
            logOp(tid, "teacher", "QUERY_STUDENT_FAIL", key);
            pause(); return;
        }
        hit.push_back(key);
    } else if (c == 2) {
        string key;
        cout << "  姓名关键字："; if (!readLineOk(key)) return;
        for (size_t i = 0; i < t->classIds.size(); ++i) {
            vector<string> ids = studentsOfClass(t->classIds[i]);
            for (size_t j = 0; j < ids.size(); ++j)
                if (students[ids[j]].name.find(key) != string::npos) hit.push_back(ids[j]);
        }
        if (hit.empty()) { cout << "  [提示] 你负责的班级中没有匹配的学生\n"; pause(); return; }
    } else {
        string cid = pickClass(*t);
        if (cid.empty()) { pause(); return; }
        hit = studentsOfClass(cid);
    }
    logOp(tid, "teacher", "QUERY_STUDENT", "命中 " + toText((int)hit.size()) + " 条");
    printStudentTable(hit);
}

// ===================== （二）2 学生信息编辑 =====================
static void editStudent(const string& tid) {
    cout << "\n--- 学生信息编辑 ---\n";
    Teacher* t = me(tid);
    if (!t) return;
    AccessGuard guard(*t);
    string sid;
    cout << "  要编辑的学号："; if (!readLineOk(sid)) return;
    if (!guard.ownsStudent(sid)) {
        cout << "  [拒绝] 该学生不在你负责的班级内，无权编辑\n";
        logOp(tid, "teacher", "EDIT_STUDENT_DENY", sid);
        pause(); return;
    }
    Student& st = students[sid];
    cout << "  当前：" << st.name << " | " << st.gender << " | " << st.phone << "\n";
    cout << "  1.改姓名  2.改性别  3.改电话  0.取消\n";
    int c = askInt(0, 3, "  请选择：");
    if (c == 0) return;
    string oldv, nv;
    if (c == 1) {
        oldv = st.name;
        cout << "  新姓名："; if (!readLineOk(nv)) return;
        if (nv.empty()) { cout << "  [取消] 姓名不能为空\n"; pause(); return; }
        st.name = nv;
    } else if (c == 2) {
        oldv = st.gender;
        cout << "  新性别（男/女）："; if (!readLineOk(nv)) return;
        if (nv != "男" && nv != "女") { cout << "  [取消] 性别只能是 男 或 女\n"; pause(); return; }
        st.gender = nv;
    } else {
        oldv = st.phone;
        cout << "  新电话（11 位数字）："; if (!readLineOk(nv)) return;
        bool okp = (nv.size() == 11);
        for (size_t i = 0; okp && i < nv.size(); ++i) if (!isdigit((unsigned char)nv[i])) okp = false;
        if (!okp) { cout << "  [取消] 电话格式不正确\n"; pause(); return; }
        st.phone = nv;
    }
    saveAll();
    logOp(tid, "teacher", "EDIT_STUDENT", sid + " " + oldv + "=>" + nv);
    cout << "  [成功] 已保存\n";
    pause();
}

// ===================== （二）3 成绩录入与修改 =====================
static void inputScore(const string& tid) {
    cout << "\n--- 成绩录入 / 修改 ---\n";
    Teacher* t = me(tid);
    if (!t) return;
    AccessGuard guard(*t);
    string cid = pickClass(*t);
    if (cid.empty()) { pause(); return; }
    vector<string> ids = studentsOfClass(cid);
    if (ids.empty()) { cout << "  （该班级暂无学生）\n"; pause(); return; }
    printStudentTable(ids);

    cout << "  录入模式：1.单个学生  2.全班连续录入  0.返回\n";
    int mode = askInt(0, 2, "  请选择：");
    if (mode == 0) return;

    if (mode == 1) {
        string sid;
        cout << "  学号："; if (!readLineOk(sid)) return;
        if (!guard.ownsStudent(sid)) { cout << "  [拒绝] 学号不在你负责的班级内\n"; pause(); return; }
        cout << "  当前成绩：";
        bool any = false;
        for (size_t k = 0; k < SUBJECTS.size(); ++k) {
            int s = 0;
            if (scoreOf(sid, SUBJECTS[k], s)) { cout << SUBJECTS[k] << "=" << s << "  "; any = true; }
        }
        if (!any) cout << "（暂无）";
        cout << "\n  科目：";
        for (size_t k = 0; k < SUBJECTS.size(); ++k) cout << (k + 1) << "." << SUBJECTS[k] << " ";
        cout << "\n";
        int k = askInt(1, (int)SUBJECTS.size(), "  请选择科目：");
        int oldv = 0;
        bool has = scoreOf(sid, SUBJECTS[k - 1], oldv);
        int nv = askInt(0, 100, "  分数（0~100）：");
        if (has) {
            cout << "  原分 " << oldv << "，改为 " << nv << "？(y/n)：";
            string c; if (!readLineOk(c)) return;
            if (c != "y" && c != "Y") { cout << "  已取消\n"; pause(); return; }
        }
        scores[sid][SUBJECTS[k - 1]] = nv;
        saveAll();
        logOp(tid, "teacher", "SET_SCORE", sid + "|" + SUBJECTS[k - 1] + "|" +
              (has ? to_string(oldv) : string("-")) + "=>" + to_string(nv));
        cout << "  [成功] " << students[sid].name << " " << SUBJECTS[k - 1] << " = " << nv << "\n";
        pause();
        return;
    }

    // 全班连续录入
    cout << "  科目：";
    for (size_t i = 0; i < SUBJECTS.size(); ++i) cout << (i + 1) << "." << SUBJECTS[i] << " ";
    cout << "\n";
    int k = askInt(1, (int)SUBJECTS.size(), "  请选择科目：");
    int done = 0;
    cout << "  逐个输入分数，直接回车跳过该学生\n";
    for (size_t i = 0; i < ids.size(); ++i) {
        string line;
        int oldv = 0;
        bool has = scoreOf(ids[i], SUBJECTS[k - 1], oldv);
        cout << "  " << ids[i] << " " << students[ids[i]].name
             << (has ? "（原 " + to_string(oldv) + "）" : string(""))
             << " ：";
        if (!readLineOk(line)) break;
        if (line.empty()) continue;
        int nv = 0;
        if (!parseInt(line, nv) || nv < 0 || nv > 100) {
            cout << "    [跳过] 分数必须是 0~100 的整数\n";
            continue;
        }
        scores[ids[i]][SUBJECTS[k - 1]] = nv;
        ++done;
    }
    if (done > 0) {
        saveAll();
        logOp(tid, "teacher", "SET_SCORE_BATCH", cid + "|" + SUBJECTS[k - 1] + "|" + toText(done) + " 人");
    }
    cout << "  [完成] 本次录入 " << done << " 条\n";
    pause();
}

// ===================== （二）4 排名刷新 =====================
static void refreshRank(const string& tid) {
    cout << "\n--- 排名刷新 ---\n";
    Teacher* t = me(tid);
    if (!t) return;
    string cid = pickClass(*t);
    if (cid.empty()) { pause(); return; }
    cout << "  1.总分排名  2.单科排名  3.全年级（跨班）比较  0.返回\n";
    int c = askInt(0, 3, "  请选择：");
    if (c == 0) return;
    vector<RankItem> rows = buildClassRank(cid);
    if (rows.empty()) { cout << "  （该班级暂无数据）\n"; pause(); return; }

    if (c == 1) {
        printRankTable(rows, 0, "");
    } else if (c == 2) {
        cout << "  科目：";
        for (size_t i = 0; i < SUBJECTS.size(); ++i) cout << (i + 1) << "." << SUBJECTS[i] << " ";
        cout << "\n";
        int k = askInt(1, (int)SUBJECTS.size(), "  请选择科目：");
        printRankTable(rows, 1, SUBJECTS[k - 1]);
    } else {
        string g = classes.count(cid) ? classes[cid].grade : "";
        cout << "\n  全年级班级平均分对比（年级 " << g << "）\n";
        cout << "  " << padDisp("班级", 12) << padDisp("班级名称", 20) << padDisp("人数", 10) << "总平均分\n";
        vector<string> all;
        for (map<string, ClassInfo>::iterator it = classes.begin(); it != classes.end(); ++it)
            if (it->second.grade == g) all.push_back(it->first);
        for (size_t i = 0; i < all.size(); ++i) {
            vector<string> ids = studentsOfClass(all[i]);
            double sum = 0; int n = 0;
            for (size_t j = 0; j < ids.size(); ++j) {
                double a = avgOf(ids[j]);
                if (a > 0) { sum += a; ++n; }
            }
            cout << "  " << padDisp(all[i], 12) << padDisp(classNameOf(all[i]), 20)
                 << padDisp(numStr((int)ids.size(), 0), 10) << numStr(n ? sum / n : 0.0, 2) << "\n";
        }
    }
    logOp(tid, "teacher", "REFRESH_RANK", cid);
    pause();
}

// ===================== （二）5 班级统计 =====================
static void printBar(int n, int maxn) {
    int len = (maxn > 0) ? (int)((double)n / maxn * 30 + 0.5) : 0;
    for (int i = 0; i < len; ++i) cout << "#";
}

// 分数段柱状图：数据自己保存，整张图用运算符 << 输出
class BarChart {
public:
    BarChart() : _max(0) { }

    void add(const string& label, int count) {
        _labels.push_back(label);
        _counts.push_back(count);
        if (count > _max) _max = count;
    }

    friend ostream& operator<<(ostream& os, const BarChart& chart);
private:
    vector<string> _labels;
    vector<int> _counts;
    int _max;               // 最大一个柱子的数量，用来定比例
};

ostream& operator<<(ostream& os, const BarChart& chart) {
    for (size_t i = 0; i < chart._labels.size(); ++i) {
        os << "  " << padDisp(chart._labels[i], 10)
           << padDisp(numStr(chart._counts[i], 0), 4);
        printBar(chart._counts[i], chart._max);
        os << "\n";
    }
    return os;
}

static void classStat(const string& tid) {
    cout << "\n--- 班级统计 ---\n";
    Teacher* t = me(tid);
    if (!t) return;
    string cid = pickClass(*t);
    if (cid.empty()) { pause(); return; }
    vector<string> ids = studentsOfClass(cid);
    if (ids.empty()) { cout << "  （该班级暂无学生）\n"; pause(); return; }

    cout << "\n  班级：" << cid << " " << classNameOf(cid) << "   人数：" << ids.size() << "\n";
    cout << "  " << padDisp("科目", 10) << padDisp("平均分", 11) << padDisp("最高", 8)
         << padDisp("最低", 8) << padDisp("及格率", 10) << padDisp("优秀率", 10) << "参考人数\n";
    for (size_t k = 0; k < SUBJECTS.size(); ++k) {
        int n = 0, sum = 0, mx = -1, mn = 101, pass = 0, good = 0;
        for (size_t i = 0; i < ids.size(); ++i) {
            int s = 0;
            if (!scoreOf(ids[i], SUBJECTS[k], s)) continue;
            ++n; sum += s;
            if (s > mx) mx = s;
            if (s < mn) mn = s;
            if (s >= PASS_LINE) ++pass;
            if (s >= EXCELLENT) ++good;
        }
        cout << "  " << padDisp(SUBJECTS[k], 10);
        if (n == 0) { cout << "（暂无成绩）\n"; continue; }
        cout << padDisp(numStr((double)sum / n, 2), 11)
             << padDisp(numStr(mx, 0), 8) << padDisp(numStr(mn, 0), 8)
             << padDisp(numStr(100.0 * pass / n, 1) + "%", 10)
             << padDisp(numStr(100.0 * good / n, 1) + "%", 10)
             << n << "\n";
    }

    // 总分分数段分布
    cout << "\n  总分分数段分布\n";
    const char* labels[5] = {"<60", "60-69", "70-79", "80-89", "90-100"};
    int buckets[5] = {0, 0, 0, 0, 0};
    int maxTotal = (int)SUBJECTS.size() * 100;
    for (size_t i = 0; i < ids.size(); ++i) {
        if (subjectCountOf(ids[i]) == 0) continue;
        double pct = totalOf(ids[i]) * 100.0 / maxTotal;
        if (pct < 60) ++buckets[0];
        else if (pct < 70) ++buckets[1];
        else if (pct < 80) ++buckets[2];
        else if (pct < 90) ++buckets[3];
        else ++buckets[4];
    }
    BarChart chart;
    for (int i = 0; i < 5; ++i) chart.add(labels[i], buckets[i]);
    cout << chart;
    logOp(tid, "teacher", "CLASS_STAT", cid);
    pause();
}

// ===================== （二）6 导出班级成绩单 =====================
static void ensureDir() {
#ifdef _WIN32
    system("if not exist exports mkdir exports > nul 2>nul");
#else
    system("mkdir -p exports");
#endif
}

// 导出器：基类负责公共流程（建目录、拼文件名、开文件），
// 派生类实现文件名和写入格式——继承 + 多态，基类指针调用虚函数。
class ScoreExporter {
public:
    virtual ~ScoreExporter() { }
    virtual string prefix() const = 0;      // 文件名前缀
    virtual string ext() const = 0;         // 扩展名
    virtual void writeBody(ostream& f, const string& cid,
                           const vector<RankItem>& rows,
                           const vector<string>& ids, int& count) const = 0;

    bool exportTo(const string& cid, const vector<RankItem>& rows,
                  const vector<string>& ids, string& path, int& count) const {
        ensureDir();
        path = string(OUT_DIR) + "/" + prefix() + "_" + cid + "_" + stamp() + "." + ext();
        ofstream f(path.c_str(), ios::binary);
        if (!f) return false;
        writeBody(f, cid, rows, ids, count);
        f.close();
        return true;
    }
};

class CsvExporter : public ScoreExporter {
public:
    string prefix() const { return "report"; }
    string ext() const { return "csv"; }
    void writeBody(ostream& f, const string& cid, const vector<RankItem>& rows,
                   const vector<string>& ids, int& count) const {
        (void)cid; (void)ids;
        f << "\xEF\xBB\xBF";   // UTF-8 BOM，Excel 打开不乱码
        f << "学号,姓名,";
        for (size_t k = 0; k < SUBJECTS.size(); ++k) f << SUBJECTS[k] << ",";
        f << "总分,平均分,班级名次\n";
        for (size_t i = 0; i < rows.size(); ++i) {
            f << rows[i].id << "," << rows[i].name << ",";
            for (size_t k = 0; k < SUBJECTS.size(); ++k) {
                int s = 0;
                if (scoreOf(rows[i].id, SUBJECTS[k], s)) f << s;
                f << ",";
            }
            f << rows[i].total << "," << numStr(rows[i].avg, 2) << "," << rows[i].rankTotal << "\n";
        }
        count = (int)rows.size();
    }
};

class TxtExporter : public ScoreExporter {
public:
    string prefix() const { return "scores"; }
    string ext() const { return "txt"; }
    void writeBody(ostream& f, const string& cid, const vector<RankItem>& rows,
                   const vector<string>& ids, int& count) const {
        (void)cid; (void)rows;
        f << "# 学号|科目|分数  （可直接修改后重新导入）\n";
        int n = 0;
        for (size_t i = 0; i < ids.size(); ++i)
            for (size_t k = 0; k < SUBJECTS.size(); ++k) {
                int s = 0;
                if (scoreOf(ids[i], SUBJECTS[k], s)) { f << ids[i] << "|" << SUBJECTS[k] << "|" << s << "\n"; ++n; }
            }
        count = n;
    }
};

static void exportReport(const string& tid) {
    cout << "\n--- 导出班级成绩单（CSV）---\n";
    Teacher* t = me(tid);
    if (!t) return;
    string cid = pickClass(*t);
    if (cid.empty()) { pause(); return; }
    vector<RankItem> rows = buildClassRank(cid);
    if (rows.empty()) { cout << "  （该班级暂无数据）\n"; pause(); return; }

    CsvExporter exporter;
    ScoreExporter* pe = &exporter;          // 基类指针，直接调虚函数
    vector<string> ids;                     // CSV 用不到学号列表
    string path;
    int n = 0;
    if (!pe->exportTo(cid, rows, ids, path, n)) {
        cout << "  [失败] 无法写入文件：" << path << "\n"; pause(); return;
    }
    logOp(tid, "teacher", "EXPORT_CSV", cid + "|" + path);
    cout << "  [成功] 已导出 " << rows.size() << " 条记录\n  文件：" << path << "\n";
    pause();
}

// ===================== （四）1 批量导入 / 导出 TXT =====================
static void importScores(const string& tid) {
    cout << "\n--- 批量导入成绩（TXT）---\n";
    Teacher* t = me(tid);
    if (!t) return;
    AccessGuard guard(*t);
    cout << "  格式：每行 学号|科目|分数，例：20210001|数学|88，# 开头为注释\n";
    cout << "  文件路径（直接回车用 samples/import_demo.txt）：";
    string path; if (!readLineOk(path)) return;
    if (path.empty()) path = "samples/import_demo.txt";

    ifstream f(path.c_str());
    if (!f) { cout << "  [失败] 打不开文件：" << path << "\n"; logOp(tid, "teacher", "IMPORT_FAIL", path); pause(); return; }

    struct Item { string sid, sub; int sc; };
    vector<Item> items;
    vector<string> errs;
    map<string, int> seen;
    string line;
    int ln = 0, okCount = 0;
    while (getline(f, line)) {
        ++ln;
        string s = trim(line);
        if (s.empty() || s[0] == '#') continue;
        vector<string> p = split(s, '|');
        if (p.size() != 3) { errs.push_back("第 " + to_string(ln) + " 行：字段数应为 3，实际 " + to_string((int)p.size())); continue; }
        string sid = trim(p[0]), sub = trim(p[1]), scs = trim(p[2]);
        if (!guard.ownsStudent(sid)) { errs.push_back("第 " + to_string(ln) + " 行：学号 " + sid + " 不存在或不在你负责的班级"); continue; }
        bool subOk = false;
        for (size_t k = 0; k < SUBJECTS.size(); ++k) if (SUBJECTS[k] == sub) subOk = true;
        if (!subOk) { errs.push_back("第 " + to_string(ln) + " 行：科目 " + sub + " 无效"); continue; }
        int sc = 0;
        if (!parseInt(scs, sc) || sc < 0 || sc > 100) { errs.push_back("第 " + to_string(ln) + " 行：分数 " + scs + " 必须是 0~100 的整数"); continue; }
        string key = sid + "|" + sub;
        if (seen.count(key)) { errs.push_back("第 " + to_string(ln) + " 行：与第 " + to_string(seen[key]) + " 行重复（" + key + "）"); continue; }
        seen[key] = ln;
        Item it; it.sid = sid; it.sub = sub; it.sc = sc;
        items.push_back(it);
        ++okCount;
    }
    f.close();

    if (!errs.empty()) {
        cout << "\n  [校验失败] 共 " << errs.size() << " 处错误，本次不导入任何数据：\n";
        for (size_t i = 0; i < errs.size() && i < 10; ++i) cout << "    - " << errs[i] << "\n";
        if (errs.size() > 10) cout << "    ...（其余 " << (errs.size() - 10) << " 处略）\n";
        logOp(tid, "teacher", "IMPORT_FAIL", path + "|" + to_string(errs.size()) + " 处错误");
        pause(); return;
    }
    if (items.empty()) { cout << "  （文件中没有可导入的数据）\n"; pause(); return; }

    for (size_t i = 0; i < items.size(); ++i) scores[items[i].sid][items[i].sub] = items[i].sc;
    saveAll();
    logOp(tid, "teacher", "IMPORT_SCORES", path + "|" + to_string(okCount) + " 条");
    cout << "  [成功] 已导入 " << okCount << " 条成绩\n";
    pause();
}

static void exportScores(const string& tid) {
    cout << "\n--- 批量导出成绩（TXT）---\n";
    Teacher* t = me(tid);
    if (!t) return;
    string cid = pickClass(*t);
    if (cid.empty()) { pause(); return; }
    vector<string> ids = studentsOfClass(cid);
    TxtExporter exporter;
    ScoreExporter* pe = &exporter;          // 基类指针，直接调虚函数
    vector<RankItem> rows;                  // TXT 导出用不到排名
    string path;
    int n = 0;
    if (!pe->exportTo(cid, rows, ids, path, n)) {
        cout << "  [失败] 无法写入：" << path << "\n"; pause(); return;
    }
    logOp(tid, "teacher", "EXPORT_TXT", cid + "|" + path);
    cout << "  [成功] 已导出 " << n << " 条成绩\n  文件：" << path << "\n";
    pause();
}

// ===================== 主菜单 =====================
void teacherMenu(const string& tid) {
    setupConsole();
    Teacher* t = me(tid);
    if (!t) { cout << "[错误] 教师账号不存在\n"; return; }
    while (true) {
        cout << "\n========== 教师端 | " << t->name << "（" << tid << "）==========\n";
        cout << "  1.修改密码            2.学生信息查询\n";
        cout << "  3.学生信息编辑        4.成绩录入/修改\n";
        cout << "  5.排名刷新            6.班级统计\n";
        cout << "  7.导出班级成绩单CSV   8.批量导入成绩TXT\n";
        cout << "  9.批量导出成绩TXT     0.返回上级\n";
        int c = askInt(0, 9, "请选择：");
        switch (c) {
        case 1: changeMyPwd(tid); break;
        case 2: queryStudents(tid); break;
        case 3: editStudent(tid); break;
        case 4: inputScore(tid); break;
        case 5: refreshRank(tid); break;
        case 6: classStat(tid); break;
        case 7: exportReport(tid); break;
        case 8: importScores(tid); break;
        case 9: exportScores(tid); break;
        case 0: return;
        }
    }
}
