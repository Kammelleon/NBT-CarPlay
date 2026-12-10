/* a line read from a mode file: its end cut off, split into words */
#ifndef NBT_SUPERVISOR_WORDS_H
#define NBT_SUPERVISOR_WORDS_H

#include <stddef.h>

int words_split(char* s, char** v, int max);
size_t cut_line_end(char* line);

#endif
