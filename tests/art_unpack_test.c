/* Exercise the same native tar reader used by the APK. */
#include "../host-app/src/main/cpp/vm_unpack.c"
#include <assert.h>
int main(int argc, char **argv) {
    assert(argc == 3);
    size_t compressed_size = 0, tar_size = 0;
    unsigned char *gz = read_file(argv[1], &compressed_size);
    assert(gz);
    unsigned char *tar = gunzip_all(gz, compressed_size, &tar_size);
    free(gz);
    assert(tar);
    ensure_dir(argv[2]);
    int files = extract_tar(tar, tar_size, argv[2]);
    free(tar);
    assert(files > 0);
    printf("native extractor: %d files, %zu tar bytes\n", files, tar_size);
    return 0;
}
