// include/store.h —— 数据读写、备份与恢复
#pragma once
#include <string>
#include <vector>
void loadAll();
void saveAll();
void initDefault();

// 备份放在 backup/<时间戳>/，附带 manifest.txt 记录每个文件的 SHA-256
bool backupData(const std::string& reason, std::string& name, std::string& err);
std::vector<std::string> listBackups();                                   // 新的在前
bool checkBackup(const std::string& name, std::string& info);             // 完整性校验；info 为原因或错误
// 恢复前会自动备份当前数据；恢复后数据不可用则自动回滚。操作日志不会被覆盖
bool restoreData(const std::string& name, std::string& safety, std::string& err);
