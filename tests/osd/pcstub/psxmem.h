#ifndef PSXMEM_H
#define PSXMEM_H
#include <stdint.h>
void psxMemWrite8(uint32_t mem, uint8_t value);
void psxMemWrite16(uint32_t mem, uint16_t value);
uint8_t psxMemRead8(uint32_t mem);
uint16_t psxMemRead16(uint32_t mem);
#endif
