// src/util.cpp —— 公共工具实现
#include "util.h"
#include "common.h"
#include <iostream>
#include <fstream>
#include <sstream>
#include <map>
#include <random>
#include <ctime>
#include <cstdlib>
#include <cstdio>
#include <cctype>
#include <cstdint>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <streambuf>
#else
#include <sys/stat.h>
#include <dirent.h>
#endif
using namespace std;

// ===================== 字符串与时间 =====================
string trim(const string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

string nowStr() {
    time_t t = time(nullptr); tm* lt = localtime(&t);
    char b[32]; strftime(b, sizeof(b), "%Y-%m-%d %H:%M:%S", lt);
    return b;
}

string stamp() {
    time_t t = time(nullptr); tm* lt = localtime(&t);
    char b[32]; strftime(b, sizeof(b), "%Y%m%d_%H%M%S", lt);
    return b;
}

vector<string> split(const string& s, char d) {
    vector<string> r; string cur;
    for (char c : s) { if (c == d) { r.push_back(cur); cur.clear(); } else cur += c; }
    r.push_back(cur);
    return r;
}

string cleanField(const string& s) {
    string r = s;
    for (size_t i = 0; i < r.size(); ++i)
        if (r[i] == '|' || r[i] == '\n' || r[i] == '\r') r[i] = ' ';
    return r;
}

bool isUtf8(const string& s) {
    for (size_t i = 0; i < s.size(); ) {
        unsigned char c = (unsigned char)s[i];
        size_t n;
        if (c < 0x80) n = 1;
        else if (c >= 0xC2 && c <= 0xDF) n = 2;
        else if ((c & 0xF0) == 0xE0) n = 3;
        else if (c >= 0xF0 && c <= 0xF4) n = 4;
        else return false;
        if (i + n > s.size()) return false;
        for (size_t k = 1; k < n; ++k)
            if (((unsigned char)s[i + k] & 0xC0) != 0x80) return false;
        i += n;
    }
    return true;
}

bool makeDir(const string& path) {
#ifdef _WIN32
    CreateDirectoryA(path.c_str(), NULL);
    DWORD a = GetFileAttributesA(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
    mkdir(path.c_str(), 0755);
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

// 目录下的所有名称（不含 . 和 ..）
vector<string> listDir(const string& path) {
    vector<string> v;
#ifdef _WIN32
    WIN32_FIND_DATAA d;
    HANDLE h = FindFirstFileA((path + "\\*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return v;
    do { v.push_back(d.cFileName); } while (FindNextFileA(h, &d));
    FindClose(h);
#else
    DIR* h = opendir(path.c_str());
    if (!h) return v;
    while (dirent* e = readdir(h)) v.push_back(e->d_name);
    closedir(h);
#endif
    vector<string> r;
    for (size_t i = 0; i < v.size(); ++i) if (v[i] != "." && v[i] != "..") r.push_back(v[i]);
    return r;
}

// ===================== SHA-256（FIPS 180-4） =====================
static uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

static const uint32_t K256[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};

string sha256Hex(const string& data) {
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                     0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    string m = data;
    uint64_t bits = (uint64_t)data.size() * 8;
    m += (char)0x80;                                   // 填充：1 个 1，若干 0，最后 64 位长度
    while (m.size() % 64 != 56) m += (char)0;
    for (int i = 7; i >= 0; --i) m += (char)((bits >> (i * 8)) & 0xff);

    for (size_t off = 0; off < m.size(); off += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            const unsigned char* p = (const unsigned char*)m.data() + off + i * 4;
            w[i] = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(w[i-15], 7) ^ rotr(w[i-15], 18) ^ (w[i-15] >> 3);
            uint32_t s1 = rotr(w[i-2], 17) ^ rotr(w[i-2], 19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + K256[i] + w[i];
            uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    char out[65];
    for (int i = 0; i < 8; ++i) sprintf(out + i * 8, "%08x", (unsigned)h[i]);
    return string(out, 64);
}

// ===================== 密码 =====================
static const int HASH_ROUNDS = 1000;                   // 多轮迭代，提高暴力破解成本
static string gUid, gRole, gSalt;                      // 当前会话

static string saltedHash(const string& pwd, const string& salt) {
    string h = sha256Hex(salt + ":" + pwd);
    for (int i = 1; i < HASH_ROUNDS; ++i) h = sha256Hex(salt + h + pwd);
    return "s1$" + salt + "$" + h;
}

static string newSalt() {
    // 旧版 MinGW 的 random_device 每次运行结果都相同，所以再混入时间、时钟和计数器
    static random_device rd;
    static unsigned counter = 0;
    ostringstream os;
    os << rd() << "," << rd() << "," << time(nullptr) << "," << clock() << "," << ++counter;
#ifdef _WIN32
    LARGE_INTEGER q; QueryPerformanceCounter(&q);
    os << "," << q.QuadPart << "," << GetCurrentProcessId();
#endif
    return sha256Hex(os.str()).substr(0, 16);
}

static string saltOf(const string& stored) {
    vector<string> p = split(stored, '$');
    return (p.size() == 3 && p[0] == "s1") ? p[1] : string();
}

static string legacyHash(const string& s) {            // 改造前的 DJB2（Windows 上是 32 位）
    uint32_t h = 5381;
    for (unsigned char c : s) h = h * 33 + c;
    return to_string(h);
}

static string legacyHash64(const string& s) {          // 同一算法在 64 位 Linux 上的结果
    uint64_t h = 5381;
    for (unsigned char c : s) h = h * 33 + c;
    return to_string(h);
}

string makePwdHash(const string& pwd) { return saltedHash(pwd, newSalt()); }

bool isLegacyHash(const string& stored) { return saltOf(stored).empty(); }

bool verifyPwd(const string& pwd, const string& stored) {
    if (stored.empty()) return false;
    string salt = saltOf(stored);
    if (!salt.empty()) return saltedHash(pwd, salt) == stored;
    return stored == legacyHash(pwd) || stored == legacyHash64(pwd);
}

string hashPwd(const string& s) {
    return gSalt.empty() ? makePwdHash(s) : saltedHash(s, gSalt);
}

bool isStrongPwd(const string& p) {
    bool a = false, d = false;
    for (unsigned char c : p) { if (isalpha(c)) a = true; if (isdigit(c)) d = true; }
    return p.size() >= 6 && a && d;
}

// ===================== 会话与权限 =====================
// 权限表固化在代码里，运行时没有任何入口可以修改
static const bool PERM_TABLE[PERM_COUNT][3] = {
    // 学生   教师   管理员
    { true,  false, true },   // PERM_SELF_VIEW
    { false, true,  true },   // PERM_CLASS_WORK
    { false, false, true },   // PERM_ACCOUNT_MANAGE
    { false, false, true },   // PERM_DATA_MANAGE
    { false, false, true },   // PERM_LOG_MANAGE
    { false, false, true },   // PERM_BACKUP
};
static const char* PERM_NAMES[PERM_COUNT] = {
    "查看个人信息与成绩", "班级学生与成绩管理", "账号管理", "全量数据维护", "操作日志管理", "数据备份与恢复"};

const char* permName(Perm p) { return PERM_NAMES[p]; }

void setSession(const string& uid, const string& role, const string& storedHash) {
    gUid = uid; gRole = role; gSalt = saltOf(storedHash);
}
void clearSession() { gUid.clear(); gRole.clear(); gSalt.clear(); }
string sessionUid() { return gUid; }

bool hasPerm(const string& role, Perm p) {
    int c = role == "student" ? 0 : role == "teacher" ? 1 : role == "admin" ? 2 : -1;
    return c >= 0 && PERM_TABLE[p][c];
}

static bool accountActive(const string& role, const string& uid) {
    if (role == "student") return students.count(uid) && students[uid].active;
    if (role == "teacher") return teachers.count(uid) && teachers[uid].active;
    if (role == "admin")   return adminPwd.count(uid) && adminActive[uid];
    return false;
}

bool requirePerm(Perm p) {
    if (hasPerm(gRole, p) && accountActive(gRole, gUid)) return true;
    cout << "[拒绝] 当前账号没有“" << PERM_NAMES[p] << "”权限\n";
    logOp(gUid.empty() ? "-" : gUid, gRole.empty() ? "-" : gRole, "PERM_DENY", PERM_NAMES[p]);
    return false;
}

// ===================== 登录防护 =====================
static const int MAX_FAIL = 3;
static const int LOCK_SECONDS = 300;
static const char* GUARD_FILE = "login_guard.txt";     // 角色|账号|失败次数|解锁时间戳
struct Guard { int fails; long long until; };

static map<string, Guard>& guards() {
    static map<string, Guard> g;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        ifstream f(GUARD_FILE);
        string line;
        while (getline(f, line)) {
            vector<string> p = split(trim(line), '|');
            if (p.size() != 4) continue;
            Guard x; x.fails = atoi(p[2].c_str()); x.until = 0; istringstream(p[3]) >> x.until;
            g[p[0] + "|" + p[1]] = x;
        }
    }
    return g;
}

static void saveGuards() {
    ofstream f(GUARD_FILE);
    for (auto& kv : guards()) f << kv.first << "|" << kv.second.fails << "|" << kv.second.until << "\n";
}

int lockRemain(const string& role, const string& uid) {
    auto it = guards().find(role + "|" + uid);
    if (it == guards().end() || it->second.until == 0) return 0;
    long long left = it->second.until - (long long)time(nullptr);
    // 到期；或系统时间被往回调导致剩余时间异常，都按到期处理
    if (left <= 0 || left > LOCK_SECONDS) { guards().erase(it); saveGuards(); return 0; }
    return (int)left;
}

int recordLoginFail(const string& role, const string& uid) {
    auto it = guards().find(role + "|" + uid);
    if (it == guards().end()) {
        Guard z; z.fails = 0; z.until = 0;
        it = guards().insert(make_pair(role + "|" + uid, z)).first;
    }
    Guard& g = it->second;
    if (++g.fails >= MAX_FAIL) g.until = (long long)time(nullptr) + LOCK_SECONDS;
    int left = g.fails >= MAX_FAIL ? 0 : MAX_FAIL - g.fails;
    saveGuards();
    return left;
}

void clearLoginFail(const string& role, const string& uid) {
    if (guards().erase(role + "|" + uid)) saveGuards();
}

// ===================== 输入与日志 =====================
#ifdef _WIN32
// 与 console.h 的输出相对应：用 ReadConsoleW 读 UTF-16 再转 UTF-8，
// 否则中文 Windows 下输入的姓名会以 GBK 写进 UTF-8 数据文件，变成乱码。
class ConsoleInBuf : public streambuf {
public:
    explicit ConsoleInBuf(HANDLE h) : mH(h) {}
protected:
    virtual int_type underflow() {
        if (gptr() < egptr()) return traits_type::to_int_type(*gptr());
        wchar_t w[1024]; DWORD n = 0;
        if (!ReadConsoleW(mH, w, 1024, &n, NULL) || n == 0 || w[0] == 0x1A) return traits_type::eof();
        int len = WideCharToMultiByte(CP_UTF8, 0, w, (int)n, NULL, 0, NULL, NULL);
        if (len <= 0) return traits_type::eof();
        mBuf.resize((size_t)len);
        WideCharToMultiByte(CP_UTF8, 0, w, (int)n, &mBuf[0], len, NULL, NULL);
        size_t k = 0;
        for (size_t i = 0; i < mBuf.size(); ++i) if (mBuf[i] != '\r') mBuf[k++] = mBuf[i];
        mBuf.resize(k);
        if (mBuf.empty()) return underflow();
        setg(&mBuf[0], &mBuf[0], &mBuf[0] + mBuf.size());
        return traits_type::to_int_type(*gptr());
    }
private:
    HANDLE mH;
    string mBuf;
};

void setupInput() {
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    if (h == INVALID_HANDLE_VALUE || !GetConsoleMode(h, &mode)) return;   // 输入被重定向，保持原样
    static ConsoleInBuf* buf = new ConsoleInBuf(h);
    cin.rdbuf(buf);
}
#else
void setupInput() {}
#endif

string readLine() {
    string s;
    if (!getline(cin, s)) { cout << "\n[输入已结束，程序退出]\n"; cout.flush(); exit(0); }
    if (!s.empty() && s[s.size() - 1] == '\r') s.erase(s.size() - 1);
    return s;
}

void pause() {
    cout << "\n按回车继续...";
    readLine();
}

void logOp(const string& uid, const string& role, const string& action, const string& detail) {
    ofstream f("operation_log.txt", ios::app);
    string d = detail;                                  // 详情是最后一列，允许含 |，但不能换行
    for (size_t i = 0; i < d.size(); ++i) if (d[i] == '\n' || d[i] == '\r') d[i] = ' ';
    if (f) f << nowStr() << "|" << cleanField(uid) << "|" << role << "|" << action << "|" << d << "\n";
}

// ===================== 统一交互 =====================
namespace ui {

bool parseInt(const string& s, int& v) {
    if (s.empty() || s.size() > 7) return false;
    size_t i = (s[0] == '-') ? 1 : 0;
    if (i == s.size()) return false;
    int r = 0;
    for (; i < s.size(); ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        r = r * 10 + (s[i] - '0');
    }
    v = (s[0] == '-') ? -r : r;
    return true;
}

int askInt(int lo, int hi, const string& tip) {
    while (true) {
        cout << tip;
        int v;
        if (parseInt(trim(readLine()), v) && v >= lo && v <= hi) return v;
        cout << "  [输入无效] 请输入 " << lo << "~" << hi << " 之间的整数\n";
    }
}

string askField(const string& tip) {
    while (true) {
        cout << tip;
        string s = trim(readLine());
        bool bad = !isUtf8(s) || s.size() > 1000;
        for (unsigned char c : s) if (c == '|' || c < 0x20 || c == 0x7f) bad = true;
        if (!bad) return s;
        cout << "  [输入无效] 不能包含 | 或控制字符\n";
    }
}

bool confirm(const string& tip) {
    cout << tip << "(y/n)：";
    string s = trim(readLine());
    return s == "y" || s == "Y";
}

int width(const string& s) {
    int w = 0;
    for (unsigned char c : s) {
        if (c < 0x80) ++w;
        else if ((c & 0xC0) == 0xC0) w += 2;            // 只在多字节字符的首字节计数
    }
    return w;
}

string pad(const string& s, int w) {
    int n = w - width(s);
    return s + string(n > 0 ? n : 1, ' ');
}

void table(const vector<string>& head, const vector<int>& w, const vector<vector<string> >& rows) {
    if (rows.empty()) { cout << "  （没有符合条件的记录）\n"; return; }
    int total = (int)rows.size(), pages = (total + PAGE_SIZE - 1) / PAGE_SIZE;
    for (int p = 0; p < pages; ++p) {
        cout << "\n  第 " << p + 1 << "/" << pages << " 页，共 " << total << " 条\n  ";
        for (size_t i = 0; i < head.size(); ++i) cout << pad(head[i], w[i]);
        cout << "\n";
        for (int r = p * PAGE_SIZE; r < total && r < (p + 1) * PAGE_SIZE; ++r) {
            cout << "  ";
            for (size_t i = 0; i < rows[r].size(); ++i) cout << pad(rows[r][i], w[i]);
            cout << "\n";
        }
        if (p + 1 < pages) {
            cout << "  回车看下一页，q 退出：";
            if (trim(readLine()) == "q") return;
        }
    }
}

} // namespace ui
