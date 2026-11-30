/*
 * clock.h: ECE 361, Fall 2026, project - the device's clock.
 *
 * The device keeps time like a Unix computer: one time_t, the number of
 * seconds since 1 January 1970, 00:00:00 UTC. The scenario gives the
 * start time and every tick adds one second.
 *
 * This tiny module exists so the clock rule has one home and can be
 * tested on its own: gmtime() breaks a time_t into UTC date and time,
 * and strftime() formats it as 2026-10-06 08:00:46. All times are UTC,
 * so a trace is the same on every computer whatever its time zone.
 */
#ifndef CLOCK_H
#define CLOCK_H

#include <stddef.h> /* size_t */
#include <time.h>   /* time_t */

/*
 * clock_format - write a timestamp as "YYYY-MM-DD HH:MM:SS" in UTC.
 *
 * Takes:   now, the timestamp to format; buf, where to write the text;
 *          len, the size of buf.
 * Returns: 0 on success; nonzero when now cannot be converted (some
 *          32-bit implementations refuse dates outside their range) or
 *          when the text does not fit in buf.
 * Assumes: buf is not NULL and len is greater than 0. The output is
 *          always UTC, never the computer's local time zone.
 */
int clock_format(time_t now, char *buf, size_t len);

#endif /* CLOCK_H */
