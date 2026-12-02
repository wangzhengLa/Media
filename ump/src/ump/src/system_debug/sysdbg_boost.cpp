#include "sysdbg_boost.h"

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <string>

#include <boost/stacktrace.hpp>

// ============================================================================
// 崩溃信号捕获器（工业级最小化实现）
//
// 设计原则：信号处理函数内只使用 async-signal-safe 原语（或 glibc 上实践安全的等价物），
// 绝不调用会分配堆内存 / 加锁的接口，以免在堆损坏时死锁。
//
//   - safe 原语：open/read/write/close/mkdir/time/_exit/
//                sigaction/sigemptyset/sigfillset/sigaltstack/
//                memcpy/strlen/strcpy/backtrace（boost 在 safe_dump_to 内部调用）
//   - 禁用的危险接口：std::string / std::ifstream / fopen / fprintf /
//                snprintf / strsignal（非 signal-safe，堆损坏时会死锁）
//   - 例外（glibc 上实践安全，但非 POSIX 保证，详见各函数注释）：stat / localtime_r / strftime
//
//   栈回溯采用双层策略（都写在同一个 .crash 文件内）：
//     ① Raw frames 段：safe_dump_to 写入栈缓冲区，再逐帧格式化为 0x... 文本。
//        仅用 backtrace()，完全不分配堆，堆损坏也不死锁，是兜底保障。
//     ② Stack trace 段：to_string() 输出可读符号（正常堆情况下设备上 cat 即可看）。
//        若 to_string 因堆损坏崩溃，① 的原始帧已落盘，配合 maps 可离线 dump_decode 还原。
//
//   同时写 /proc/self/maps 供离线 addr2line 符号化。
// ============================================================================

namespace {

const char* kCrashLogDir = "/var/log/app_crash/";

// 重入保护（双保险）：handler 内 sigfillset 已屏蔽所有信号、SA_RESETHAND 会把信号重置为
// SIG_DFL，正常不会重入；此标志仅作最后防线，若仍进入则直接 _exit 避免递归炸栈。
volatile sig_atomic_t g_in_handler = 0;

// 自建信号名表（替代 strsignal，后者非 signal-safe）
const char* signal_name(int sig) {
    switch (sig) {
        case SIGSEGV: return "SIGSEGV";
        case SIGFPE:  return "SIGFPE";
        case SIGILL:  return "SIGILL";
        case SIGBUS:  return "SIGBUS";
        case SIGABRT: return "SIGABRT";
        case SIGTRAP: return "SIGTRAP";
        case SIGSYS:  return "SIGSYS";
        default:      return "UNKNOWN";
    }
}

// 无分配的十进制整数写入（返回写入末尾指针）
char* write_uint(char* buf, size_t bufsz, unsigned long long val) {
    if (bufsz == 0) return buf;  // 防御：避免下方 buf[0]='\0' 越界（实际调用均传大 buffer）
    char tmp[32];
    int n = 0;
    if (val == 0) tmp[n++] = '0';
    while (val > 0 && n < (int)sizeof(tmp)) {
        tmp[n++] = (char)('0' + (int)(val % 10));
        val /= 10;
    }
    int i = 0;
    for (; i < n && i < (int)bufsz - 1; ++i) buf[i] = tmp[n - 1 - i];
    buf[i] = '\0';
    return buf + i;
}

// 无分配的十六进制写入（0x...）
char* write_hex(char* buf, size_t bufsz, unsigned long long val) {
    if (bufsz < 3) { if (bufsz) buf[0] = '\0'; return buf; }  // 防御：至少需 "0x\0" 三字节
    buf[0] = '0';
    buf[1] = 'x';
    char* p = buf + 2;
    char* end = buf + bufsz - 1;
    if (val == 0) {
        *p++ = '0';
    } else {
        char tmp[32];
        int n = 0;
        while (val > 0 && n < (int)sizeof(tmp)) {
            int d = (int)(val & 0xF);
            tmp[n++] = (char)((d < 10) ? ('0' + d) : ('a' + d - 10));
            val >>= 4;
        }
        for (int i = n - 1; i >= 0 && p < end; --i) *p++ = tmp[i];
    }
    *p = '\0';
    return p;
}

// 读进程名（signal-safe：open/read）。优先 /proc/self/cmdline，降级 /proc/self/comm。
ssize_t read_proc_name(char* buf, size_t bufsz) {
    // 方案1: /proc/self/cmdline
    int fd = open("/proc/self/cmdline", O_RDONLY);
    if (fd >= 0) {
        ssize_t n = read(fd, buf, bufsz - 1);
        close(fd);
        if (n > 0) {
            for (ssize_t i = 0; i < n; ++i) {
                if (buf[i] == '\0') { n = i; break; }
            }
            buf[n] = '\0';
            // 提取 basename
            const char* base = buf;
            for (ssize_t i = n - 1; i >= 0; --i) {
                if (buf[i] == '/') { base = buf + i + 1; break; }
            }
            if (base != buf) memmove(buf, base, (size_t)(n - (base - buf)) + 1);
            return (ssize_t)strlen(buf);
        }
    }
    // 方案2: /proc/self/comm 兜底
    fd = open("/proc/self/comm", O_RDONLY);
    if (fd < 0) { buf[0] = '\0'; return 0; }
    ssize_t n = read(fd, buf, bufsz - 1);
    close(fd);
    if (n <= 0) { buf[0] = '\0'; return 0; }
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) --n;
    buf[n] = '\0';
    return n;
}

