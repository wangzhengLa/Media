#pragma once
// 适配层：原 client_conn 的 log.h 依赖 file_operation 库提供的 fop::LogBase
// （#include "log_base.h"），ubuild 未集成该库。这里改为自包含的轻量日志，
// LOG(...) 输出到 stderr，调用签名与原版完全兼容，不引入任何外部依赖。
#include <cstdio>
#include <string>
#include <memory>
#include <mutex>

namespace client_conn
{
  class AiLog
  {
  public:
    static AiLog &getInstance();
    template <typename... Args>
    void clogLine(const char *fmt, Args... args)
    {
      fprintf(stderr, "[client_conn] ");
      fprintf(stderr, fmt, args...);
      fputc('\n', stderr);
    }
    void clear() {}
  };

#define LOGLINE AiLog::getInstance().clogLine
#define LOGCLR  AiLog::getInstance().clear
#define LOGSWITCH while (false)
#define __output(...) do { LOGLINE(__VA_ARGS__); } while (0)
#define __format(__fmt__) "[%s:%d] " __fmt__
#define LOG(__fmt__, ...) __output(__format(__fmt__), __FUNCTION__, __LINE__, ##__VA_ARGS__)
} // namespace client_conn