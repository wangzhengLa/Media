#ifndef LOGGER_H
#define LOGGER_H

#include <iostream>
#include <sstream>
#include <string>
#include <utility>

class Logger {
public:
    enum Level {
        DEBUG = 0,
        INFO = 1,
        WARNING = 2,
        ERROR = 3
    };

    static void setLevel(Level level) {
        current_level_ = level;
    }

    static Level getLevel() {
        return current_level_;
    }

    template <typename... Args>
    static void debug(Args&&... args) {
        if (current_level_ <= DEBUG) {
            log("[DEBUG]", std::forward<Args>(args)...);
        }
    }

    template <typename... Args>
    static void info(Args&&... args) {
        if (current_level_ <= INFO) {
            log("[INFO]", std::forward<Args>(args)...);
        }
    }

    template <typename... Args>
    static void warning(Args&&... args) {
        if (current_level_ <= WARNING) {
            log("[WARNING]", std::forward<Args>(args)...);
        }
    }

    template <typename... Args>
    static void error(Args&&... args) {
        if (current_level_ <= ERROR) {
            log("[ERROR]", std::forward<Args>(args)...);
        }
    }

private:
    static Level current_level_;

    template <typename... Args>
    static void log(const std::string& prefix, Args&&... args) {
        std::ostringstream oss;
        oss << prefix << " ";
        ((oss << args << " "), ...);
        std::cout << oss.str() << std::endl;
    }
};

#ifdef NDEBUG
    #define LOG_DEBUG(...)
    #define LOG_INFO(...)
    #define LOG_WARNING(...) Logger::warning(__VA_ARGS__)
    #define LOG_ERROR(...) Logger::error(__VA_ARGS__)
#else
    #define LOG_DEBUG(...) Logger::debug(__VA_ARGS__)
    #define LOG_INFO(...) Logger::info(__VA_ARGS__)
    #define LOG_WARNING(...) Logger::warning(__VA_ARGS__)
    #define LOG_ERROR(...) Logger::error(__VA_ARGS__)
#endif

#endif  // LOGGER_H
