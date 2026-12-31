# exact-deflate

The packing half of zlib 1.3.1, unchanged, behind one function.

Shrunk world backups keep chunks unpacked and pack them again when a backup is put back. The result has to be the
very bytes Minecraft wrote, and another zlib (a newer one, zlib-ng, the one of a Linux distribution) may pack the same
data a little differently. So this copy does not follow updates: its output is part of the file format.

Unpacking is not in here. Any zlib does that.
