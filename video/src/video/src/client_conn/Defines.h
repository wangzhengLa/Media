#pragma once

#include <functional>
#include <string>
#include <thread>
#include <deque>
#include "nlohmann/json.hpp"

namespace client_conn
{
    typedef std::function<void(int)> socketEventFunc;
    typedef std::function<void(const std::string)> readCallBackFunc;
} // namespace client_conn
