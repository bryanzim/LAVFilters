#pragma once

#include <array>

extern void CSSdisckey(unsigned char *dkey, unsigned char *pkey);
extern void CSStitlekey(unsigned char *tkey, unsigned char *dkey);
extern void CSSdescramble(unsigned char *sector, unsigned char *tkey);

extern std::array<std::array<unsigned char, 6U>, 31U> g_PlayerKeys;
extern int g_nPlayerKeys;
