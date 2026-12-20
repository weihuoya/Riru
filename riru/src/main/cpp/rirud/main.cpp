#define LOG_TAG "RiruDaemon"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/system_properties.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "config.h"
#include "logging.h"

namespace {

constexpr uint32_t ACTION_WRITE_STATUS = 2;
constexpr uint32_t ACTION_READ_NATIVE_BRIDGE = 3;
constexpr uint32_t ACTION_READ_FILE = 4;
constexpr uint32_t ACTION_READ_DIR = 5;
constexpr uint32_t ACTION_READ_MAGISK_TMPFS_PATH = 6;
constexpr uint32_t ACTION_READ_MODULES = 7;

constexpr const char *kRirudName = "rirud";
constexpr const char *kRiruLoader = "libriruloader.so";
constexpr const char *kSelinuxZygoteContext = "u:r:zygote:s0";
constexpr const char *kNativeBridgeProp = "ro.dalvik.vm.native.bridge";

enum class Locale {
    En,
    ZhCn,
    ZhTw,
};

Locale g_locale = Locale::En;

const char *status_app_process() {
    switch (g_locale) {
        case Locale::ZhCn: return "🤔 app_process 已运行";
        case Locale::ZhTw: return "🤔 app_process 已執行";
        default: return "🤔 app_process launched";
    }
}

const char *status_zygote_dead() {
    switch (g_locale) {
        case Locale::ZhCn: return "Zygote 似乎死了，等待重新启动……";
        case Locale::ZhTw: return "Zygote 似乎死了，等待重新啟動……";
        default: return "Zygote is probably dead, waiting for restart…";
    }
}

const char *status_not_loaded() {
    switch (g_locale) {
        case Locale::ZhCn: return "⚠️ Riru 未被加载，原因未知。";
        case Locale::ZhTw: return "⚠️ Riru 未被載入，原因未知。";
        default: return "⚠️ Riru is not loaded and the reason in unknown.";
    }
}

const char *status_bad_prop() {
    switch (g_locale) {
        case Locale::ZhCn:
            return "⚠️ 系统属性错误。请不要使用“优化”模块，因为通过修改属性来优化非常值得怀疑。";
        case Locale::ZhTw:
            return "⚠️ 系統屬性錯誤。請不要使用“最佳化”模組，因為透過修改屬性來最佳化非常值得懷疑。";
        default:
            return "⚠️ System property is wrong. Please don't use \"optimize\" modules since it's very questionable to optimize by changing properties.";
    }
}

const char *status_empty() {
    switch (g_locale) {
        case Locale::ZhCn: return "无";
        case Locale::ZhTw: return "無";
        default: return "none";
    }
}

const char *status_loaded_format() {
    switch (g_locale) {
        case Locale::ZhCn: return "😋 Riru 正常工作中。已载入 %zu 个模块 %s。";
        case Locale::ZhTw: return "😋 Riru 正常工作中。已載入 %zu 個模組 %s。";
        default: return "😋 Riru is working normally. Loaded %zu modules, %s.";
    }
}

pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

std::string g_magisk_path;
std::string g_original_bridge = "0";
std::string g_riru_loader = kRiruLoader;
std::string g_dev_random;
bool g_no_auto_restart = false;
bool g_selinux_enabled = false;
bool g_has32 = false;
bool g_has64 = false;
bool g_allow_restart = true;
bool g_server_wanted = true;
int g_listen_fd = -1;

std::set<pid_t> g_loaded_zygotes;
std::set<pid_t> g_private_peers;
std::set<std::string> g_loaded_modules;

bool read_full(int fd, void *buf, size_t len) {
    auto *ptr = static_cast<uint8_t *>(buf);
    while (len > 0) {
        auto n = read(fd, ptr, len);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        ptr += n;
        len -= static_cast<size_t>(n);
    }
    return true;
}

bool write_full(int fd, const void *buf, size_t len) {
    const auto *ptr = static_cast<const uint8_t *>(buf);
    while (len > 0) {
        auto n = write(fd, ptr, len);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        ptr += n;
        len -= static_cast<size_t>(n);
    }
    return true;
}

bool read_u32(int fd, uint32_t &value) {
    uint8_t buf[4];
    if (!read_full(fd, buf, sizeof(buf))) return false;
    value = static_cast<uint32_t>(buf[0]) |
            (static_cast<uint32_t>(buf[1]) << 8) |
            (static_cast<uint32_t>(buf[2]) << 16) |
            (static_cast<uint32_t>(buf[3]) << 24);
    return true;
}

bool write_u32(int fd, uint32_t value) {
    uint8_t buf[4] = {
            static_cast<uint8_t>(value & 0xff),
            static_cast<uint8_t>((value >> 8) & 0xff),
            static_cast<uint8_t>((value >> 16) & 0xff),
            static_cast<uint8_t>((value >> 24) & 0xff),
    };
    return write_full(fd, buf, sizeof(buf));
}

bool read_i32(int fd, int32_t &value) {
    uint32_t raw;
    if (!read_u32(fd, raw)) return false;
    value = static_cast<int32_t>(raw);
    return true;
}

bool write_i32(int fd, int32_t value) {
    return write_u32(fd, static_cast<uint32_t>(value));
}

bool read_bool(int fd, bool &value) {
    uint8_t b;
    if (!read_full(fd, &b, 1)) return false;
    value = b != 0;
    return true;
}

bool read_string(int fd, std::string &value) {
    uint32_t len;
    if (!read_u32(fd, len) || len > 1024 * 1024) return false;
    value.resize(len);
    return len == 0 || read_full(fd, value.data(), len);
}

bool write_string(int fd, std::string_view value) {
    return write_u32(fd, static_cast<uint32_t>(value.size())) &&
           (value.empty() || write_full(fd, value.data(), value.size()));
}

void trim_string(std::string &s) {
    while (!s.empty() && (s.back() == '\0' || s.back() == '\n' || s.back() == '\r' ||
                          s.back() == ' ' || s.back() == '\t')) {
        s.pop_back();
    }
    size_t start = 0;
    while (start < s.size() && (s[start] == '\0' || s[start] == '\n' || s[start] == '\r' ||
                                s[start] == ' ' || s[start] == '\t')) {
        start++;
    }
    if (start > 0) s.erase(0, start);
}

bool read_small_file(const std::string &path, std::string &out, size_t max_len = 65536) {
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    out.clear();
    char buf[4096];
    while (out.size() < max_len) {
        auto n = read(fd, buf, std::min(sizeof(buf), max_len - out.size()));
        if (n < 0) {
            if (errno == EINTR) continue;
            close(fd);
            return false;
        }
        if (n == 0) break;
        out.append(buf, static_cast<size_t>(n));
    }
    close(fd);
    return true;
}

bool path_exists(const std::string &path) {
    return access(path.c_str(), F_OK) == 0;
}

bool mkdir_p(const std::string &path) {
    if (path.empty()) return false;
    std::string current;
    size_t pos = 0;
    if (path[0] == '/') {
        current = "/";
        pos = 1;
    }
    while (pos < path.size()) {
        auto next = path.find('/', pos);
        std::string part = path.substr(pos, next == std::string::npos ? std::string::npos : next - pos);
        if (!part.empty()) {
            if (current.size() > 1 || (current.size() == 1 && current[0] != '/')) current += '/';
            current += part;
            if (mkdir(current.c_str(), 0755) != 0 && errno != EEXIST) return false;
        }
        if (next == std::string::npos) break;
        pos = next + 1;
    }
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool write_file(const std::string &path, std::string_view content, mode_t mode = 0644) {
    int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, mode);
    if (fd < 0) return false;
    bool ok = content.empty() || write_full(fd, content.data(), content.size());
    if (close(fd) != 0) ok = false;
    return ok;
}

bool write_to_file(const std::string &dir, const std::string &name, const std::string &content) {
    if (!mkdir_p(dir)) return false;
    return write_file(dir + "/" + name, content);
}

std::string read_proc_comm(pid_t pid) {
    std::string comm;
    if (!read_small_file("/proc/" + std::to_string(pid) + "/comm", comm, 128)) return {};
    trim_string(comm);
    return comm;
}

std::string read_proc_context(pid_t pid) {
    std::string context;
    if (!read_small_file("/proc/" + std::to_string(pid) + "/attr/current", context, 256)) return {};
    trim_string(context);
    return context;
}

bool detect_selinux_enabled() {
    struct stat st{};
    return stat("/sys/fs/selinux/enforce", &st) == 0;
}

void set_socket_create_context() {
    if (!g_selinux_enabled) return;
    int fd = open("/proc/thread-self/attr/sockcreate", O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        char path[64];
        snprintf(path, sizeof(path), "/proc/self/task/%ld/attr/sockcreate",
                 static_cast<long>(syscall(SYS_gettid)));
        fd = open(path, O_RDWR | O_CLOEXEC);
    }
    if (fd < 0) {
        LOGW("Failed to open sockcreate: %s", strerror(errno));
        return;
    }
    const char context[] = "u:r:zygote:s0";
    auto n = write(fd, context, sizeof(context));
    close(fd);
    if (n < 0) {
        LOGW("Failed to set socket context: %s", strerror(errno));
    } else {
        LOGI("Set socket context to u:r:zygote:s0");
    }
}

void protect_oom() {
    if (getuid() != 0) return;
    int fd = open("/proc/self/oom_score_adj", O_WRONLY | O_CLOEXEC);
    if (fd < 0) return;
    const char value[] = "-900";
    write_full(fd, value, sizeof(value) - 1);
    close(fd);
}

bool read_property(const char *key, std::string &value) {
    char buf[PROP_VALUE_MAX + 1]{};
    int len = __system_property_get(key, buf);
    if (len <= 0) {
        value.clear();
        return false;
    }
    value.assign(buf, static_cast<size_t>(len));
    return true;
}

Locale detect_locale() {
    std::string locale;
    read_property("persist.sys.locale", locale);
    if (locale.empty()) {
        std::string language;
        std::string country;
        read_property("persist.sys.language", language);
        read_property("persist.sys.country", country);
        if (!language.empty()) {
            locale = language;
            if (!country.empty()) locale += "-" + country;
        }
    }
    if (locale.empty()) read_property("ro.product.locale", locale);
    if (locale.empty()) {
        std::string language;
        std::string region;
        read_property("ro.product.locale.language", language);
        read_property("ro.product.locale.region", region);
        locale = (language.empty() ? "en" : language) + "-" + (region.empty() ? "US" : region);
    }
    std::string lower = locale;
    for (auto &c : lower) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    if (lower.rfind("zh", 0) == 0) {
        if (lower.find("tw") != std::string::npos || lower.find("hk") != std::string::npos ||
            lower.find("mo") != std::string::npos || lower.find("hant") != std::string::npos) {
            return Locale::ZhTw;
        }
        return Locale::ZhCn;
    }
    return Locale::En;
}

bool abilist_has(bool is64) {
    std::string value;
    if (read_property(is64 ? "ro.product.cpu.abilist64" : "ro.product.cpu.abilist32", value) &&
        !value.empty()) {
        return true;
    }
    if (read_property("ro.product.cpu.abilist", value) && !value.empty()) {
        size_t start = 0;
        while (start < value.size()) {
            auto comma = value.find(',', start);
            auto abi = value.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
            bool abi_is64 = abi.find("64") != std::string::npos;
            if (abi_is64 == is64) return true;
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
    }
    return path_exists(is64 ? "/proc/1/root/system/lib64/libriruloader.so"
                            : "/proc/1/root/system/lib/libriruloader.so");
}

std::string get_dev_random() {
    if (!g_dev_random.empty()) return g_dev_random;
    std::string content;
    if (read_small_file("/data/adb/riru/dev_random", content, 128)) {
        trim_string(content);
        if (!content.empty()) {
            g_dev_random = content;
            LOGI("Read dev random %s", g_dev_random.c_str());
            return g_dev_random;
        }
    }

    mkdir_p("/data/adb/riru");
    constexpr char chars[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    uint8_t random[7]{};
    bool random_ok = false;
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        random_ok = read_full(fd, random, sizeof(random));
        close(fd);
    }
    if (!random_ok) {
        unsigned seed = static_cast<unsigned>(time(nullptr) ^ getpid());
        srand(seed);
        for (auto &byte : random) byte = static_cast<uint8_t>(rand());
    }
    std::string result;
    result.reserve(sizeof(random));
    for (auto byte : random) result += chars[byte % (sizeof(chars) - 1)];
    write_file("/data/adb/riru/dev_random", result);
    g_dev_random = result;
    LOGI("Generated dev random %s", g_dev_random.c_str());
    return g_dev_random;
}

bool delete_dir_recursive(const std::string &path) {
    struct stat st{};
    if (lstat(path.c_str(), &st) != 0) return false;
    if (!S_ISDIR(st.st_mode)) return unlink(path.c_str()) == 0;

    DIR *dir = opendir(path.c_str());
    bool result = dir != nullptr;
    if (dir) {
        struct dirent *entry;
        while ((entry = readdir(dir)) != nullptr) {
            if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
            if (!delete_dir_recursive(path + "/" + entry->d_name)) result = false;
        }
        closedir(dir);
    }
    if (rmdir(path.c_str()) != 0) result = false;
    return result;
}

void delete_dev_folder() {
    std::string random = get_dev_random();
    if (random.empty()) return;
    for (const auto *prefix : {"/dev/riru_", "/dev/riru64_"}) {
        std::string path = std::string(prefix) + random;
        LOGI("Attempt to delete %s...", path.c_str());
        if (!delete_dir_recursive(path)) {
            struct timespec ts{};
            clock_gettime(CLOCK_REALTIME, &ts);
            std::string renamed = path + "_" + std::to_string(static_cast<long long>(ts.tv_sec) * 1000 +
                                                              ts.tv_nsec / 1000000);
            if (rename(path.c_str(), renamed.c_str()) != 0) {
                LOGW("Failed to rename %s: %s", path.c_str(), strerror(errno));
            }
        } else {
            LOGI("Deleted %s", path.c_str());
        }
    }
}

void write_module_prop_status(const std::string &status) {
    std::string content;
    if (!read_small_file("module.prop", content)) return;
    if (content.empty()) return;

    std::string output;
    output.reserve(content.size() + status.size() + 32);
    size_t start = 0;
    constexpr std::string_view kDescriptionPrefix = "description=";
    while (start < content.size()) {
        auto newline = content.find('\n', start);
        std::string line = content.substr(start, newline == std::string::npos ? std::string::npos
                                                                              : newline - start);
        if (line.compare(0, kDescriptionPrefix.size(), kDescriptionPrefix) == 0) {
            size_t rest = kDescriptionPrefix.size();
            if (rest < line.size() && line[rest] == '[') {
                auto close = line.find(']', rest + 1);
                if (close != std::string::npos) {
                    rest = close + 1;
                    while (rest < line.size() && (line[rest] == ' ' || line[rest] == '\t')) rest++;
                }
            }
            output += "description=[ ";
            output += status;
            output += " ] ";
            output += line.substr(rest);
        } else {
            output += line;
        }
        if (newline != std::string::npos) {
            output += '\n';
            start = newline + 1;
        } else {
            break;
        }
    }

    const std::string tmp = "module.prop.tmp";
    if (!write_file(tmp, output)) {
        LOGW("fail to write status: %s", strerror(errno));
        return;
    }
    if (rename(tmp.c_str(), "module.prop") != 0) {
        LOGE("failed to replace module.prop: %s", strerror(errno));
        unlink(tmp.c_str());
    }
}

void write_status_loaded() {
    std::string modules;
    size_t count;
    {
        pthread_mutex_lock(&g_lock);
        count = g_loaded_modules.size();
        for (const auto &module : g_loaded_modules) {
            if (!modules.empty()) modules += ", ";
            modules += module;
        }
        pthread_mutex_unlock(&g_lock);
    }
    if (modules.empty()) modules = status_empty();
    char status[512];
    snprintf(status, sizeof(status), status_loaded_format(), count, modules.c_str());
    write_module_prop_status(status);
}

bool exec_resetprop(const std::string &key, const std::string &value) {
    pid_t pid = fork();
    if (pid < 0) {
        LOGW("Exec resetprop: %s", strerror(errno));
        return false;
    }
    if (pid == 0) {
        execlp("resetprop", "resetprop", key.c_str(), value.c_str(), static_cast<char *>(nullptr));
        _exit(127);
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            LOGW("Exec resetprop wait: %s", strerror(errno));
            return false;
        }
    }
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    if (code == 0) {
        LOGI("Exec resetprop exited with 0");
        return true;
    }
    LOGW("Exec resetprop exited with %d", code);
    return false;
}

void reset_native_bridge(const std::string &value) {
    exec_resetprop(kNativeBridgeProp, value);
}

void restart_zygote() {
    const char *service;
    if (g_has64 && g_has32) {
        service = "zygote_secondary";
    } else {
        service = "zygote";
    }
    LOGW("Restarting zygote... (%s)", service);
    if (__system_property_set("ctl.restart", service) != 0) {
        LOGW("Failed to set ctl.restart=%s: %s", service, strerror(errno));
    }
}

bool is_zygote_name(const std::string &comm) {
    return comm == "zygote" || comm == "zygote32" || comm == "zygote64" ||
           comm == "usap32" || comm == "usap64";
}

bool is_numeric_name(const char *name) {
    if (!name || !*name) return false;
    for (const char *p = name; *p; ++p) {
        if (*p < '0' || *p > '9') return false;
    }
    return true;
}

bool is_loaded() {
    DIR *dir = opendir("/proc");
    if (!dir) {
        LOGW("Could not list all processes");
        return false;
    }
    bool loaded = true;
    struct dirent *entry;
    while ((entry = readdir(dir)) != nullptr) {
        if (!is_numeric_name(entry->d_name)) continue;
        pid_t pid = static_cast<pid_t>(atoi(entry->d_name));
        bool zygote;
        if (g_selinux_enabled) {
            zygote = read_proc_context(pid) == kSelinuxZygoteContext;
        } else {
            zygote = is_zygote_name(read_proc_comm(pid));
        }
        if (!zygote) continue;
        bool recorded;
        pthread_mutex_lock(&g_lock);
        recorded = g_loaded_zygotes.find(pid) != g_loaded_zygotes.end();
        pthread_mutex_unlock(&g_lock);
        if (!recorded) {
            LOGW("Process %d is zygote but did not load riru", pid);
            loaded = false;
            break;
        }
    }
    closedir(dir);
    return loaded;
}

void prune_loaded_processes() {
    pthread_mutex_lock(&g_lock);
    for (auto it = g_loaded_zygotes.begin(); it != g_loaded_zygotes.end();) {
        if (!path_exists("/proc/" + std::to_string(*it))) {
            it = g_loaded_zygotes.erase(it);
        } else {
            ++it;
        }
    }
    pthread_mutex_unlock(&g_lock);
}

pid_t find_system_server() {
    DIR *dir = opendir("/proc");
    if (!dir) return -1;
    pid_t result = -1;
    struct dirent *entry;
    while ((entry = readdir(dir)) != nullptr) {
        if (!is_numeric_name(entry->d_name)) continue;
        pid_t pid = static_cast<pid_t>(atoi(entry->d_name));
        if (read_proc_comm(pid) == "system_server") {
            result = pid;
            break;
        }
    }
    closedir(dir);
    return result;
}

bool is_system_server(pid_t pid) {
    return pid > 0 && read_proc_comm(pid) == "system_server";
}

void evaluate_zygote_state() {
    if (is_loaded()) {
        g_allow_restart = true;
        LOGI("Riru loaded, reset native bridge to %s...", g_original_bridge.c_str());
        reset_native_bridge(g_original_bridge);
        LOGI("Riru loaded, stop rirud socket...");
        if (g_listen_fd >= 0) {
            close(g_listen_fd);
            g_listen_fd = -1;
            LOGI("Server stopped");
        }
        g_server_wanted = false;
        write_status_loaded();
        return;
    }

    LOGW("Riru is not loaded.");
    if (g_allow_restart) {
        g_allow_restart = false;
        if (!g_no_auto_restart) {
            restart_zygote();
            return;
        }
        LOGW("Automatic zygote restart is disabled");
    } else {
        LOGW("Restarting zygote does not help");
    }
    std::string prop;
    if (!read_property(kNativeBridgeProp, prop) || prop != g_riru_loader) {
        write_module_prop_status(status_bad_prop());
    } else {
        write_module_prop_status(status_not_loaded());
    }
}

void on_system_server_died() {
    LOGI("Zygote is probably dead, restart rirud socket...");
    prune_loaded_processes();
    pthread_mutex_lock(&g_lock);
    g_loaded_modules.clear();
    pthread_mutex_unlock(&g_lock);

    write_module_prop_status(status_zygote_dead());

    LOGI("Zygote is probably dead, reset native bridge to %s...", g_riru_loader.c_str());
    reset_native_bridge(g_riru_loader);

    LOGI("Zygote is probably dead, delete existing /dev/riru folders...");
    delete_dev_folder();

    g_server_wanted = true;
}

bool handle_write_status(int fd, pid_t peer_pid) {
    bool is64;
    int32_t count;
    if (!read_bool(fd, is64) || !read_i32(fd, count) || count < 0 || count > 1024) {
        return false;
    }
    {
        pthread_mutex_lock(&g_lock);
        g_loaded_zygotes.insert(peer_pid);
        pthread_mutex_unlock(&g_lock);
    }
    std::string parent = std::string("/dev/riru") + (is64 ? "64" : "") + "_" + get_dev_random();
    std::string modules = parent + "/modules";
    write_to_file(parent, "api", std::to_string(riru::apiVersion));
    write_to_file(parent, "version", std::to_string(riru::versionCode));
    write_to_file(parent, "version_name", riru::versionName);

    for (int32_t i = 0; i < count; ++i) {
        std::string id;
        int32_t api_version;
        int32_t version;
        std::string version_name;
        bool support_hide;
        if (!read_string(fd, id) ||
            !read_i32(fd, api_version) ||
            !read_i32(fd, version) ||
            !read_string(fd, version_name) ||
            !read_bool(fd, support_hide)) {
            return false;
        }
        std::string module = modules + "/" + id;
        write_to_file(module, "hide", support_hide ? "true" : "false");
        write_to_file(module, "api", std::to_string(api_version));
        write_to_file(module, "version", std::to_string(version));
        write_to_file(module, "version_name", version_name);
        auto at = id.find('@');
        if (at != std::string::npos) {
            pthread_mutex_lock(&g_lock);
            g_loaded_modules.insert(id.substr(at + 1));
            pthread_mutex_unlock(&g_lock);
        }
    }
    LOGI("Action 2 finished");
    return true;
}

bool handle_read_file(int fd) {
    std::string path;
    if (!read_string(fd, path)) return false;
    LOGI("Read file %s", path.c_str());
    int file = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0) {
        int err = errno;
        LOGW("Open file %s failed with %d", path.c_str(), err);
        return write_i32(fd, err);
    }
    struct stat st{};
    int32_t size = -1;
    if (fstat(file, &st) == 0) size = static_cast<int32_t>(st.st_size);
    if (!write_i32(fd, 0) || !write_i32(fd, size)) {
        close(file);
        return false;
    }
    if (size > 0) {
        char buf[8192];
        int32_t remaining = size;
        while (remaining > 0) {
            auto n = read(file, buf, std::min(sizeof(buf), static_cast<size_t>(remaining)));
            if (n <= 0) break;
            if (!write_full(fd, buf, static_cast<size_t>(n))) {
                close(file);
                return false;
            }
            remaining -= static_cast<int32_t>(n);
        }
    } else if (size == -1) {
        char buf[8192];
        ssize_t n;
        while ((n = read(file, buf, sizeof(buf))) > 0) {
            if (!write_full(fd, buf, static_cast<size_t>(n))) {
                close(file);
                return false;
            }
        }
    }
    close(file);
    return true;
}

