 // SPDX-License-Identifier: GPL-2.0-only
 //
 // nwm: A naive X tiling window manager
 // Authored by Nour Nawar <nournawar5@gmail.com>

#ifndef __NWM_H
#define __NWM_H

// Mod key selection (set this to your prefered modifier key)
// Options: ControlMask, ShiftMask, Mod1Mask, Mod2Mask, Mod3Mask, Mod4Mask
#define MODKEY ControlMask

// Prototypes
void check_other_wm(void);
void map_wm_window(void);
void setup(void);
void die(void);
void run(void);

#endif				// __NWM_H
