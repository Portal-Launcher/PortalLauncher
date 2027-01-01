#ifndef UTIL_H_
#define UTIL_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// convert between version enum and text
const char* mc2str(int mc);
int str2mc(const char *s);

/// get the resource id name for a biome (for versions 1.13+)
const char *biome2str(int mc, int id);

/// get the resource id name for a structure
const char *struct2str(int stype);

#ifdef __cplusplus
}
#endif

#endif
