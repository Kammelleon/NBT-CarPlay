/* nbt_decoder across service runs and sessions (see README.md, Decoder kept across runs) */
#ifndef NBT_SUPERVISOR_DECODER_H
#define NBT_SUPERVISOR_DECODER_H

#include "apps/supervisor/child.h"

void keep_decoder(Child* ndec, char** ndargv, int dmode);
int decoder_ready(Child* ndec, char** ndargv, unsigned session);

#endif
