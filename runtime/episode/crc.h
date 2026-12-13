#pragma once
#include <stdint.h>

static uint32_t crc_table[256];
static inline void prepare_crc(void) {
    for (unsigned i=0;i<256;i++) {
        unsigned c=i;
        for (unsigned k=0;k<8;k++) c=(c>>1)^((c&1)?0xedb88320u:0);
        crc_table[i]=c;
    }
}
static inline uint32_t page_crc(uint32_t crc,const uint8_t *data,unsigned size) {
    while (size--) crc=crc_table[(crc^*data++)&255]^(crc>>8);
    return crc;
}
