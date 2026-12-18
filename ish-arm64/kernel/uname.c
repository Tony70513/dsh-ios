
#include <sys/utsname.h>
#include <string.h>
#include <stdio.h>
#include "kernel/calls.h"
#include "platform/platform.h"

#if __APPLE__
#include <sys/sysctl.h>
#elif __linux__
#include <sys/sysinfo.h>
#endif

#define SYSINFO_DEBUG 0

const char *uname_version = "SUPER AWESOME";
const char *uname_hostname_override = NULL;

void do_uname(struct uname *uts) {
    struct utsname real_uname = {0};

    // Use a safe fallback if the host uname() call fails.
    const char *hostname = "localhost";

    if (uname(&real_uname) == 0 && real_uname.nodename[0] != '\0')
        hostname = real_uname.nodename;

    if (uname_hostname_override != NULL &&
        uname_hostname_override[0] != '\0')
        hostname = uname_hostname_override;

    memset(uts, 0, sizeof(*uts));

    // All fields are bounded by their destination buffer sizes.
    snprintf(uts->system, sizeof(uts->system), "%s", "Linux");
    snprintf(uts->hostname, sizeof(uts->hostname), "%s", hostname);
    snprintf(uts->release, sizeof(uts->release), "%s", "4.20.69-ish");

    snprintf(
        uts->version,
        sizeof(uts->version),
        "%s %s %s",
        uname_version,
        __DATE__,
        __TIME__
    );

#if defined(GUEST_ARM64)
    snprintf(uts->arch, sizeof(uts->arch), "%s", "aarch64");
#else
    snprintf(uts->arch, sizeof(uts->arch), "%s", "i686");
#endif

    snprintf(uts->domain, sizeof(uts->domain), "%s", "(none)");
}

dword_t sys_uname(addr_t uts_addr) {
    struct uname uts;
    do_uname(&uts);
    if (user_put(uts_addr, uts))
        return _EFAULT;
    return 0;
}

dword_t sys_sethostname(addr_t UNUSED(hostname_addr), dword_t UNUSED(hostname_len)) {
    return _EPERM;
}

#if __APPLE__
static uint64_t get_total_ram() {
    uint64_t total_ram = 0;
    size_t len = sizeof(total_ram);
    sysctlbyname("hw.memsize", &total_ram, &len, NULL, 0);
    return total_ram;
}

static void sysinfo_specific(struct sys_info *info) {
    uint64_t total_ram = get_total_ram();
#if defined(GUEST_ARM64)
    #define GUEST_MAX_RAM (4ULL * 1024 * 1024 * 1024)

    if (total_ram > GUEST_MAX_RAM)
        total_ram = GUEST_MAX_RAM;

    info->totalram = total_ram;
    info->mem_unit = 1;

#if ANON_MMAP_LIMIT_PAGES > 0
    extern _Atomic long anon_page_count;
    long used_pages = atomic_load(&anon_page_count);
    uint64_t used_bytes = (uint64_t)(used_pages > 0 ? used_pages : 0) * 4096;
    info->freeram = used_bytes < total_ram ? total_ram - used_bytes : 0;
#else
    info->freeram = total_ram / 2;
#endif
#else
    if (total_ram > UINT32_MAX) {
        info->mem_unit = (uint32_t)(total_ram / UINT32_MAX) + 1;
        info->totalram = (uint32_t)(total_ram / info->mem_unit);
    } else {
        info->mem_unit = 1;
        info->totalram = (uint32_t)total_ram;
    }
#endif
}
#elif __linux__
static void sysinfo_specific(struct sys_info *info) {
    struct sysinfo host_info;
    sysinfo(&host_info);
    info->totalram = host_info.totalram;
    info->freeram = host_info.freeram;
    info->sharedram = host_info.sharedram;
    info->totalswap = host_info.totalswap;
    info->freeswap = host_info.freeswap;
    info->totalhigh = host_info.totalhigh;
    info->freehigh = host_info.freehigh;
    info->procs = host_info.procs;
    info->mem_unit = host_info.mem_unit;
}
#endif

dword_t sys_sysinfo(addr_t info_addr) {
    struct sys_info info = {0};
    struct uptime_info uptime = get_uptime();

    info.uptime = uptime.uptime_ticks;
    info.loads[0] = uptime.load_1m;
    info.loads[1] = uptime.load_5m;
    info.loads[2] = uptime.load_15m;

    sysinfo_specific(&info);

#if defined(GUEST_ARM64)
    uint64_t existing_value = 0;
    if (user_get(info_addr, existing_value) == 0) {
        if (existing_value != 0 && (existing_value & 0xFF) == 0) {
            if (user_write(info_addr + 8, ((char*)&info) + 8, sizeof(info) - 8))
                return _EFAULT;
            return 0;
        }
    }
#endif

    if (user_put(info_addr, info))
        return _EFAULT;

    return 0;
}
