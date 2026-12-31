#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Packs the way zlib 1.3.1 does, to the byte. `raw` leaves out zlib's own header and sum, as a zip does. Returns the
// size, or 0 when `room` is too small or there is no memory.
size_t exact_deflate(const void* from, size_t size, void* to, size_t room, int level, int raw);
// Always enough room for that.
size_t exact_deflate_room(size_t size);

#ifdef __cplusplus
}
#endif
