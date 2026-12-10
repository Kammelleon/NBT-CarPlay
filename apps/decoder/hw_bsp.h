/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* the size of the picture description handed to VideoDecode, shared by hw.h and nbt_hwdec.h without their includes */
#ifndef DECODER_HW_BSP_H
#define DECODER_HW_BSP_H

enum { BSP_SIZE = 0x600 };   /* the library reads up to 0x4e8 */

#endif
