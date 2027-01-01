/* SPDX-License-Identifier: Apache-2.0
 * Put in front of voice/kt_c3.c by main/CMakeLists.txt: what has to be in RAM. The C3 has only 16 KB of cache in front of its flash. */
#pragma once
#define KT_FAST __attribute__((section(".iram1.kanti")))                /* busy functions */
#define KT_HOT __attribute__((aligned(4), section(".dram1.kanti")))     /* small tables that are read all the time */
