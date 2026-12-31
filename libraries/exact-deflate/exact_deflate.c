#include "exact_deflate.h"

#include <stdlib.h>

#include "zlib/zlib.h"

static void* take(void* opaque, unsigned count, unsigned size)
{
    (void)opaque;
    return calloc(count, size);
}

static void give(void* opaque, void* memory)
{
    (void)opaque;
    free(memory);
}

size_t exact_deflate_room(size_t size)
{
    return size + (size >> 7) + (size >> 12) + 64;
}

size_t exact_deflate(const void* from, size_t size, void* to, size_t room, int level, int raw)
{
    // zlib counts in 32 bits.
    const size_t most = 1u << 30;
    const unsigned char* in = (const unsigned char*)from;
    unsigned char* out = (unsigned char*)to;
    size_t inLeft = size;
    size_t outLeft = room;
    int result = Z_OK;
    z_stream stream = { 0 };
    stream.zalloc = take;
    stream.zfree = give;
    if (deflateInit2(&stream, level, Z_DEFLATED, raw ? -15 : 15, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        return 0;
    stream.next_in = in;
    stream.next_out = out;
    while (result == Z_OK) {
        if (stream.avail_in == 0 && inLeft > 0) {
            stream.avail_in = (uInt)(inLeft < most ? inLeft : most);
            inLeft -= stream.avail_in;
        }
        if (stream.avail_out == 0) {
            if (outLeft == 0)
                break;
            stream.avail_out = (uInt)(outLeft < most ? outLeft : most);
            outLeft -= stream.avail_out;
        }
        result = deflate(&stream, inLeft > 0 ? Z_NO_FLUSH : Z_FINISH);
    }
    size = (size_t)(stream.next_out - out);
    deflateEnd(&stream);
    return result == Z_STREAM_END ? size : 0;
}
