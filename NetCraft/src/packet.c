#include <string.h>
#include "miniz.h"
#include "packet.h"

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

int decode_page(const char *hex, char output[NETCRAFT_PAGE_SIZE + 1]) {
    unsigned char bytes[NETCRAFT_PAGE_SIZE / 2];
    size_t n = strlen(hex);
    if (!n || n % 2 || n > sizeof(bytes) * 2) return 0;
    for (size_t i = 0; i < n; i += 2) {
        int high = hex_digit(hex[i]), low = hex_digit(hex[i + 1]);
        if (high < 0 || low < 0) return 0;
        bytes[i / 2] = high * 16 + low;
    }
    mz_ulong length = NETCRAFT_PAGE_SIZE;
    if (mz_uncompress((unsigned char *)output, &length, bytes, n / 2) != MZ_OK ||
        !length || output[length - 1] != '\n' || memchr(output, 0, length)) return 0;
    output[length] = 0;
    return (int)length;
}
