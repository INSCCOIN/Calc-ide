/* xfer.h - file transfer over USB serial (see tools/calcxfer.py) */
#ifndef XFER_H
#define XFER_H
int xfer_serve(void);
int xfer_serve_wifi(void);   /* the same over TCP (Pico 2 W) */
#endif
