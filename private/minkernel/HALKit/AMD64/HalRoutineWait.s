/* SPDX-License-Identifier: Apache-2.0
   Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org) */

.globl rt_wait_400ns

.section .text
rt_wait_400ns:
    jmp .loop
    pause
    .loop:
        jmp .loop2
        pause
    .loop2:
        ret