bool handle_read_dir(int fd) {
    std::string path;
    if (!read_string(fd, path)) return false;
    LOGI("Read dir %s", path.c_str());
    DIR *dir = opendir(path.c_str());
    if (!dir) {
        int err = errno;
        LOGW("Open dir %s failed with %d", path.c_str(), err);
        return write_i32(fd, err);
    }
    if (!write_i32(fd, 0)) {
        closedir(dir);
        return false;
    }

    struct Entry {
        uint8_t type;
        std::string name;
    };
    std::vector<Entry> entries;
    struct dirent *entry;
    while ((entry = readdir(dir)) != nullptr) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        struct stat st{};
        uint8_t type = 0;
        if (stat((path + "/" + entry->d_name).c_str(), &st) == 0) {
            if (S_ISREG(st.st_mode)) type = 8;
            else if (S_ISDIR(st.st_mode)) type = 4;
        }
        entries.push_back({type, entry->d_name});
    }
    closedir(dir);

    size_t index = 0;
    while (true) {
        bool continue_read;
        if (!read_bool(fd, continue_read)) return false;
        if (!continue_read) return true;
        if (index >= entries.size()) return write_i32(fd, -1);
        if (!write_i32(fd, 0)) return false;
        uint8_t type = entries[index].type;
        if (!write_full(fd, &type, 1)) return false;
        char name[256]{};
        size_t name_len = std::min(entries[index].name.size(), static_cast<size_t>(255));
        memcpy(name, entries[index].name.data(), name_len);
        if (!write_full(fd, name, sizeof(name))) return false;
        index++;
    }
}

