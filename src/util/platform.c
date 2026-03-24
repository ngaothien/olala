/*
 * platform.c — OS-specific Abstractions Implementation
 */

#include "util/platform.h"
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>

#if defined(OLALA_PLATFORM_MACOS) || defined(__APPLE__)
#include <sys/sysctl.h>
#include <sys/types.h>
#include <mach/mach.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <pwd.h>
#elif defined(OLALA_PLATFORM_LINUX) || defined(__linux__)
#include <unistd.h>
#include <sys/sysinfo.h>
#include <sys/ioctl.h>
#include <pwd.h>
#elif defined(OLALA_PLATFORM_WINDOWS) || defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#endif

int ol_cpu_count(void) {
#if defined(OLALA_PLATFORM_MACOS) || defined(__APPLE__)
    int n = 0;
    size_t len = sizeof(n);
    sysctlbyname("hw.logicalcpu", &n, &len, NULL, 0);
    return n > 0 ? n : 4;
#elif defined(OLALA_PLATFORM_LINUX) || defined(__linux__)
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (int)n : 4;
#elif defined(OLALA_PLATFORM_WINDOWS) || defined(_WIN32)
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return (int)si.dwNumberOfProcessors;
#else
    return 4;
#endif
}

size_t ol_total_ram(void) {
#if defined(OLALA_PLATFORM_MACOS) || defined(__APPLE__)
    int64_t mem = 0;
    size_t len = sizeof(mem);
    sysctlbyname("hw.memsize", &mem, &len, NULL, 0);
    return (size_t)mem;
#elif defined(OLALA_PLATFORM_LINUX) || defined(__linux__)
    struct sysinfo si;
    if (sysinfo(&si) == 0) return si.totalram * si.mem_unit;
    return 0;
#elif defined(OLALA_PLATFORM_WINDOWS) || defined(_WIN32)
    MEMORYSTATUSEX ms;
    ms.dwLength = sizeof(ms);
    GlobalMemoryStatusEx(&ms);
    return (size_t)ms.ullTotalPhys;
#else
    return 0;
#endif
}

size_t ol_available_ram(void) {
#if defined(OLALA_PLATFORM_MACOS) || defined(__APPLE__)
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    vm_statistics64_data_t vmstat;
    if (host_statistics64(mach_host_self(), HOST_VM_INFO64,
                         (host_info64_t)&vmstat, &count) == KERN_SUCCESS) {
        return ((size_t)vmstat.free_count + vmstat.inactive_count) * sysconf(_SC_PAGESIZE);
    }
    return 0;
#elif defined(OLALA_PLATFORM_LINUX) || defined(__linux__)
    struct sysinfo si;
    if (sysinfo(&si) == 0) return si.freeram * si.mem_unit;
    return 0;
#elif defined(OLALA_PLATFORM_WINDOWS) || defined(_WIN32)
    MEMORYSTATUSEX ms;
    ms.dwLength = sizeof(ms);
    GlobalMemoryStatusEx(&ms);
    return (size_t)ms.ullAvailPhys;
#else
    return 0;
#endif
}

const char *ol_home_dir(void) {
    const char *home = getenv("HOME");
#if defined(OLALA_PLATFORM_WINDOWS) || defined(_WIN32)
    if (!home) home = getenv("USERPROFILE");
#else
    if (!home) {
        struct passwd *pw = getpwuid(getuid());
        if (pw) home = pw->pw_dir;
    }
#endif
    return home ? home : "/tmp";
}

int ol_file_exists(const char *path) {
    struct stat st;
    return (stat(path, &st) == 0);
}

long long ol_file_size(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) return -1;
    return (long long)st.st_size;
}

int ol_is_gguf(const char *path) {
    size_t len = strlen(path);
    return (len > 5 && strcasecmp(path + len - 5, ".gguf") == 0);
}

int ol_term_width(void) {
#if defined(OLALA_PLATFORM_WINDOWS) || defined(_WIN32)
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &csbi))
        return csbi.srWindow.Right - csbi.srWindow.Left + 1;
    return 80;
#else
    struct winsize ws;
    if (ioctl(1, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0)
        return ws.ws_col;
    return 80;
#endif
}

int ol_mkdirs(const char *path) {
    char tmp[1024];
    size_t len = strlen(path);
    if (len >= sizeof(tmp)) return -1;
    memcpy(tmp, path, len + 1);

    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    return mkdir(tmp, 0755) == 0 || ol_file_exists(tmp) ? 0 : -1;
}
