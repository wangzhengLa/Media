#include "log.h"

namespace client_conn
{
  AiLog &AiLog::getInstance()
  {
    static AiLog inst;
    return inst;
  }
}