struct ModuleLib {
    std::string id;
    std::string path;
};

struct ModuleEntry {
    std::string path;
    std::vector<ModuleLib> libs;
};

bool ends_with(const std::string &s, std::string_view suffix) {
    return s.size() >= suffix.size() &&
           s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::vector<ModuleEntry> collect_modules(bool is64) {
    std::vector<ModuleEntry> result;
    std::string modules_root = g_magisk_path + "/.magisk/modules";
    DIR *dir = opendir(modules_root.c_str());
    if (!dir) return result;
    struct dirent *entry;
    while ((entry = readdir(dir)) != nullptr) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        std::string module_path = modules_root + "/" + entry->d_name;
        if (path_exists(module_path + "/remove") || path_exists(module_path + "/disable")) continue;
        std::string lib_dir = module_path + (is64 ? "/riru/lib64" : "/riru/lib");
        DIR *libs_dir = opendir(lib_dir.c_str());
        if (!libs_dir) continue;
        ModuleEntry module;
        module.path = module_path;
        struct dirent *lib_entry;
        while ((lib_entry = readdir(libs_dir)) != nullptr) {
            if (strcmp(lib_entry->d_name, ".") == 0 || strcmp(lib_entry->d_name, "..") == 0) continue;
            std::string name = lib_entry->d_name;
            std::string path;
            if (ends_with(name, ".so")) {
                path = lib_dir + "/" + name;
            } else {
                path = std::string("/system/") + (is64 ? "lib64" : "lib") + "/" + name + ".so";
            }
            std::string id = name;
            if (id.rfind("libriru_", 0) == 0) {
                id.erase(0, 8);
            } else if (id.rfind("lib", 0) == 0) {
                id.erase(0, 3);
            }
            if (ends_with(id, ".so")) id.resize(id.size() - 3);
            id = std::string(entry->d_name) + "@" + id;
            module.libs.push_back({std::move(id), std::move(path)});
        }
        closedir(libs_dir);
        result.push_back(std::move(module));
    }
    closedir(dir);
    return result;
}

