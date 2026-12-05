# 学生成绩管理系统（C++ 控制台版）

## 编译（没有 make 时）
g++ -std=c++11 -Iinclude src/*.cpp -o main.exe

## 编译（有 make 时）
make

## 运行
./main.exe

## 默认账号
| 角色 | 账号 | 密码 |
|---|---|---|
| 学生 | 20210001 ~ 20210012 | 123456 |
| 教师 | T001 / T002 | 123456 |
| 管理员 | admin | admin123 |

## 分工
- 组长：common.h / util.* / store.* / main.cpp
- 成员 A：src/student.cpp
- 成员 B：src/teacher.cpp
- 成员 C：src/admin.cpp

## 教师端功能（src/teacher.cpp）

用教师账号登录后进入教师端菜单：

| 编号 | 功能 | 说明 |
|---|---|---|
| 1 | 修改密码 | 校验原密码；新密码 ≥6 位且含字母+数字 |
| 2 | 学生信息查询 | 按学号 / 姓名 / 班级浏览，列表超过 15 条自动分页 |
| 3 | 学生信息编辑 | 改姓名 / 性别 / 电话，改完立即落盘 |
| 4 | 成绩录入与修改 | 单个学生或全班连续录入，分数必须是 0~100 的整数 |
| 5 | 排名刷新 | 总分排名、单科排名、全年级班级平均分对比（同分并列） |
| 6 | 班级统计 | 各科平均/最高/最低/及格率/优秀率 + 总分分数段柱状图 |
| 7 | 导出班级成绩单 | 生成 CSV（UTF-8 BOM，Excel 直接打开不乱码） |
| 8 | 批量导入成绩 | TXT，每行 学号\|科目\|分数，先整表校验再落盘 |
| 9 | 批量导出成绩 | 导出同格式 TXT，可修改后重新导入 |

约束：
- 教师只能操作自己 `classIds` 内的班级，越权操作会被拒绝并记日志。
- 所有非法输入（非数字、越界、空输入）统一拦截重试，程序不会崩溃。
- 导出文件统一写入 `exports/`，文件名 `report_<班级>_<时间戳>.csv` / `scores_<班级>_<时间戳>.txt`。
- 导入样例见 `samples/import_demo.txt`。

## 数据文件
运行后在当前目录生成 `students.txt`、`teachers.txt`、`classes.txt`、`admins.txt`、`scores.txt`、`login_records.txt`、`operation_log.txt`（均已被 `.gitignore` 忽略）。
