/**
 * @file webos_crash.c
 * @brief Crash report written to stderr.log when the app dies on a fatal signal.
 *
 * The TV gives no core dumps and no debugger, so the report has to say where
 * the crash happened by itself:
 *  - the signal, the faulting address, and the CPU's pc, lr and sp;
 *  - each of those, and every word on the stack that points into code, as
 *    "module+offset", which addr2line on the unstripped build turns into a
 *    function and line (the stack scan is a heuristic: it lists real return
 *    addresses, plus whatever stale ones are left on the stack);
 *  - the memory the TV had left (MemAvailable) and the app's own size
 *    (VmRSS), because running out of memory is a common cause.
 *
 * Everything in the handler is async-signal-safe: open/read/write on fixed
 * buffers, no stdio, no malloc. After writing, the default action runs so the
 * app ends as it otherwise would.
 *
 * No core dumps: the TV writes one into the data folder (the app's working
 * directory) on every crash, a few hundred MB each with nothing on the TV to
 * read them, and they filled the storage until updates could not install.
 * The core size limit is set to 0 at start-up, and dumps left by earlier
 * versions are deleted (webos_crash_remove_core_dumps()).
 */
#include "webos_platform.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <ucontext.h>
#include <unistd.h>

/** A code mapping from /proc/self/maps. */
typedef struct {
    uintptr_t start, end, file_offset;
    const char *path; /* points into s_maps; not NUL-terminated, ends at '\n' */
} CodeMapping;

enum { kMapsBytes = 96 * 1024, kMaxMappings = 256, kMaxStackFrames = 32, kStackWordsScanned = 4096 };

static char s_maps[kMapsBytes];
static CodeMapping s_code[kMaxMappings];
static int s_code_count = 0;
static uintptr_t s_stack_start = 0, s_stack_end = 0;

/* ---- Async-signal-safe output ---- */

static void put(const char *text)
{
    ssize_t ignored = write(STDERR_FILENO, text, strlen(text));
    (void)ignored;
}

static void put_n(const char *text, size_t length)
{
    ssize_t ignored = write(STDERR_FILENO, text, length);
    (void)ignored;
}

static void put_hex(uintptr_t value)
{
    char digits[2 + sizeof(uintptr_t) * 2];
    digits[0] = '0';
    digits[1] = 'x';
    for (size_t i = 0; i < sizeof(uintptr_t) * 2; ++i) {
        const unsigned nibble = (unsigned)(value >> ((sizeof(uintptr_t) * 2 - 1 - i) * 4)) & 0xFu;
        digits[2 + i] = (char)(nibble < 10 ? '0' + nibble : 'a' + nibble - 10);
    }
    put_n(digits, sizeof(digits));
}

static void put_decimal(unsigned long value)
{
    char digits[24];
    size_t at = sizeof(digits);
    do {
        digits[--at] = (char)('0' + value % 10);
        value /= 10;
    } while (value && at > 0);
    put_n(digits + at, sizeof(digits) - at);
}

/* ---- /proc parsing ---- */

/** Reads a whole small file into @p buffer (NUL-terminated). @return Bytes read. */
static size_t read_file(const char *path, char *buffer, size_t size)
{
    const int fd = open(path, O_RDONLY);
    if (fd < 0)
        return 0;
    size_t total = 0;
    while (total + 1 < size) {
        const ssize_t got = read(fd, buffer + total, size - 1 - total);
        if (got <= 0)
            break;
        total += (size_t)got;
    }
    close(fd);
    buffer[total] = '\0';
    return total;
}

static uintptr_t parse_hex(const char **cursor)
{
    uintptr_t value = 0;
    for (;; ++*cursor) {
        const char c = **cursor;
        if (c >= '0' && c <= '9')
            value = value * 16 + (uintptr_t)(c - '0');
        else if (c >= 'a' && c <= 'f')
            value = value * 16 + (uintptr_t)(c - 'a' + 10);
        else
            return value;
    }
}

/** Collects the executable mappings, and the mapping holding @p sp (its stack). */
static void load_maps(uintptr_t sp)
{
    s_code_count = 0;
    s_stack_start = s_stack_end = 0;
    if (read_file("/proc/self/maps", s_maps, sizeof(s_maps)) == 0)
        return;

    for (const char *line = s_maps; *line;) {
        const char *cursor = line;
        const uintptr_t start = parse_hex(&cursor);
        ++cursor; /* '-' */
        const uintptr_t end = parse_hex(&cursor);
        ++cursor; /* ' ' */
        const int executable = cursor[2] == 'x';
        cursor += 5; /* "r-xp " */
        const uintptr_t offset = parse_hex(&cursor);
        /* Skip the device and inode fields to the path (or the line end). */
        int fields = 0;
        while (*cursor && *cursor != '\n' && fields < 3) {
            if (*cursor == ' ') {
                while (*cursor == ' ')
                    ++cursor;
                ++fields;
            } else {
                ++cursor;
            }
        }
        while (*cursor == ' ')
            ++cursor;

        if (executable && s_code_count < kMaxMappings)
            s_code[s_code_count++] = (CodeMapping){ start, end, offset, cursor };
        if (sp >= start && sp < end) {
            s_stack_start = start;
            s_stack_end   = end;
        }

        while (*cursor && *cursor != '\n')
            ++cursor;
        line = *cursor ? cursor + 1 : cursor;
    }
}

