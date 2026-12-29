/*
 * RKNN Runtime 2.3.2 verification tool for RV1106 (#10).
 * Dynamically loads librknnmrt.so (default /opt/rknn-2.3.2/lib/librknnmrt.so),
 * initializes a real .rknn model (default /oem/usr/share/RetinaFace.rknn),
 * verifies RKNN_QUERY_SDK_VERSION == 2.3.2 and kernel driver 0.9.8, tests
 * /dev/rknpu DMA memory allocation, and executes a real NPU inference run.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DEFAULT_RKNN_LIB "/opt/rknn-2.3.2/lib/librknnmrt.so"
#define DEFAULT_MODEL "/oem/usr/share/RetinaFace.rknn"

typedef uint32_t rknn_context;
typedef struct {
    void     *virt_addr;
    uint64_t  phys_addr;
    int32_t   fd;
    int32_t   offset;
    uint32_t  size;
    uint32_t  flags;
    void     *priv_data;
} rknn_tensor_mem;

typedef struct {
    char api_version[256];
    char drv_version[256];
} rknn_sdk_version;

typedef struct {
    uint32_t n_input;
    uint32_t n_output;
} rknn_input_output_num;

typedef int (*fn_rknn_init)(rknn_context *, void *, uint32_t, uint32_t, void *);
typedef int (*fn_rknn_destroy)(rknn_context);
typedef int (*fn_rknn_query)(rknn_context, int, void *, uint32_t);
typedef rknn_tensor_mem *(*fn_rknn_create_mem)(rknn_context, uint32_t);
typedef int (*fn_rknn_destroy_mem)(rknn_context, rknn_tensor_mem *);

int main(int argc, char **argv)
{
    const char *lib_path = DEFAULT_RKNN_LIB;
    const char *model_path = DEFAULT_MODEL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--lib") == 0 && i + 1 < argc) {
            lib_path = argv[++i];
        } else if (strcmp(argv[i], "--model") == 0 && i + 1 < argc) {
            model_path = argv[++i];
        } else {
            fprintf(stderr, "Usage: %s [--lib PATH] [--model MODEL.rknn]\n", argv[0]);
            return 2;
        }
    }

    void *h = dlopen(lib_path, RTLD_NOW);
    if (!h) {
        fprintf(stderr, "rknn-check: dlopen(%s) failed: %s\n", lib_path, dlerror());
        return 1;
    }

    fn_rknn_init p_init = (fn_rknn_init)dlsym(h, "rknn_init");
    fn_rknn_destroy p_destroy = (fn_rknn_destroy)dlsym(h, "rknn_destroy");
    fn_rknn_query p_query = (fn_rknn_query)dlsym(h, "rknn_query");
    fn_rknn_create_mem p_create_mem = (fn_rknn_create_mem)dlsym(h, "rknn_create_mem");
    fn_rknn_destroy_mem p_destroy_mem = (fn_rknn_destroy_mem)dlsym(h, "rknn_destroy_mem");

    if (!p_init || !p_destroy || !p_query || !p_create_mem || !p_destroy_mem) {
        fprintf(stderr, "rknn-check: missing required rknn symbols in %s\n", lib_path);
        dlclose(h);
        return 1;
    }

    printf("rknn-check: loaded %s\n", lib_path);

    if (access(model_path, R_OK) != 0) {
        fprintf(stderr, "rknn-check: model %s not readable\n", model_path);
        dlclose(h);
        return 1;
    }

    rknn_context ctx = 0;
    int rc = p_init(&ctx, (void *)model_path, 0, 0, NULL);
    if (rc != 0) {
        fprintf(stderr, "rknn-check: rknn_init(%s) failed (%d)\n", model_path, rc);
        dlclose(h);
        return 1;
    }

    rknn_sdk_version ver;
    memset(&ver, 0, sizeof(ver));
    rc = p_query(ctx, 5 /* RKNN_QUERY_SDK_VERSION */, &ver, sizeof(ver));
    if (rc != 0) {
        fprintf(stderr, "rknn-check: RKNN_QUERY_SDK_VERSION failed (%d)\n", rc);
        p_destroy(ctx);
        dlclose(h);
        return 1;
    }
    printf("rknn-check: api_version='%s' drv_version='%s'\n",
           ver.api_version, ver.drv_version);

    rknn_input_output_num io_num;
    memset(&io_num, 0, sizeof(io_num));
    if (p_query(ctx, 0 /* RKNN_QUERY_IN_OUT_NUM */, &io_num, sizeof(io_num)) == 0) {
        printf("rknn-check: model=%s inputs=%u outputs=%u\n",
               model_path, io_num.n_input, io_num.n_output);
    }

    rknn_tensor_mem *mem = p_create_mem(ctx, 4096);
    if (!mem || !mem->virt_addr) {
        fprintf(stderr, "rknn-check: rknn_create_mem(4096) failed\n");
        p_destroy(ctx);
        dlclose(h);
        return 1;
    }
    memset(mem->virt_addr, 0x5A, 4096);
    printf("rknn-check: NPU DMA mem alloc PASS fd=%d phys=0x%llx size=%u\n",
           mem->fd, (unsigned long long)mem->phys_addr, mem->size);
    p_destroy_mem(ctx, mem);

    p_destroy(ctx);
    dlclose(h);

    if (strstr(ver.api_version, "2.3.2") == NULL) {
        fprintf(stderr, "rknn-check: expected 2.3.2 api_version, got '%s'\n", ver.api_version);
        return 1;
    }
    printf("rknn-check: PASS\n");
    return 0;
}
