/* SPDX-License-Identifier: GPL-3.0-only */

/* stability notice calls shared by decoder translation units */
/* Copyright (C) 2026 Valentin Radu */

#ifndef DECODER_NOTICE_UI_H
#define DECODER_NOTICE_UI_H

int ui_lock(void);
void ui_unlock(int locked);
int notice_started(void);
int notice_check(void);
int notice_is_on(void);
int notice_join(void);
void notice_apply(long long now);

#endif
