/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the start of an Android Auto session and its video chain */
#ifndef NBT_SUPERVISOR_ANDROID_CHAIN_H
#define NBT_SUPERVISOR_ANDROID_CHAIN_H

#include "core/supervisor/service.h"

void fifo_drain(int fd);
void hmi_visible(void);
void android_start(Service* s);
void android_video_chain(Service* s);

#endif
