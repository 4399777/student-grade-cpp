#pragma once
#include <string>
#include <vector>
#include <map>

extern std::vector<std::string> SUBJECTS;   // 科目由管理员维护，其他模块只读
extern const int PASS_LINE;

struct Student  { std::string id, name, gender, grade, classId, phone, pwdHash; int active = 1; };
struct Teacher  { std::string id, name, phone, pwdHash; std::vector<std::string> classIds; int active = 1; };
struct ClassInfo{ std::string id, name, teacherId, grade; };
struct RankItem {
    std::string id, name;
    std::map<std::string,int> sc;        // 各科成绩
    int total = 0;                       // 总分
    double avg = 0;                      // 平均分
    int rankTotal = 0;                   // 总分名次（同分并列）
    std::map<std::string,int> rankSub;   // 科目 -> 单科名次（0 表示无成绩）
};

extern std::map<std::string, Student>   students;
extern std::map<std::string, Teacher>   teachers;
extern std::map<std::string, ClassInfo> classes;
extern std::map<std::string, std::string> adminPwd;
extern std::map<std::string, int>         adminActive;
extern std::map<std::string, std::map<std::string,int>> scores;
extern std::vector<std::string> loginRecords;