bool handle_read_modules(int fd, bool is64) {
    auto modules = collect_modules(is64);
    if (!write_u32(fd, static_cast<uint32_t>(modules.size()))) return false;
    for (const auto &module : modules) {
        if (!write_string(fd, module.path) ||
            !write_u32(fd, static_cast<uint32_t>(module.libs.size()))) {
            return false;
        }
        for (const auto &lib : module.libs) {
            if (!write_string(fd, lib.id) || !write_string(fd, lib.path)) return false;
        }
    }
    return true;
}

bool is_private_action(uint32_t action) {
    return action == ACTION_WRITE_STATUS || action == ACTION_READ_NATIVE_BRIDGE ||
           action == ACTION_READ_MAGISK_TMPFS_PATH || action == ACTION_READ_MODULES;
}

bool handle_action(int fd, uint32_t action, pid_t peer_pid, bool private_connection) {
    if (is_private_action(action) && !private_connection) {
        LOGE("Unauthorized connection using private action");
        return false;
    }
    switch (action) {
        case ACTION_WRITE_STATUS:
            LOGI("Action: write status");
            return handle_write_status(fd, peer_pid);
        case ACTION_READ_NATIVE_BRIDGE:
            LOGI("Action: read original native bridge");
            return write_string(fd, g_original_bridge);
        case ACTION_READ_FILE:
            return handle_read_file(fd);
        case ACTION_READ_DIR:
            return handle_read_dir(fd);
        case ACTION_READ_MAGISK_TMPFS_PATH:
            LOGI("Action: read Magisk tmpfs path");
            return write_string(fd, g_magisk_path);
        case ACTION_READ_MODULES: {
            LOGI("Action: read modules");
            bool is64;
            if (!read_bool(fd, is64)) return false;
            return handle_read_modules(fd, is64);
        }
        default:
            LOGW("unknown action %u", action);
            return false;
    }
}

