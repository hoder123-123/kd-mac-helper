// 酷动助手 · macOS 版（自包含，不依赖 Xcode SDK）
// 作用：以 root 身份读取微信进程内存，提取 sunshine-run 三个字段
//
// 编译（任意平台用 zig 交叉编译）：
//   zig cc -target aarch64-macos -O2 -o kudong_token_mac_arm64 helper_mac.c
//   zig cc -target x86_64-macos  -O2 -o kudong_token_mac_x86_64 helper_mac.c
// 运行：需要 root + com.apple.security.cs.debugger 授权（见 酷动助手.command）

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <regex.h>
#include <libproc.h>
#include <mach/mach.h>
#include <mach/mach_init.h>
#include <mach/mach_traps.h>
#include <mach/mach_error.h>
#include <mach/vm_region.h>

#define MAXCHUNK (4u * 1024u * 1024u)

static int contains_ci(const char *hay, const char *needle) {
    size_t nl = strlen(needle);
    for (const char *p = hay; *p; p++) {
        if (strncasecmp(p, needle, nl) == 0) return 1;
    }
    return 0;
}

static int find_pids(pid_t *out, int maxout) {
    int bufsz = 4096 * (int)sizeof(pid_t);
    pid_t *all = malloc((size_t)bufsz);
    if (!all) return 0;
    int n = proc_listpids(1 /* PROC_ALL_PIDS */, 0, all, bufsz);
    if (n <= 0) { free(all); return 0; }
    int cnt = n / (int)sizeof(pid_t), outn = 0;
    char path[4096];
    for (int i = 0; i < cnt && outn < maxout; i++) {
        pid_t pid = all[i];
        if (pid <= 0) continue;
        path[0] = 0;
        if (proc_pidpath(pid, path, sizeof(path)) <= 0) continue;
        if (contains_ci(path, "weixin") || contains_ci(path, "wechat")) {
            out[outn++] = pid;
        }
    }
    free(all);
    return outn;
}

static int match_field(const char *buf, const char *pat, char *out, size_t outsz) {
    regex_t re;
    regmatch_t m[2];
    if (regcomp(&re, pat, REG_EXTENDED) != 0) return 0;
    int ok = 0;
    if (regexec(&re, buf, 2, m, 0) == 0 && m[1].rm_so >= 0) {
        size_t n = (size_t)(m[1].rm_eo - m[1].rm_so);
        if (n < outsz) { memcpy(out, buf + m[1].rm_so, n); out[n] = 0; ok = 1; }
    }
    regfree(&re);
    return ok;
}

int main(void) {
    pid_t pids[256];
    int np = find_pids(pids, 256);
    if (np == 0) { fprintf(stderr, "未找到微信进程\n"); return 2; }

    const char *PAT_TOKEN = "sunshine-run[[:space:]:]{0,6}([0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12})";
    const char *PAT_DEV   = "sunshine-run-device-id[[:space:]:]{0,6}(dev_[0-9A-Za-z]{6,40})";
    const char *PAT_FP    = "sunshine-run-device-fp[[:space:]:]{0,6}([0-9a-f]{4,64})";

    char token[64] = "", dev[64] = "", fp[64] = "";
    char *buf = malloc(MAXCHUNK + 512);
    if (!buf) return 1;

    for (int i = 0; i < np && !token[0]; i++) {
        mach_port_t task = MACH_PORT_NULL;
        kern_return_t kr = task_for_pid(mach_task_self(), pids[i], &task);
        if (kr != KERN_SUCCESS) {
            fprintf(stderr, "task_for_pid(%d) 失败: %s\n", (int)pids[i], mach_error_string(kr));
            continue;
        }
        vm_address_t addr = 0;
        while (1) {
            vm_size_t size = 0;
            vm_region_basic_info_data_64_t info;
            mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
            mach_port_t obj = MACH_PORT_NULL;
            kr = vm_region_64(task, &addr, &size, VM_REGION_BASIC_INFO_64,
                              (vm_region_info_t)&info, &count, &obj);
            if (kr != KERN_SUCCESS) break;
            if ((info.protection & VM_PROT_READ) && size > 0 && size < (256ull << 20)) {
                vm_address_t p = addr, end = addr + size;
                while (p < end) {
                    vm_size_t chunk = (end - p > MAXCHUNK) ? MAXCHUNK : (end - p);
                    vm_size_t got = 0;
                    if (vm_read_overwrite(task, p, chunk, (vm_address_t)buf, &got) == KERN_SUCCESS && got > 16) {
                        buf[got] = 0;
                        for (vm_size_t off = 0; off + 14 < got; off++) {
                            if (memcmp(buf + off, "sunshine-run", 12) != 0) continue;
                            char win[520];
                            size_t wl = (got - off < 500) ? (size_t)(got - off) : 500;
                            memcpy(win, buf + off, wl);
                            win[wl] = 0;
                            if (!token[0]) match_field(win, PAT_TOKEN, token, sizeof(token));
                            if (!dev[0])   match_field(win, PAT_DEV, dev, sizeof(dev));
                            if (!fp[0])    match_field(win, PAT_FP, fp, sizeof(fp));
                            if (token[0] && dev[0]) break;
                        }
                    }
                    p += (chunk > 0) ? chunk : 1;
                }
            }
            if (size == 0) break;
            addr += size;
            if (addr > 0x7fffffffffffULL) break;
        }
        mach_port_deallocate(mach_task_self(), task);
    }
    free(buf);

    if (!token[0]) { fprintf(stderr, "未找到 sunshine-run token，请确认小程序已打开并停在首页\n"); return 3; }
    if (dev[0] && fp[0]) printf("KD1|%s|%s|%s\n", token, dev, fp);
    else if (dev[0])     printf("KD1|%s|%s\n", token, dev);
    else                 printf("KD1|%s\n", token);
    return 0;
}