// 注：stat() 不在 POSIX async-signal-safe 列表，但 glibc 上是纯 syscall 包装、不分配堆，
// 实践中安全。属"可读性 vs 严格信号安全"的已知权衡（依赖 glibc 实现，非 POSIX 保证）。
int dir_writable(const char* dir) {
    struct stat st;
    if (stat(dir, &st) != 0) return 0;
    if (!S_ISDIR(st.st_mode)) return 0;
    return (st.st_mode & S_IWUSR) ? 1 : 0;
}

// 生成崩溃日志路径：优先 /var/log/app_crash，不可写降级 /tmp
// ext 为扩展名，目前仅 ".crash"
void make_crash_path(char* buf, size_t bufsz, const char* ext) {
    const char* dir = dir_writable(kCrashLogDir) ? kCrashLogDir : "/tmp/";

    char name[128] = {0};
    read_proc_name(name, sizeof(name));
    if (name[0] == '\0') strcpy(name, "unknown");

    pid_t pid = getpid();  // signal-safe
    char pid_buf[16] = {0};
    write_uint(pid_buf, sizeof(pid_buf), (unsigned long long)pid);

    // 注：localtime_r/strftime 非 POSIX async-signal-safe（glibc 首次 tzset 除外，不分配堆），
    // 实践中安全，属已知权衡（依赖 glibc 实现，非 POSIX 保证）。
    time_t now = time(nullptr);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    char time_buf[32] = {0};
    strftime(time_buf, sizeof(time_buf), "%Y%m%d_%H%M%S", &tm_now);

    size_t pos = 0;
    const char* parts[] = {dir, name, "_", pid_buf, "_", time_buf, ext};
    for (int i = 0; i < 7 && pos < bufsz - 1; ++i) {
        size_t plen = strlen(parts[i]);
        if (pos + plen >= bufsz) break;
        memcpy(buf + pos, parts[i], plen);
        pos += plen;
    }
    buf[pos] = '\0';
}

// 把 /proc/self/maps 写入 fd（供离线符号化）
void dump_maps(int fd) {
    int mfd = open("/proc/self/maps", O_RDONLY);
    if (mfd < 0) return;
    char buf[4096];
    ssize_t n;
    while ((n = read(mfd, buf, sizeof(buf))) > 0) {
        ssize_t w = 0;
        while (w < n) {
            ssize_t k = write(fd, buf + w, (size_t)(n - w));
            if (k <= 0) break;
            w += k;
        }
    }
    close(mfd);
}

