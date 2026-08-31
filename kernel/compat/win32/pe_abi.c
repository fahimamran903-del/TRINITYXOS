#include "pe_abi.h"
#include <stddef.h>
static uint16_t rd16(const uint8_t*p){return (uint16_t)p[0]|((uint16_t)p[1]<<8);} static uint32_t rd32(const uint8_t*p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
bool tx_pe32plus_header_valid(const void *image,uint64_t size){if(!image||size<0x40)return false;const uint8_t*p=image;if(rd16(p)!=0x5A4D)return false;uint32_t pe=rd32(p+0x3c);if(pe>size-24)return false;if(rd32(p+pe)!=0x00004550U)return false;return rd16(p+pe+24)==0x20B;}
