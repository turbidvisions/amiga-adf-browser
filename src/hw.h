/*
 * hw.h: hardware layer, implemented by hw_amiga.c.
 */
#ifndef HW_H
#define HW_H

#include "common.h"

/* --- System --- */
/* Allocates the largest free block of any memory. Only before hw_takeover(). */
void *exec_grab(uint32_t *size);
void hw_takeover(void);            /* shuts off the OS, installs our display */
void hw_set_display(const uint8_t *bitplane, const uint16_t *copper);
void hw_wait_frame(void);          /* waits for the next video frame */
void hw_delay_ms(unsigned ms);
void hw_reboot(void);              /* "magic" reset (Kickstart is kept) */

/* --- Drive DF0: (the Gotek) --- */
void hw_drive_on(void);
void hw_drive_off(void);
int  hw_track0(void);              /* 1 if the head is at cylinder 0 */
void hw_step(int inward);          /* one step (inward=1: to higher cylinders) */
void hw_settle(void);              /* settling delay after a seek */
/* Raw MFM read (sync 0x4489) of nwords 16-bit words, in the background. */
void hw_read_start(uint16_t *buf, unsigned nwords);
/* Waits until more than `have` words have arrived and returns how many there
 * are. Returns `have` if no more will come (end of read or 1.2 s of silence).
 * Start with 0 and pass back the last result. */
unsigned hw_read_wait(unsigned have);
void hw_read_stop(void);
/* Immediate raw MFM write (does not wait for the index). 0 = OK */
int  hw_write_raw(const uint16_t *buf, unsigned nwords);

/* --- Input --- */
enum {
    KEY_NONE = 0, KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT,
    KEY_FIRE, KEY_HOME, KEY_END, KEY_RESCAN, KEY_F1, KEY_F5, KEY_F10,
    KEY_PGUP, KEY_PGDN
};
/* Returns an action (keyboard or joystick in port 2, with repeat). */
int hw_input(void);

#endif
