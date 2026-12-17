/* SPDX-License-Identifier: Apache-2.0
   Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org) */

/* (c) 2024-2025 Amlal El Mahrouss */

.text

.global hal_flush_tlb

hal_flush_tlb:
    tlbi vmalle1
    ret
