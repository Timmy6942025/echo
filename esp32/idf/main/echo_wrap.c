#include <stddef.h>
#include <stdint.h>
#include <esp_heap_caps.h>

#ifndef ECHO_PSRAM_MIN
#define ECHO_PSRAM_MIN 4096
#endif

void *__wrap_malloc(size_t n) {
    if (n >= ECHO_PSRAM_MIN) {
        void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (p) return p;
    }
    return heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

void *__wrap_calloc(size_t nmemb, size_t size) {
    size_t n = nmemb * size;
    if (n >= ECHO_PSRAM_MIN) {
        void *p = heap_caps_calloc(nmemb, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (p) return p;
    }
    return heap_caps_calloc(nmemb, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

void *__wrap_realloc(void *ptr, size_t n) {
    if (n >= ECHO_PSRAM_MIN) {
        void *p = heap_caps_realloc(ptr, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (p) return p;
    }
    return heap_caps_realloc(ptr, n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

void __wrap_free(void *ptr) {
    heap_caps_free(ptr);
}
