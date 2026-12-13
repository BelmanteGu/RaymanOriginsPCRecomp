/* Online co-op (netplay_session.c, netplay.c): what the rest of the runtime calls. */
#ifndef NETPLAY_H
#define NETPLAY_H

#include <stdint.h>

typedef struct { uint16_t buttons; uint8_t lt, rt; int16_t lx, ly, rx, ry; } NetPad;   /* an XINPUT_GAMEPAD */

void net_init(void);                 /* process.c, before the game starts: USF_NET's session (blocks until it starts) */
int net_active(void);                /* a session is running: the game's input comes only from net_pad */
int net_local_slot(void);
int net_players(void);                /* players in the session (2-4), 0 without one */
int net_pad(uint32_t slot, NetPad *o);   /* player slot's pad for the current frame; 0 = not in the session */
void net_frame(void);                /* at each Present: send this frame's local pad, wait for everyone's */
void usf_local_pad(NetPad *o);       /* hle_xinput.c: this PC's player (keyboard, pad 0, touch, USF_INPUT) */

#endif
