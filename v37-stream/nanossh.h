/*
 * nanossh.h - Nano SSH Server, portable core (v37-stream).
 *
 * The core (nanossh.c) is ISO C99.  It uses <stdint.h>, <stddef.h>,
 * memcpy(), memset() and the three functions declared at "provided by
 * the platform" below: no floating point, no setjmp(), no division, no
 * other library function.  It makes no assumption about byte order,
 * alignment or the signedness of char, uses uint64_t, uses no heap and
 * keeps persistent state in static storage, about 1.5 KiB, one
 * connection at a time.  Packets of any length up to NANOSSH_MAXPKT
 * pass through it; after the client's KEXINIT, a payload of more than
 * 272 bytes (the longest the server parses is 55) ends the connection.
 *
 * To port it, write net_read(), net_write() and rng_bytes() for your
 * network stack and random number generator (../v35-slim/net_posix.c
 * does it for sockets) and call the core like this:
 *
 *      (bring the network up and start listening)
 *      nanossh_init();
 *      for (;;) {
 *              (wait for a TCP connection)
 *              nanossh_serve();
 *              (close the connection)
 *      }
 *
 * It is slow: all its arithmetic is done a byte at a time (see nanossh.c).
 * A login takes half a second on a PC; expect a minute on a processor a
 * hundred times slower.
 */
#ifndef NANOSSH_H
#define NANOSSH_H

/* A platform's own settings, from a file named on the command line
 * (-DNANOSSH_CONFIG_FILE='"file.h"'); read before anything else, so that
 * it can also say how the C library's headers are to be read. */
#ifdef NANOSSH_CONFIG_FILE
#include NANOSSH_CONFIG_FILE
#endif

#include <stddef.h>
#include <stdint.h>

/* ---- provided by the core ---- */

/* Once, before the first connection: generates the host key (a new one
 * at every start).  Needs rng_bytes(). */
void nanossh_init(void);

/* Serve the connection that net_read()/net_write() talk to, from the
 * version exchange to "Hello World"; returns when the client has closed
 * it or as soon as anything goes wrong.  The caller closes it. */
void nanossh_serve(void);

/* ---- provided by the platform ---- */

/* Read up to n bytes (n > 0) from the connection into buf, blocking until
 * at least one is there.  Returns how many were read; 0 or a negative
 * value means end of file or an error and ends nanossh_serve(). */
int net_read(uint8_t *buf, unsigned n);

/* Write up to n bytes (n > 0) of buf to the connection.  Returns how many
 * were written; 0 or a negative value ends the connection: from then on
 * nanossh_serve() neither reads nor writes, and returns. */
int net_write(const uint8_t *buf, unsigned n);

/* Fill buf with n bytes (at most 32) from a cryptographically secure
 * random number generator.  The host key and every signature depend on
 * it: a poor generator gives the host key away. */
void rng_bytes(uint8_t *buf, unsigned n);

/* ---- configuration (with -D, or in NANOSSH_CONFIG_FILE) ---- */

/* The largest packet_length accepted.  Packets are not stored whole, so
 * the limit costs no memory: it ends a connection at once whose length
 * word is absurd - corrupted, say - rather than waiting for bytes that
 * will never come.  The default is RFC 4253's 35000. */
#ifndef NANOSSH_MAXPKT
#define NANOSSH_MAXPKT 35000u
#endif
#if NANOSSH_MAXPKT < 512 || NANOSSH_MAXPKT > 0x7fffffffu
#error "NANOSSH_MAXPKT out of range"
#endif

#endif /* NANOSSH_H */