struct ClientContext {
    int fd;
    pid_t pid;
    bool private_connection;
};

void *client_thread(void *arg) {
    auto *ctx = static_cast<ClientContext *>(arg);
    int fd = ctx->fd;
    pid_t pid = ctx->pid;
    bool private_connection = ctx->private_connection;
    delete ctx;

    while (true) {
        uint32_t action;
        if (!read_u32(fd, action)) {
            LOGD("No next action, exiting...");
            break;
        }
        LOGI("Action %u", action);
        if (!handle_action(fd, action, pid, private_connection)) break;
    }
    close(fd);
    return nullptr;
}

bool start_server() {
    set_socket_create_context();
    {
        pthread_mutex_lock(&g_lock);
        g_private_peers.clear();
        pthread_mutex_unlock(&g_lock);
    }
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0) {
        LOGE("socket failed: %s", strerror(errno));
        return false;
    }
    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path + 1, kRirudName, strlen(kRirudName));
    socklen_t addr_len = static_cast<socklen_t>(
            offsetof(struct sockaddr_un, sun_path) + 1 + strlen(kRirudName));
    if (bind(fd, reinterpret_cast<struct sockaddr *>(&addr), addr_len) != 0) {
        LOGE("bind rirud failed: %s", strerror(errno));
        close(fd);
        return false;
    }
    if (listen(fd, 8) != 0) {
        LOGE("listen rirud failed: %s", strerror(errno));
        close(fd);
        return false;
    }
    g_listen_fd = fd;
    LOGI("Start server");
    return true;
}

