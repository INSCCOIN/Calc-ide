/* codecache.h - programs run straight from flash (codecache.c). */
#ifndef CODECACHE_H
#define CODECACHE_H
#include <stdint.h>
/* the program file in the code cache, copied there if needed; 0 when the
 * cache is off, the file does not fit, or the flash could not be written */
const uint8_t *cc_get(const char *path, int *len);
void cc_info(uint32_t *size, uint32_t *used, uint32_t *count);
int  cc_clear(void);
#endif
