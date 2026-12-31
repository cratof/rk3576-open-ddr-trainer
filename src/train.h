/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * Training primitives of train.c that are not static. No other file calls them at present; they are the same
 * for both memory types: the controller and the PHY are driven the same way.
 */
#ifndef TRAIN_H
#define TRAIN_H

#include "io.h"

int64_t mrr(uint32_t ctl, unsigned rank_mask, unsigned mr);	/* mode register read: the value, or -1 on timeout */
int set_dfi_rddata_en(int ch, uint32_t ctl, unsigned value);	/* DFITMG0.dfi_t_rddata_en, in a programming window */
void train_entry(uint32_t ctl, uint32_t phy);			/* before a training or a read sweep */
void train_exit(uint32_t ctl, uint32_t phy);			/* after it */

#endif
