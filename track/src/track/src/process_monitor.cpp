#include "process_monitor.h"
#include "logger.h"
#include "monitor_common.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <signal.h>
#include <time.h>

// 判断 state 是否为不可恢复的死亡态：Z(僵尸)/X(已退出)。
// D(不可中断睡眠)/T(停止)/t(追踪停止) 等仍视为存活。
static bool is_dead_state(char state) {
    return state == 'Z' || state == 'X';
}

// 一次 /proc/<pid>/stat 读取同时拿到 comm 和 state，避免"先读 comm、再读 stat"
// 两次 open 之间进程退出/PID 复用的竞态。读不到 stat 视为进程已消失。
static bool read_comm_state(int pid, std::string& comm, char& state) {
    char name[64] = {0};
    uint64_t u = 0, s = 0;
    if (!read_pid_stat(pid, name, sizeof(name), u, s, nullptr, nullptr, &state)) {
        return false;
    }
    comm = name;
    return true;
}

int read_pidfile(const std::string& path) {
    if (path.empty()) return 0;
    FILE* f = fopen(path.c_str(), "r");
    if (!f) return 0;
    int pid = 0;
    if (fscanf(f, "%d", &pid) != 1) pid = 0;
    fclose(f);
    return pid;
}

int find_pid_by_comm(const std::string& comm) {
    DIR* dir = opendir("/proc");
    if (!dir) return 0;
    struct dirent* ent;
    int found = 0;
    while ((ent = readdir(dir)) != nullptr) {
        // 只处理数字目录（pid）
        if (ent->d_name[0] < '0' || ent->d_name[0] > '9') continue;
        int pid = atoi(ent->d_name);
        if (pid <= 0) continue;
        std::string actual_comm;
        char state = 0;
        if (!read_comm_state(pid, actual_comm, state)) continue;
        if (actual_comm == comm && !is_dead_state(state)) {
            found = pid;
            break;
        }
    }
    closedir(dir);
    return found;
}

ProcessState check_process(const ProcessConfig& proc, int& out_pid) {
    out_pid = 0;

    // 模式 A：有 pidfile
    if (!proc.pidfile.empty()) {
        int pid = read_pidfile(proc.pidfile);
        if (pid > 0) {
            // 先用 kill(pid, 0) 快速判断进程是否存在；再一次读 stat 同时校验
            // comm（防 PID 复用）与 state（排除僵尸）。
            if (kill(pid, 0) == 0) {
                std::string actual_comm;
                char state = 0;
                if (read_comm_state(pid, actual_comm, state) &&
                    actual_comm == proc.comm && !is_dead_state(state)) {
                    out_pid = pid;
                    return ProcessState::ALIVE;
                }
            }
        }
        // pidfile 里的 pid 不对，兜底遍历 /proc
        int found = find_pid_by_comm(proc.comm);
        if (found > 0) {
            out_pid = found;
            return ProcessState::ALIVE;
        }
        return ProcessState::DEAD;
    }

    // 模式 B：无 pidfile，直接遍历 /proc
    int found = find_pid_by_comm(proc.comm);
    if (found > 0) {
        out_pid = found;
        return ProcessState::ALIVE;
    }
    return ProcessState::DEAD;
}

int restart_process(ProcessConfig& proc, const TrackConfig& cfg) {
    // 每次重启都计数（不管之前是否"成功"拉起）
    proc.crash_count++;
    proc.last_death_ms = now_ms();

    Logger::log(LogLevel::ERROR, "process '%s' died: last_pid=%d crash_count=%d",
                proc.name.c_str(), proc.last_pid, proc.crash_count);

    // 连续崩溃达阈值，重启系统
    if (proc.crash_count >= cfg.circuit_break_threshold) {
        Logger::log(LogLevel::ERROR,
                    "'%s' crashed %d times consecutively, rebooting system...",
                    proc.name.c_str(), proc.crash_count);
        sync();
        sleep(1);
        system("reboot");
        return 0;
    }

    // 固定延迟，不做指数退避
    int delay = proc.restart_delay;

    // 执行拉起命令
    int ret = system(proc.restart_cmd.c_str());
    (void)ret;

    // 等待进程启动
    sleep(delay);

    // 验证是否拉起成功
    int new_pid = 0;
    ProcessState st = check_process(proc, new_pid);
    if (st == ProcessState::ALIVE) {
        long long now = now_ms();
        double downtime = (now - proc.last_death_ms) / 1000.0;
        proc.last_pid = new_pid;
        proc.last_restart_ms = now;
        Logger::log(LogLevel::INFO, "'%s' restarted: pid=%d downtime=%.1fs",
                    proc.name.c_str(), new_pid, downtime);
        return new_pid;
    }

    // 拉起失败（进程没起来）
    Logger::log(LogLevel::ERROR, "'%s' restart failed (crash_count=%d)",
                proc.name.c_str(), proc.crash_count);
    return 0;
}

// 进程稳定运行超过 rapid_death_window 时，重置崩溃计数
void reset_crash_count_if_stable(ProcessConfig& proc, const TrackConfig& cfg) {
    if (proc.crash_count == 0 || proc.last_restart_ms == 0) return;
    long long now = now_ms();
    if (now - proc.last_restart_ms >= (long long)cfg.rapid_death_window * 1000) {
        proc.crash_count = 0;
    }
}