void accept_clients() {
    while (g_listen_fd >= 0) {
        int fd = accept4(g_listen_fd, nullptr, nullptr, SOCK_CLOEXEC);
        if (fd < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) return;
            LOGW("Accept failed, server is closed ?: %s", strerror(errno));
            return;
        }
        struct ucred credentials{};
        socklen_t len = sizeof(credentials);
        if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &credentials, &len) != 0) {
            close(fd);
            continue;
        }
        std::string context;
        if (g_selinux_enabled) context = read_proc_context(credentials.pid);
        bool authorized = credentials.uid == 0;
        if (authorized && context != kSelinuxZygoteContext) {
#ifdef RIRU_ALLOW_SELINUX_DISABLED
            authorized = !g_selinux_enabled;
#else
            authorized = false;
#endif
        }
        if (!authorized) {
            LOGW("Unauthorized peer (uid=%d, pid=%d, context=%s)", credentials.uid,
                 credentials.pid, context.empty() ? "null" : context.c_str());
            close(fd);
            continue;
        }
        LOGI("Accepted uid=%d, pid=%d, context=%s", credentials.uid, credentials.pid,
             context.empty() ? "null" : context.c_str());
        bool private_connection;
        {
            pthread_mutex_lock(&g_lock);
            private_connection = g_private_peers.insert(credentials.pid).second;
            pthread_mutex_unlock(&g_lock);
        }
        auto *ctx = new ClientContext{fd, credentials.pid, private_connection};
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 256 * 1024);
        pthread_t thread;
        if (pthread_create(&thread, &attr, client_thread, ctx) != 0) {
            LOGE("Failed to create client thread");
            delete ctx;
            close(fd);
        } else {
            pthread_detach(thread);
        }
        pthread_attr_destroy(&attr);
    }
}

