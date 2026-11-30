/*
 * clock.c: ECE 361, Fall 2026, project - timestamp formatting in UTC.
 *
 * gmtime() is the UTC version of localtime(): it breaks a time_t into
 * year, month, day, hour, minute, second without consulting the
 * computer's time zone. strftime() then lays those fields out as text.
 * Doing it this way (instead of writing the fields by hand) is what the
 * project sheet asks for, and it keeps leap years and month lengths in
 * the C library where they belong.
 */

#include "clock.h"

#include <stddef.h> /* NULL */
#include <time.h>   /* gmtime, strftime, struct tm */

int clock_format(time_t now, char *buf, size_t len)
{
    struct tm *utc;
    size_t written;

    if (buf == NULL || len == 0)
    {
        return 1;
    }

    utc = gmtime(&now);
    if (utc == NULL)
    {
        /* The timestamp is outside what this implementation's time_t
           and struct tm can represent (the classic 32-bit case). */
        return 1;
    }

    /* %Y-%m-%d %H:%M:%S gives 2026-10-06 08:00:00. strftime returns 0
       when the result does not fit, which is the only other failure. */
    written = strftime(buf, len, "%Y-%m-%d %H:%M:%S", utc);
    if (written == 0)
    {
        return 1;
    }

    return 0;
}
