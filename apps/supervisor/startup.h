/* the FIFOs and the programs that run for the whole service life */
#ifndef NBT_SUPERVISOR_STARTUP_H
#define NBT_SUPERVISOR_STARTUP_H

#include "core/supervisor/service.h"

int open_fifos(Service* s);
int start_live_file(Service* s);
int start_window(Service* s);
void start_knob(Service* s);
void wait_for_hmi_ready(unsigned session);

#endif
