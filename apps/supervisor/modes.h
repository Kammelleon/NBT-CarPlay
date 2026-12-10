/* the mode files of the old experimental modes, the gate and the hardware video path */
#ifndef NBT_SUPERVISOR_MODES_H
#define NBT_SUPERVISOR_MODES_H

#include "apps/supervisor/service.h"

void read_shadow(Service* s);
void read_wal(Service* s);
void picture_modes(Service* s);

#endif
