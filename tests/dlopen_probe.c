/* 客体 linker 下 dlopen 行为探测 */
#include <stdio.h>
#include <dlfcn.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    const char *names[] = {
        "libart.so",
        "/system/lib64/libart.so",
        argv[1] ? argv[1] : "libart.so",
        NULL
    };
    for (int i = 0; names[i]; i++) {
        void *h = dlopen(names[i], RTLD_NOW);
        printf("dlopen(\"%s\") = %p", names[i], h);
        if (!h) {
            const char *e = dlerror();
            printf("  error=%s", e ? e : "(null)");
        }
        printf("\n");
        fflush(stdout);
        if (h) dlclose(h);
    }
    printf("LD_LIBRARY_PATH=%s\n", getenv("LD_LIBRARY_PATH") ?: "(unset)");
    return 0;
}