static const CodeMapping *code_mapping_for(uintptr_t address)
{
    for (int i = 0; i < s_code_count; ++i) {
        if (address >= s_code[i].start && address < s_code[i].end)
            return &s_code[i];
    }
    return NULL;
}

/** Writes "<label> 0x… module+0x…" (the module part only for code addresses). */
static void put_address(const char *label, uintptr_t address)
{
    put(label);
    put_hex(address);
    const CodeMapping *mapping = code_mapping_for(address);
    if (mapping) {
        put(" ");
        const char *end = mapping->path;
        while (*end && *end != '\n')
            ++end;
        put_n(mapping->path, (size_t)(end - mapping->path));
        put("+");
        put_hex(address - mapping->start + mapping->file_offset);
    }
    put("\n");
}

/** Writes the line of @p file starting with @p key ("MemAvailable:"), if any. */
static void put_proc_line(const char *file, const char *key)
{
    static char buffer[8192];
    if (read_file(file, buffer, sizeof(buffer)) == 0)
        return;
    const size_t key_length = strlen(key);
    for (const char *line = buffer; *line;) {
        const char *end = line;
        while (*end && *end != '\n')
            ++end;
        if ((size_t)(end - line) >= key_length && memcmp(line, key, key_length) == 0) {
            put("[AC/webOS]   ");
            put_n(line, (size_t)(end - line));
            put("\n");
            return;
        }
        line = *end ? end + 1 : end;
    }
}

/* ---- The handler ---- */

static void on_fatal_signal(int signal_number, siginfo_t *info, void *context)
{
    put("[AC/webOS] fatal signal ");
    put_decimal((unsigned long)signal_number);
    put("\n");

    uintptr_t pc = 0, lr = 0, sp = 0;
#if defined(__arm__)
    const ucontext_t *uc = (const ucontext_t *)context;
    pc = (uintptr_t)uc->uc_mcontext.arm_pc;
    lr = (uintptr_t)uc->uc_mcontext.arm_lr;
    sp = (uintptr_t)uc->uc_mcontext.arm_sp;
#else
    (void)context;
#endif
    load_maps(sp);

    if (info)
        put_address("[AC/webOS]   fault address ", (uintptr_t)info->si_addr);
    put_address("[AC/webOS]   pc ", pc);
    put_address("[AC/webOS]   lr ", lr);
    put_address("[AC/webOS]   sp ", sp);

    /* Code addresses on the stack, nearest first (likely callers). */
    if (sp && s_stack_end > sp) {
        put("[AC/webOS]   code addresses on the stack:\n");
        const uintptr_t *word = (const uintptr_t *)sp;
        const uintptr_t *limit = (const uintptr_t *)s_stack_end;
        int found = 0;
        for (int i = 0; i < kStackWordsScanned && word + i < limit && found < kMaxStackFrames; ++i) {
            const uintptr_t value = word[i];
            if (code_mapping_for(value)) {
                put_address("[AC/webOS]     ", value);
                ++found;
            }
        }
    }

    put_proc_line("/proc/meminfo", "MemAvailable:");
    put_proc_line("/proc/self/status", "VmRSS:");

    signal(signal_number, SIG_DFL);
    raise(signal_number);
}

void webos_crash_install(void)
{
    /* Never write core dumps (see the file comment). */
    const struct rlimit no_core = { 0, 0 };
    if (setrlimit(RLIMIT_CORE, &no_core) != 0)
        perror("[AC/webOS] could not turn core dumps off");

    /* Its own stack, so a stack overflow can still be reported. */
    static char alternate_stack[64 * 1024];
    stack_t stack;
    stack.ss_sp    = alternate_stack;
    stack.ss_size  = sizeof(alternate_stack);
    stack.ss_flags = 0;
    sigaltstack(&stack, NULL);

    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_sigaction = on_fatal_signal;
    action.sa_flags     = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    const int fatal[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };
    for (size_t i = 0; i < sizeof(fatal) / sizeof(fatal[0]); ++i)
        sigaction(fatal[i], &action, NULL);
}

/** Whether @p name is a core dump's: "core" or "core.<digits>" (the TV's core_pattern). */
static int is_core_dump_name(const char *name)
{
    if (strncmp(name, "core", 4) != 0)
        return 0;
    if (name[4] == '\0')
        return 1;
    if (name[4] != '.' || name[5] == '\0')
        return 0;
    for (const char *c = name + 5; *c; ++c) {
        if (*c < '0' || *c > '9')
            return 0;
    }
    return 1;
}

void webos_crash_remove_core_dumps(void)
{
    DIR *dir = opendir(".");
    if (!dir)
        return;
    unsigned removed = 0;
    unsigned long long freed = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        struct stat info;
        if (!is_core_dump_name(entry->d_name) || lstat(entry->d_name, &info) != 0 || !S_ISREG(info.st_mode))
            continue;
        if (unlink(entry->d_name) == 0) {
            ++removed;
            freed += (unsigned long long)info.st_size;
        } else {
            fprintf(stderr, "[AC/webOS] could not delete %s: %s\n", entry->d_name, strerror(errno));
        }
    }
    closedir(dir);
    if (removed)
        printf("[AC/webOS] deleted %u core dump(s) left by earlier crashes, %.1f MB freed\n", removed,
               (double)freed / (1024.0 * 1024.0));
}
