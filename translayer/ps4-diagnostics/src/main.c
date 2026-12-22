/* APEX PS4 southbridge detector: read-only userland diagnostic payload. */
typedef unsigned int u32;
typedef unsigned long usize;

static long syscall6(long n, long a, long b, long c, long d, long e, long f)
{
    long ret;
    register long r10 __asm__("r10") = d;
    register long r8 __asm__("r8") = e;
    register long r9 __asm__("r9") = f;
    __asm__ __volatile__("syscall"
                         : "=a"(ret)
                         : "a"(n), "D"(a), "S"(b), "d"(c),
                           "r"(r10), "r"(r8), "r"(r9)
                         : "rcx", "r11", "memory");
    return ret;
}

enum {
    SYS_write = 4,
    SYS_dynlib_dlsym = 591,
    SYS_dynlib_load_prx = 594
};

typedef int (*sysctlbyname_fn)(const char *, void *, usize *, const void *, usize);

static long write_text(const char *text, usize length)
{
    return syscall6(SYS_write, 1, (long)text, (long)length, 0, 0, 0);
}

static long load_prx(const char *path, int *handle)
{
    return syscall6(SYS_dynlib_load_prx, (long)path, 0, (long)handle, 0, 0, 0);
}

static long resolve_symbol(int handle, const char *name, void **address)
{
    return syscall6(SYS_dynlib_dlsym, handle, (long)name, (long)address, 0, 0, 0);
}

static sysctlbyname_fn resolve_sysctlbyname(void)
{
    int handle = 0;
    void *address = (void *)0;
    if (load_prx("libkernel.sprx", &handle) == 0 && handle != 0)
        resolve_symbol(handle, "sysctlbyname", &address);
    if (address == (void *)0)
        resolve_symbol(0x2001, "sysctlbyname", &address);
    return (sysctlbyname_fn)address;
}

static const char *platform_name(u32 id)
{
    switch (id & 0x00ffffffu) {
    case 0x10100: return "Aeolia A0";
    case 0x10200: return "Aeolia A1";
    case 0x10300: return "Aeolia A2";
    case 0x20100: return "Belize A0";
    case 0x20200: return "Belize B0";
    case 0x30100: return "Baikal A0";
    case 0x30200: return "Baikal B0";
    case 0x30201: return "Baikal B1";
    case 0x40100: return "Belize2 A0";
    default: return "Unknown";
    }
}

static char *append(char *out, const char *value)
{
    while (*value)
        *out++ = *value++;
    *out = 0;
    return out;
}

static char *append_hex(char *out, u32 value)
{
    static const char digits[] = "0123456789abcdef";
    char reversed[8];
    int count = 0;
    do {
        reversed[count++] = digits[value & 15u];
        value >>= 4;
    } while (value && count < 8);
    while (count)
        *out++ = reversed[--count];
    *out = 0;
    return out;
}

int main(void)
{
    sysctlbyname_fn get_value = resolve_sysctlbyname();
    u32 id = 0;
    usize length = sizeof(id);
    char output[128];
    char *end = output;

    end = append(end, "APEX_PS4_SOUTHBRIDGE_ID=");
    if (!get_value) {
        end = append(end, "unavailable");
    } else if (get_value("hw.sce_subsys_subid", &id, &length, (const void *)0, 0) != 0 ||
               length != sizeof(id)) {
        end = append(end, "read_error");
    } else {
        end = append(end, "0x");
        end = append_hex(end, id);
        end = append(end, " (");
        end = append(end, platform_name(id));
        end = append(end, ")");
    }
    *end++ = '\n';
    write_text(output, (usize)(end - output));
    return 0;
}
