/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the program's options, read by main.c only. */

/* Copyright (C) 2026 Valentin Radu
 * (license and the section 7 permission for the head unit's libraries: NOTICE.md, "GPLv3 parts") */
#ifndef NBT_CARPLAY_OPTIONS_H
#define NBT_CARPLAY_OPTIONS_H

void options_default(void);                 /* g_opt from the built-in values and the environment */
int options_parse(int argc, char** argv);   /* 0 = all options read, -1 = a wrong one */
void options_say(void);                     /* the log line with the options in use */

#endif
