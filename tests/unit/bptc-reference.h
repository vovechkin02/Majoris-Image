#pragma once
#include <stdint.h>

// Independent Mesa 25.0.7 llvmpipe decoder reference checksums.
// The deterministic corpus covers every partition and all 36 mode/sign combinations.
static const uint64_t bptc_reference[36] = {
    UINT64_C(0x0df1e6ba2ad04eb3), // DXGI 99, block mode 0
    UINT64_C(0x2aa1cc9b83091676), // DXGI 99, block mode 1
    UINT64_C(0x1c94518eb7667f45), // DXGI 99, block mode 2
    UINT64_C(0x5fdf87945a588d7b), // DXGI 99, block mode 3
    UINT64_C(0xb2d8c072f1c91562), // DXGI 99, block mode 4
    UINT64_C(0x6ef10863c11ba012), // DXGI 99, block mode 5
    UINT64_C(0x50802ed1407ff833), // DXGI 99, block mode 6
    UINT64_C(0xe4974aab73dcd648), // DXGI 99, block mode 7
    UINT64_C(0xbbf169f81b5f3159), // DXGI 95, block mode 0
    UINT64_C(0xa7fa378ee6c08d89), // DXGI 95, block mode 1
    UINT64_C(0xf23ab3e58d5e95c6), // DXGI 95, block mode 2
    UINT64_C(0x9fa2d3abc328c48d), // DXGI 95, block mode 6
    UINT64_C(0x689ab2f2ed909031), // DXGI 95, block mode 10
    UINT64_C(0x206c8e1e09fb8292), // DXGI 95, block mode 14
    UINT64_C(0x77add6633609e1b9), // DXGI 95, block mode 18
    UINT64_C(0xe1ecfbc185ab6f49), // DXGI 95, block mode 22
    UINT64_C(0x952e985751ad047a), // DXGI 95, block mode 26
    UINT64_C(0xc518528da74d70f6), // DXGI 95, block mode 30
    UINT64_C(0x629fe0f8af9696e4), // DXGI 95, block mode 3
    UINT64_C(0xbef760cbfbe14350), // DXGI 95, block mode 7
    UINT64_C(0x98c09636fdd544d6), // DXGI 95, block mode 11
    UINT64_C(0x600f38a52e1597f7), // DXGI 95, block mode 15
    UINT64_C(0xb0b47c2681f1fe15), // DXGI 96, block mode 0
    UINT64_C(0x2f87b9e873588ae2), // DXGI 96, block mode 1
    UINT64_C(0x011ade3530dd630f), // DXGI 96, block mode 2
    UINT64_C(0x8761056e24236d35), // DXGI 96, block mode 6
    UINT64_C(0x5bd065764f082abd), // DXGI 96, block mode 10
    UINT64_C(0x2539fc648be68c6a), // DXGI 96, block mode 14
    UINT64_C(0x73e12c0a6d0634d9), // DXGI 96, block mode 18
    UINT64_C(0xd0fe85cdc452a087), // DXGI 96, block mode 22
    UINT64_C(0x41b536943e8980b1), // DXGI 96, block mode 26
    UINT64_C(0xe5061eff20b6e1b4), // DXGI 96, block mode 30
    UINT64_C(0xf187004e9fe3151e), // DXGI 96, block mode 3
    UINT64_C(0x06577abab2868efb), // DXGI 96, block mode 7
    UINT64_C(0x487c16d34bb4b403), // DXGI 96, block mode 11
    UINT64_C(0xec65cbbf6709ebf7), // DXGI 96, block mode 15
};
