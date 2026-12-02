// ============================================================================
// dump_decode —— 还原崩溃日志中的原始栈帧
//
// 用法:
//   dump_decode <file.crash> <unstripped_dir> [addr2line_path]
//
//   .crash        : 崩溃日志（含 Raw frames + /proc/self/maps，自动提取）
//   unstripped_dir: 未 strip 二进制目录（通常是 build/ 目录，按文件名匹配 maps 里的库）
//   addr2line_path: 可选，交叉 addr2line，默认 aarch64-linux-gnu-addr2line
//
// 原理:
//   .crash 里存的是崩溃进程运行时的**绝对虚拟地址**。
//   要还原符号:
//     1) 从 maps 找到地址归属的库及加载基址;
//     2) ET_EXEC(非PIE): 直接用绝对地址; ET_DYN(共享库/PIE): 偏移=地址-基址;
//     3) 先用 addr2line 查调试信息（函数名+文件:行号）;
//        若解不出（strip 过的库），回退到 nm -D 查动态符号表（导出函数名）。
//   解码在主机上完成，用的是主机 build/ 目录的未 strip 二进制，
//   与设备上 strip 过的运行时二进制无关。
// ============================================================================

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>
#include <algorithm>
#include <fstream>
#include <sstream>

// ---- maps 解析 ----
struct MapEntry {
    uint64_t start;
    uint64_t end;
    std::string path;
    std::string name;   // basename
};

static std::string basename_of(const std::string& path) {
    size_t pos = path.find_last_of('/');
    return (pos == std::string::npos) ? path : path.substr(pos + 1);
}

static bool parse_maps_line(const std::string& line, MapEntry& out) {
    size_t dash = line.find('-');
    size_t sp = line.find(' ');
    if (dash == std::string::npos || sp == std::string::npos || dash > sp) return false;

    out.start = strtoull(line.substr(0, dash).c_str(), nullptr, 16);
    out.end = strtoull(line.substr(dash + 1, sp - dash - 1).c_str(), nullptr, 16);

    size_t p1 = line.find_first_not_of(' ', sp);
    if (p1 == std::string::npos) return false;
    size_t p2 = line.find(' ', p1);
    std::string perms = line.substr(p1, p2 - p1);
    if (perms.size() < 3 || perms[2] != 'x') return false;

    size_t inode_end = line.find_last_of(' ');
    if (inode_end == std::string::npos) return false;
    out.path = line.substr(inode_end + 1);
    if (out.path.empty() || out.path[0] == '[') return false;

    out.name = basename_of(out.path);
    return true;
}

static std::vector<MapEntry> parse_maps_lines(const std::vector<std::string>& lines) {
    std::vector<MapEntry> entries;
    for (const auto& line : lines) {
        MapEntry e;
        if (parse_maps_line(line, e)) entries.push_back(e);
    }
    std::sort(entries.begin(), entries.end(),
              [](const MapEntry& a, const MapEntry& b) { return a.start < b.start; });
    return entries;
}

// 二分查找地址归属的库
static const MapEntry* find_lib(const std::vector<MapEntry>& maps, uint64_t addr) {
    int lo = 0, hi = (int)maps.size() - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (addr < maps[mid].start) hi = mid - 1;
        else if (addr >= maps[mid].end) lo = mid + 1;
        else return &maps[mid];
    }
    return nullptr;
}

// ---- 从 .crash 文件提取特定段落 ----
// 返回 marker 之后、下一个 "=====" 行之前的所有行
static std::vector<std::string> extract_section(const std::vector<std::string>& lines,
                                                const std::string& marker) {
    std::vector<std::string> result;
    bool in_section = false;
    for (const auto& line : lines) {
        if (!in_section) {
            if (line.find(marker) != std::string::npos) in_section = true;
            continue;
        }
        if (line.find("=====") != std::string::npos) break;
        result.push_back(line);
    }
    return result;
}

// 解析 "Raw frames" 段：每行一个 0x... 地址
static std::vector<uint64_t> parse_raw_frames(const std::vector<std::string>& lines) {
    std::vector<uint64_t> addrs;
    for (const auto& line : lines) {
        if (line.size() < 3 || line[0] != '0' || (line[1] != 'x' && line[1] != 'X')) continue;
        uint64_t a = strtoull(line.c_str(), nullptr, 16);
        if (a != 0) addrs.push_back(a);
    }
    return addrs;
}

// ---- 工具函数 ----
static std::string find_unstripped(const std::string& dir, const std::string& name) {
    std::string path = dir;
    if (!path.empty() && path.back() != '/') path += '/';
    path += name;
    std::ifstream f(path);
    if (f) return path;
    return path;
}

// 读取 ELF e_type: 2=ET_EXEC(非PIE), 3=ET_DYN(共享库/PIE)
static int elf_type(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return 0;
    unsigned char ehdr[20];
    f.read(reinterpret_cast<char*>(ehdr), sizeof(ehdr));
    if (f.gcount() < 20) return 0;
    if (ehdr[0] != 0x7f || ehdr[1] != 'E' || ehdr[2] != 'L' || ehdr[3] != 'F') return 0;
    return ehdr[16] | (ehdr[17] << 8);
}

// 运行 addr2line，返回 {函数名, 文件:行号}
struct Addr2LineResult {
    std::string func;
    std::string loc;
};

