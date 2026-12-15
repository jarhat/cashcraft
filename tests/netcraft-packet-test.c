#include <assert.h>
#include <string.h>
#include "../NetCraft/src/packet.h"

int main(void) {
    char page[NETCRAFT_PAGE_SIZE + 1];
    assert(decode_page("789c73d631d631e102000436010d", page) == 6);
    assert(strcmp(page, "C,3,4\n") == 0);
    assert(!decode_page("789c73d631d631010003290103", page)); // Missing newline
    assert(!decode_page("789c736470e202000196008e", page)); // Embedded NUL
    assert(!decode_page("789cedc1210100000002a0ee2cff8f7286056801000000000000000000000000000080b70cf34480fb", page)); // 16 KiB + 1
    assert(!decode_page("789", page));
    assert(!decode_page("zz", page));
}
