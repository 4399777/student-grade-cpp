// include/console.h —— Windows 控制台中文输出
// 解决：源码 UTF-8 + 控制台 GBK 时 cout 输出乱码（chcp 有时不生效）
// 做法：把 cout 的缓冲区换成 WriteConsoleW，UTF-8 -> UTF-16 直接写控制台，
//       不受 chcp / 字体编码影响；输出被重定向到文件时自动退回原样 UTF-8。
#pragma once

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <iostream>
#include <streambuf>
#include <ostream>
#include <string>

namespace console_utf8 {

class Utf8Buf : public std::streambuf {
public:
    explicit Utf8Buf(HANDLE h) : mH(h) {}
protected:
    virtual std::streamsize xsputn(const char* s, std::streamsize n) {
        mBuf.append(s, (size_t)n);
        flushKeepTail();
        return n;
    }
    virtual int overflow(int c) {
        if (c != EOF) { mBuf.push_back((char)c); flushKeepTail(); }
        return c;
    }
    virtual int sync() { flushKeepTail(); return 0; }
private:
    // 只写出完整的 UTF-8 字符，末尾不完整的多字节序列留到下次
    void flushKeepTail() {
        size_t cut = mBuf.size();
        size_t i = cut;
        size_t back = 0;
        while (i > 0 && back < 4) {
            --i; ++back;
            unsigned char c = (unsigned char)mBuf[i];
            if ((c & 0xC0) != 0x80) {          // 找到一个字符的首字节
                size_t need = 1;
                if ((c & 0xE0) == 0xC0) need = 2;
                else if ((c & 0xF0) == 0xE0) need = 3;
                else if ((c & 0xF8) == 0xF0) need = 4;
                if (cut - i < need) cut = i;   // 尾部字符还没收全
                break;
            }
        }
        if (cut == 0) return;
        writeUtf8(mBuf.substr(0, cut));
        mBuf.erase(0, cut);
    }

    void writeUtf8(const std::string& s) {
        if (s.empty()) return;
        int wl = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), NULL, 0);
        if (wl <= 0) return;
        std::wstring w((size_t)wl, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], wl);
        DWORD written = 0;
        WriteConsoleW(mH, w.c_str(), (DWORD)w.size(), &written, NULL);
    }

    HANDLE mH;
    std::string mBuf;
};

} // namespace console_utf8

// 在 main() 一开始调用一次；重复调用无害
inline void setupConsole() {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (h == INVALID_HANDLE_VALUE || !GetConsoleMode(h, &mode)) return; // 被重定向，保持原样
    static console_utf8::Utf8Buf* buf = new console_utf8::Utf8Buf(h);   // 故意不释放，避免退出顺序问题
    std::cout.rdbuf(buf);
    std::cout.setf(std::ios::unitbuf);                                   // 提示符立即显示
}
#else
inline void setupConsole() {}
#endif