static Addr2LineResult run_addr2line(const std::string& addr2line,
                                     const std::string& binary, uint64_t addr) {
    Addr2LineResult r;
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "%s -e %s -f -C 0x%lx 2>/dev/null",
             addr2line.c_str(), binary.c_str(), (unsigned long)addr);
    FILE* pipe = popen(cmd, "r");
    if (!pipe) { r.func = "[addr2line failed]"; return r; }
    char buf[1024];
    if (fgets(buf, sizeof(buf), pipe)) {
        r.func = buf;
        while (!r.func.empty() && (r.func.back() == '\n' || r.func.back() == '\r'))
            r.func.pop_back();
    }
    if (fgets(buf, sizeof(buf), pipe)) {
        r.loc = buf;
        while (!r.loc.empty() && (r.loc.back() == '\n' || r.loc.back() == '\r'))
            r.loc.pop_back();
    }
    pclose(pipe);
    return r;
}

// 用 nm -D 查动态符号表，找 offset 之前最近的导出符号（strip 过的库的回退方案）
static std::string find_dyn_symbol(const std::string& binary, uint64_t offset) {
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "nm -D --defined-only %s 2>/dev/null", binary.c_str());
    FILE* pipe = popen(cmd, "r");
    if (!pipe) return "";

    char buf[1024];
    std::string best_sym;
    uint64_t best_addr = 0;
    while (fgets(buf, sizeof(buf), pipe)) {
        char* end = nullptr;
        uint64_t sym_addr = strtoull(buf, &end, 16);
        if (sym_addr == 0 || end == buf) continue;
        if (sym_addr > offset) continue;
        if (sym_addr >= best_addr) {
            best_addr = sym_addr;
            while (*end == ' ' || *end == '\t') ++end;
            if (*end) ++end;
            while (*end == ' ' || *end == '\t') ++end;
            best_sym = end;
            while (!best_sym.empty() && (best_sym.back() == '\n' || best_sym.back() == '\r'))
                best_sym.pop_back();
        }
    }
    pclose(pipe);

    if (best_sym.empty()) return "";
    char result[256];
    snprintf(result, sizeof(result), "%s+0x%lx", best_sym.c_str(),
             (unsigned long)(offset - best_addr));
    return result;
}

// 读文件所有行
static std::vector<std::string> read_lines(const std::string& file) {
    std::vector<std::string> lines;
    std::ifstream f(file);
    if (!f) {
        fprintf(stderr, "[ERROR] 无法打开文件: %s\n", file.c_str());
        return lines;
    }
    std::string line;
    while (std::getline(f, line)) lines.push_back(line);
    return lines;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr,
            "用法: %s <file.crash> <unstripped_dir> [addr2line]\n"
            "\n"
            "  .crash        : 崩溃日志（含 Raw frames + maps，自动提取）\n"
            "  unstripped_dir: 未 strip 二进制目录（通常是 build/ 目录）\n"
            "  addr2line     : 可选，默认 aarch64-linux-gnu-addr2line\n",
            argv[0]);
        return 1;
    }

    std::string crash_file = argv[1];
    std::string unstripped_dir = argv[2];
    std::string addr2line = (argc >= 4) ? argv[3] : "aarch64-linux-gnu-addr2line";

    auto lines = read_lines(crash_file);
    if (lines.empty()) return 1;

    auto frame_lines = extract_section(lines, "Raw frames");
    auto map_lines = extract_section(lines, "/proc/self/maps");

    auto addrs = parse_raw_frames(frame_lines);
    auto maps = parse_maps_lines(map_lines);

    if (maps.empty()) { fprintf(stderr, "[ERROR] 未找到 maps 段\n"); return 1; }
    if (addrs.empty()) { fprintf(stderr, "[ERROR] 未找到 Raw frames 段\n"); return 1; }

    printf("===== 解码: %s =====\n", crash_file.c_str());
    printf("共 %zu 帧，maps 可执行段 %zu 条\n\n", addrs.size(), maps.size());

    for (size_t i = 0; i < addrs.size(); ++i) {
        uint64_t addr = addrs[i];
        const MapEntry* lib = find_lib(maps, addr);

        printf("%2zu# 0x%016lx  ", i, addr);

        if (!lib) {
            printf("[未匹配到任何库]\n");
            continue;
        }

        std::string unstripped = find_unstripped(unstripped_dir, lib->name);

        std::ifstream bf(unstripped);
        if (!bf) {
            printf("%s+0x%lx  [无此文件: %s]\n", lib->name.c_str(),
                   (unsigned long)(addr - lib->start), unstripped.c_str());
            continue;
        }

        int etype = elf_type(unstripped);
        uint64_t a2l_addr = (etype == 2) ? addr : (addr - lib->start);

        Addr2LineResult r = run_addr2line(addr2line, unstripped, a2l_addr);

        std::string display;
        if (r.func != "??") {
            display = r.func;
            if (r.loc != "??:0" && r.loc != "??:?") {
                display += " at " + r.loc;
            }
        } else {
            std::string dyn = find_dyn_symbol(unstripped, a2l_addr);
            display = dyn.empty() ? "??" : dyn;
        }

        printf("%s+0x%lx  %s\n", lib->name.c_str(),
               (unsigned long)(addr - lib->start), display.c_str());
    }

    return 0;
}
