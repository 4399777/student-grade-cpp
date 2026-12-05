// include/rank.h —— 排名 / 统计 / 绩点（学生端 src/student.cpp 与教师端 src/teacher.cpp 共用）
// 约定：名次并列采用 1,2,2,4（同分同名次，下一名跳号）
#pragma once
#include <string>
#include <vector>
#include "common.h"

// ---------- 基础查询 ----------
bool   scoreOf(const std::string& sid, const std::string& subject, int& out);  // 取单科分，无该科返回 false
int    totalOf(const std::string& sid);         // 总分（无成绩返回 0）
int    subjectCountOf(const std::string& sid);  // 有成绩的科目数
double avgOf(const std::string& sid);           // 平均分

// 某班的全部学号（按学号升序）
std::vector<std::string> studentsOfClass(const std::string& classId);

// ---------- 排名 ----------
// 班级排名：已按总分降序、同分按学号升序排好；
// 每项都填好 sc(各科分) / total / avg / rankTotal / rankSub(单科名次，0=无成绩)
std::vector<RankItem> buildClassRank(const std::string& classId);

// ---------- 绩点 ----------
double scoreToGpa(int score);              // 单科绩点：<60 记 0，其余 (score-50)/10，即 60->1.0 ... 100->5.0
double gpaOf(const std::string& sid);      // 平均绩点
