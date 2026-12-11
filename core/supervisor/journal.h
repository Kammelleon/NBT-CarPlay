/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the session journal: sessions.log on flash */
#ifndef NBT_SUPERVISOR_JOURNAL_H
#define NBT_SUPERVISOR_JOURNAL_H

void journal_add(const char* format, ...) __attribute__((format(printf, 1, 2)));

#endif
