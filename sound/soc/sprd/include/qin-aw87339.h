/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __QIN_AW87339_H
#define __QIN_AW87339_H

/* Speaker amps, numbered like BOARD_FUNC_SPK / BOARD_FUNC_SPK1. */
#define QIN_AW87339_R	0	/* 0x59, "awinic,aw87339_pa" */
#define QIN_AW87339_L	1	/* 0x58, "awinic,aw87339_pa_receiver", also the earpiece */

/* Both may sleep and return -ENODEV when the amp was not found. */
int qin_aw87339_set_speaker(int amp, bool on);
int qin_aw87339_set_receiver(bool on);

#endif
