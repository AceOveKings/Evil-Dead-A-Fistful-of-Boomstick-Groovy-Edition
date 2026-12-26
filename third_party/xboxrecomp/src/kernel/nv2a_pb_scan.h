#ifndef NV2A_PB_SCAN_H
#define NV2A_PB_SCAN_H
#include <stdint.h>

typedef enum {
    NV2A_PB_SEGMENT, NV2A_PB_DMA, NV2A_PB_SUBMITTED
} Nv2aPbWalkMode;

Nv2aPbWalkMode nv2a_pb_walk_mode(void);
void nv2a_pb_resync(uint32_t get_phys);
void nv2a_pb_scan(uint32_t put_phys);
void nv2a_pb_scan_submitted(uint32_t previous, uint32_t put);
void nv2a_pb_scan_segment(uint32_t start_va, uint32_t end_va);
void nv2a_pb_scan_report(void);
#endif
