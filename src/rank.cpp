// src/rank.cpp —— 排名 / 统计 / 绩点的公共实现
#include "rank.h"
#include "common.h"
#include <algorithm>
using namespace std;

vector<string> studentsOfClass(const string& classId) {
    vector<string> v;
    for (map<string, Student>::iterator it = students.begin(); it != students.end(); ++it)
        if (it->second.classId == classId) v.push_back(it->first);
    return v;
}

bool scoreOf(const string& sid, const string& subject, int& out) {
    map<string, map<string, int> >::iterator it = scores.find(sid);
    if (it == scores.end()) return false;
    map<string, int>::iterator j = it->second.find(subject);
    if (j == it->second.end()) return false;
    out = j->second;
    return true;
}

int totalOf(const string& sid) {
    map<string, map<string, int> >::iterator it = scores.find(sid);
    if (it == scores.end()) return 0;
    int s = 0;
    for (size_t i = 0; i < SUBJECTS.size(); ++i) {
        map<string, int>::iterator j = it->second.find(SUBJECTS[i]);
        if (j != it->second.end()) s += j->second;
    }
    return s;
}

int subjectCountOf(const string& sid) {
    map<string, map<string, int> >::iterator it = scores.find(sid);
    return (it == scores.end()) ? 0 : (int)it->second.size();
}

double avgOf(const string& sid) {
    int n = subjectCountOf(sid);
    return n ? (double)totalOf(sid) / n : 0.0;
}

vector<RankItem> buildClassRank(const string& classId) {
    vector<string> ids = studentsOfClass(classId);
    vector<RankItem> rows;
    for (size_t i = 0; i < ids.size(); ++i) {
        RankItem r;
        r.id = ids[i];
        r.name = students[ids[i]].name;
        map<string, map<string, int> >::iterator sc = scores.find(ids[i]);
        if (sc != scores.end()) r.sc = sc->second;
        r.total = totalOf(ids[i]);
        r.avg = avgOf(ids[i]);
        r.rankTotal = 0;
        rows.push_back(r);
    }
    // 总分名次：同分并列（1,2,2,4）
    for (size_t i = 0; i < rows.size(); ++i) {
        int c = 1;
        for (size_t j = 0; j < rows.size(); ++j)
            if (rows[j].total > rows[i].total) ++c;
        rows[i].rankTotal = c;
    }
    // 单科名次
    for (size_t k = 0; k < SUBJECTS.size(); ++k) {
        for (size_t i = 0; i < rows.size(); ++i) {
            int s = 0;
            if (!scoreOf(rows[i].id, SUBJECTS[k], s)) { rows[i].rankSub[SUBJECTS[k]] = 0; continue; }
            int c = 1;
            for (size_t j = 0; j < rows.size(); ++j) {
                int s2 = 0;
                if (scoreOf(rows[j].id, SUBJECTS[k], s2) && s2 > s) ++c;
            }
            rows[i].rankSub[SUBJECTS[k]] = c;
        }
    }
    // 按总分降序，同分按学号升序
    for (size_t i = 0; i + 1 < rows.size(); ++i)
        for (size_t j = 0; j + 1 < rows.size() - i; ++j) {
            bool sw = (rows[j].total < rows[j + 1].total) ||
                      (rows[j].total == rows[j + 1].total && rows[j].id > rows[j + 1].id);
            if (sw) { RankItem t = rows[j]; rows[j] = rows[j + 1]; rows[j + 1] = t; }
        }
    return rows;
}

double scoreToGpa(int score) {
    if (score < PASS_LINE) return 0.0;
    return (score - 50) / 10.0;
}

double gpaOf(const string& sid) {
    map<string, map<string, int> >::iterator it = scores.find(sid);
    if (it == scores.end() || it->second.empty()) return 0.0;
    double sum = 0.0;
    int n = 0;
    for (map<string, int>::iterator j = it->second.begin(); j != it->second.end(); ++j) {
        sum += scoreToGpa(j->second);
        ++n;
    }
    return n ? sum / n : 0.0;
}
