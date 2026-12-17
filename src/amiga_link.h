#ifndef XTR_AMIGA_LINK_H
#define XTR_AMIGA_LINK_H

#include "menu_ram.h"
#include "race_ram.h"

/* The game owns serial.device only while Link-Up is connected. */
bool xtr_amiga_link_connect(unsigned baud, unsigned role, unsigned mode, const char *number);
void xtr_amiga_link_close(void);
bool xtr_amiga_link_baud(unsigned baud);
bool xtr_amiga_link_send(const void *data, unsigned size);
bool xtr_amiga_link_receive(void *data, unsigned size);
bool xtr_amiga_link_settings(XtrMenuMemory memory);
bool xtr_amiga_link_race_begin(XtrEffectMemory memory);
void xtr_amiga_link_race_controls(XtrEffectMemory memory, uint32_t controls, bool paused);
void xtr_amiga_link_race_end(XtrEffectMemory memory);

#endif
