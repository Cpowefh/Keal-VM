// Keal-VM - 阶段 3：客体 ELF 执行器
#include "vm_elf.h"

#include <unistd.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>

/* ELF64 头最小结构 */
typedef struct {
    unsigned char e_ident[16];
    unsigned short e_type;
    unsigned short e_machine;
    unsigned int e_version;
} elf64_min_header_t;

int vm_elf_check(const char *path, char *desc, int desc_len) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    elf64_min_header_t h;
    ssize_t n = read(fd, &h, sizeof(h));
    close(fd);
    if (n != (ssize_t)sizeof(h)) return -1;
    /* EM_AARCH64 = 183, ELFCLASS64 = 2, ET_EXEC=2 / ET_DYN=3 */
    int valid = (h.e_ident[0] == 0x7f && h.e_ident[1] == 'E' &&
                 h.e_ident[2] == 'L' && h.e_ident[3] == 'F' &&
                 h.e_ident[4] == 2 && h.e_machine == 183);
    if (valid && desc) {
        snprintf(desc, desc_len,
                 "ELF64 AArch64 type=%u machine=%u",
                 h.e_type, h.e_machine);
    }
    return valid ? 0 : -1;
}

int vm_elf_exec(const vm_elf_cfg_t *cfg, pid_t *out_pid) {
    if (!cfg || !cfg->linker_path || !cfg->elf_path) return -1;

    /* 确认 linker 与 ELF 存在且有效 */
    char desc[128];
    if (vm_elf_check(cfg->linker_path, desc, sizeof(desc)) != 0) return -2;
    if (vm_elf_check(cfg->elf_path, desc, sizeof(desc)) != 0) return -3;

    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        /* 客体进程：设置环境后执行 linker64 <elf> */
        setenv("VM_GUEST_EXEC", cfg->guest_exec, 1);
        /* linker64 作为 interpreter 直接加载 ELF：argv[0]=linker, argv[1]=elf */
        char *const argv[] = {
            (char *)cfg->linker_path,
            (char *)cfg->elf_path,
            NULL
        };
        extern char **environ;
        execve(cfg->linker_path, argv, environ);
        _exit(127);
    }
    if (out_pid) *out_pid = pid;
    return 0;
}
