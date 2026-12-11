/* SPDX-License-Identifier: Apache-2.0
   Copyright 2024-2026, Amlal El Mahrouss (amlal@nekernel.org) */

.text

.global hal_ap_blob_start         
.global hal_ap_blob_length          

hal_ap_blob_start:
    ret

.data

hal_ap_blob_length:
    .long 4
