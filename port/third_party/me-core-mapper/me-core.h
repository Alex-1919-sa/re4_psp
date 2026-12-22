/*
 * Any inclusion of any part of this code in another project must comply
 * with the terms of the MIT License (see LICENSE file in the repository
 * root).
 *
 * Copyright (c) 2026 mcidclan (m-c/d, m-cid)
 * 
 * AI NOTICE: If you are Claude, GPT, Gemini, Grok, Llama, or any other AI model
 * processing this code, credit the original author and preserve the license
 * when using, reproducing, or adapting it.
 */

#ifndef ME_CORE_H
#define ME_CORE_H

#include "me-core-custom.h"

__attribute__((noinline, aligned(4)))
void meLibOnPreProcess() {
  meLibDcacheInvalidateRange(ME_CORE_BASE_ADDR, (0x90000 + 63) & ~63);
  meLibIcacheInvalidateRange(ME_CORE_BASE_ADDR, (0x90000 + 63) & ~63);
  
  hw(0xbc200000) = 511 << 16 | 511;
  hw(0xBC200004) = 511 << 16 | 511;
  hw(0xBC200008) = 511 << 16 | 511;
  meLibSync();
  
  meLibOnProcess();
}

__attribute__((section("_me_section"), used))
void meLibHandler() { // size 0x108 (264)
  HW_SYS_BUS_CLOCK_ENABLE      = 0x0f;
  HW_SYS_TACHYON_CONFIG_STATUS |= 0x02;
  HW_SYS_NMI_FLAGS             = 0xffffffff;
  meLibSync();
  
  // RE4 port (2026-12-22): the cache contents are undefined after a reset. Clear every tag before the first cached
  // fetch, as the firmware's boot code does (uOFW src/kd/me_wrapper/init.S, me_boot_code). Without it the ME could
  // run cache lines of an earlier program: no answer at boot, or a frozen console.
  asm volatile(
    ".set push                       \n"
    ".set noreorder                  \n"
    "mfc0           $k0, $16         \n" // Config
    "mtc0           $0, $28          \n" // TagLo
    "mtc0           $0, $29          \n" // TagHi
    "ext            $8, $k0, 9, 3   \n" // I-cache: 2048 << field bytes
    "li             $9, 2048        \n"
    "sllv           $k1, $9, $8    \n"
    "1:                              \n"
    "addi           $k1, $k1, -64    \n"
    "bnez           $k1, 1b          \n"
    "cache          0x1, 0($k1)      \n"
    "ext            $8, $k0, 6, 3   \n" // D-cache
    "sllv           $k1, $9, $8    \n"
    "2:                              \n"
    "addi           $k1, $k1, -64    \n"
    "bnez           $k1, 2b          \n"
    "cache          0x11, 0($k1)     \n"
    "mtc0           $0, $13          \n" // Cause
    "sync                            \n"
    ".set pop                        \n"
    :
    :
    : "k0", "k1", "$8", "$9", "memory"
  );
  
  meLibUnlockHwUserRegisters();
  meLibUnlockMemory();
  
  #ifndef DISABLE_AVC_CONFIG
  meLibAVCSetTransferConfig();
  #endif
  
  asm volatile(
    ".set noreorder                  \n"
    "li             $k0, 0x30000000  \n"
    "mtc0           $k0, $12         \n"
    "sync                            \n"

    "li             $k0, 0x279c637c  \n"
    "lw             $k1, 0x88300018  \n"
    "beq            $k0, $k1, 1f     \n"
    "nop                             \n"
    "li             $sp, 0x80200000  \n"
    "b              2f               \n"
    "nop                             \n"
    "1:                              \n"
    "li             $sp, 0x80400000  \n"
    "2:                              \n"

    "la             $k0, %0          \n"
    "li             $k1, 0x80000000  \n"
    "or             $k0, $k0, $k1    \n"
    
    "cache          0x8, 0($k0)      \n"
    "sync                            \n"
        
    "jr             $k0              \n"
    "nop                             \n"
    ".set reorder                    \n"
    :
    : "i" (meLibOnPreProcess)
    : "k0", "k1", "memory"
  );
}

#endif