// 写入崩溃日志：.crash 内含 maps + Raw frames（signal-safe 文本兜底）+ 可读栈。
void write_crash_log(int sig, siginfo_t* info) {
    char path[256];
    make_crash_path(path, sizeof(path), ".crash");

    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        const char* msg = "[CRASH] failed to open log file\n";
        write(STDERR_FILENO, msg, strlen(msg));
        return;
    }

    char line[512];
    char* p;

    // ---- 头部 ----
    write(fd, "===== CRASH REPORT =====\n", 25);

    // Signal
    p = line;
    memcpy(p, "Signal: ", 8); p += 8;
    const char* sname = signal_name(sig);
    size_t sl = strlen(sname);
    memcpy(p, sname, sl); p += sl;
    *p++ = ' '; *p++ = '(';
    p = write_uint(p, (size_t)(line + sizeof(line) - p), (unsigned long long)sig);
    *p++ = ')'; *p++ = '\n';
    write(fd, line, (size_t)(p - line));

    // 故障地址（仅 SIGSEGV/SIGBUS/SIGFPE/SIGILL 有意义，其余为 0）
    p = line;
    memcpy(p, "Fault address: ", 15); p += 15;
    unsigned long long addr = info ? (unsigned long long)info->si_addr : 0;
    p = write_hex(p, (size_t)(line + sizeof(line) - p), addr);
    *p++ = '\n';
    write(fd, line, (size_t)(p - line));

    // 进程名
    char name[128] = {0};
    read_proc_name(name, sizeof(name));
    p = line;
    memcpy(p, "Process: ", 9); p += 9;
    size_t nl = strlen(name);
    memcpy(p, name, nl); p += nl;
    *p++ = '\n';
    write(fd, line, (size_t)(p - line));

    // 时间（localtime_r/strftime 非 POSIX signal-safe，依赖 glibc，见上方说明）
    time_t now = time(nullptr);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    char time_buf[64] = {0};
    strftime(time_buf, sizeof(time_buf), "%Y-%m-%d %H:%M:%S\n", &tm_now);
    write(fd, time_buf, strlen(time_buf));

    // ---- 内存映射（离线符号化用，配合下方 Raw frames 解码）----
    write(fd, "===== /proc/self/maps =====\n", 28);
    dump_maps(fd);

    // ---- 原始帧地址（signal-safe 文本，供 dump_decode 离线解码）----
    // 用 safe_dump_to 写入栈上缓冲区（纯 backtrace，不分配堆），再逐帧格式化为 0x... 文本。
    // 即使下面的 to_string 因堆损坏崩溃，本节已落盘，配合上方 maps 即可离线还原完整栈。
    write(fd, "\n===== Raw frames =====\n", 24);
    {
        const void* frames[129];  // 128 帧 + 1 个终止 0
        std::size_t total = boost::stacktrace::safe_dump_to(frames, sizeof(frames));
        char hexbuf[32];
        for (std::size_t i = 0; i < total && frames[i] != nullptr; ++i) {
            char* end = write_hex(hexbuf, sizeof(hexbuf),
                                  (unsigned long long)(uintptr_t)frames[i]);
            write(fd, hexbuf, (size_t)(end - hexbuf));
            write(fd, "\n", 1);
        }
    }

    // ---- 调用栈 ----
    // 可读符号（to_string 非 signal-safe，堆损坏时可能失败；原始帧已由上方 Raw frames 兜底）。
    write(fd, "\nStack trace:\n", 14);
    boost::stacktrace::stacktrace st(0, 64);  // 捕获最近 64 帧
    std::string stack_str = boost::stacktrace::to_string(st);
    write(fd, stack_str.c_str(), stack_str.size());

    close(fd);

    // stderr 提示
    const char* ok = "[CRASH] log saved to: ";
    write(STDERR_FILENO, ok, strlen(ok));
    write(STDERR_FILENO, path, strlen(path));
    write(STDERR_FILENO, "\n", 1);
}

// 信号处理函数（sa_sigaction 形式，拿 siginfo_t 取 si_addr；ucontext 暂未解析寄存器上下文）
void signal_handler(int sig, siginfo_t* info, void* /*ucontext*/) {
    // 重入保护（双保险，详见 g_in_handler 定义处）
    if (g_in_handler) {
        _exit(128 + sig);
    }
    g_in_handler = 1;

    write_crash_log(sig, info);

    // 日志已写完，直接退出（不需要 core dump）
    _exit(128 + sig);
}

// 为主线程设备用信号栈。sigaltstack 是每线程属性，仅在 register_crash_handler
// 调用线程上设置。备用栈需足够大（256KB），handler 跑在上面还会调 to_string
// （经 libbacktrace 递归展开），默认 SIGSTKSZ(8KB) 容易被撑爆。
#ifndef CRASH_ALT_STACK_SIZE
#define CRASH_ALT_STACK_SIZE (256 * 1024)
#endif
void setup_thread_altstack() {
    stack_t alt;
    alt.ss_sp = malloc(CRASH_ALT_STACK_SIZE);
    alt.ss_size = CRASH_ALT_STACK_SIZE;
    alt.ss_flags = 0;
    if (alt.ss_sp == nullptr) return;
    if (sigaltstack(&alt, nullptr) == -1) {
        free(alt.ss_sp);
    }
}

}  // namespace

extern "C" void register_crash_handler() {
    // 1. 注册时预建日志目录（handler 内不建目录，减少 signal-unsafe 操作）
    mkdir(kCrashLogDir, 0755);

    // 2. 为主线程设备用信号栈
    setup_thread_altstack();

    // 3. 注册崩溃信号
    struct sigaction sa;
    sigfillset(&sa.sa_mask);  // handler 执行期间屏蔽所有信号，防嵌套
    sa.sa_flags = SA_RESETHAND | SA_SIGINFO | SA_ONSTACK;  // 注意：不使用 SA_NODEFER
    sa.sa_sigaction = signal_handler;

    const int sigs[] = {SIGSEGV, SIGFPE, SIGILL, SIGBUS, SIGABRT, SIGTRAP, SIGSYS};
    for (size_t i = 0; i < sizeof(sigs) / sizeof(sigs[0]); ++i) {
        sigaction(sigs[i], &sa, nullptr);
    }
}
