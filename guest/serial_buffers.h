#ifndef LAMBO_GUEST_SERIAL_BUFFERS_H
#define LAMBO_GUEST_SERIAL_BUFFERS_H

/* The 64-byte transfer blocks of the serial interface: one for reading the
 * controllers, one for everything else. guest/serial_ports.c sends them. */
#define PAD_BUFFER 0x8011c640u
#define ACCESSORY_BUFFER 0x8011c6d0u

#endif