long long monotonic_ms() {
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<long long>(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

void sleep_ms(int ms) {
    struct timespec ts{};
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    nanosleep(&ts, nullptr);
}

}  // namespace

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    if (argc < 3) {
        LOGE("usage: %s <magisk_version> <magisk_tmpfs_path> [original_native_bridge]", argv[0]);
        return 1;
    }
    g_magisk_path = argv[2];
    if (argc >= 4) g_original_bridge = argv[3];
    if (g_original_bridge.empty()) g_original_bridge = "0";

    const char *no_auto_restart = getenv("RIRU_NO_AUTO_RESTART");
    g_no_auto_restart = no_auto_restart && strcmp(no_auto_restart, "1") == 0;
    const char *loader_path = getenv("RIRU_LOADER_PATH");
    if (loader_path && *loader_path) {
        if (loader_path[0] != '/') {
            LOGE("RIRU_LOADER_PATH must be absolute: %s", loader_path);
            return 2;
        }
        g_riru_loader = loader_path;
    }

    g_selinux_enabled = detect_selinux_enabled();
    g_has32 = abilist_has(false);
    g_has64 = abilist_has(true);
    g_locale = detect_locale();

    LOGI("Magisk version is %s", argv[1]);
    LOGI("Magisk tmpfs path is %s", g_magisk_path.c_str());
    LOGI("Original native bridge is %s", g_original_bridge.c_str());
    LOGI("Riru loader is %s", g_riru_loader.c_str());
    LOGI("Automatic zygote restart is %s", g_no_auto_restart ? "disabled" : "enabled");
    LOGI("Dev random is %s", get_dev_random().c_str());

    protect_oom();
    write_module_prop_status(status_app_process());

    long long server_retry_at = 0;
    pid_t system_server_pid = -1;
    bool evaluated = false;
    long long evaluate_at = 0;

    while (true) {
        if (g_server_wanted && g_listen_fd < 0) {
            if (monotonic_ms() >= server_retry_at && !start_server()) {
                server_retry_at = monotonic_ms() + 1000;
            }
        }

        if (g_listen_fd >= 0) {
            struct pollfd pfd{};
            pfd.fd = g_listen_fd;
            pfd.events = POLLIN;
            int ret = poll(&pfd, 1, 100);
            if (ret > 0 && (pfd.revents & POLLIN)) {
                accept_clients();
            } else if (ret > 0 && (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) {
                close(g_listen_fd);
                g_listen_fd = -1;
            }
        } else {
            sleep_ms(100);
        }

        if (system_server_pid > 0 && !is_system_server(system_server_pid)) {
            on_system_server_died();
            system_server_pid = -1;
            evaluated = false;
        }

        if (system_server_pid <= 0) {
            pid_t pid = find_system_server();
            if (pid > 0) {
                system_server_pid = pid;
                evaluated = false;
                evaluate_at = monotonic_ms() + 100;
            }
        } else if (!evaluated && monotonic_ms() >= evaluate_at) {
            evaluate_zygote_state();
            evaluated = true;
        }
    }
}
