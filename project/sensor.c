/*
 * sensor.c: ECE 361, Fall 2026, project - the sensor module.
 *
 * The module reads the two 20-bit sensor registers of iom361, converts
 * each raw value with the formula from the register table, rounds the
 * result to one decimal place, and stores the caller's timestamp with
 * the two values.
 *
 * Two rules are visible in the code below:
 *   - a failed read returns the iom361 return code and changes *out
 *     not at all, so the caller never sees a half-updated reading;
 *   - no printf and no _iom361_set_... calls: printing is the caller's
 *     job, and on a real board the test hooks would not exist.
 *
 * The conversion is based on the hw06 sensor module, with the register
 * block passed in instead of kept as a global.
 */

#include "sensor.h"
#include "iom361_r4.h"

#include <stddef.h> /* NULL */

/* The registers are 20 bits wide (0..1048575). The conversion formulas
   divide by 2^20 = 1048576, the value that maps full scale to 1.0. */
#define SENSOR_FULL_SCALE 1048576.0

/* Mask for bits 19..0: keeps the raw reading and drops whatever the
   top 12 bits of the 32-bit register happen to hold. */
#define SENSOR_RAW_MASK   0x000FFFFFu

/*
 * round_tenth - round a converted sensor value to the nearest 0.1.
 *
 * Why the +0.5 / -0.5 dance: casting a double to int truncates toward
 * zero, so adding 0.5 first lands positive values on the nearest
 * integer, and subtracting 0.5 does the same for negative ones (the
 * temperature formula can go down to -50). Scaling by 10 first means
 * "the nearest integer" is "the nearest tenth".
 *
 * The 20-bit raw value can never push the scaled number past about
 * 1500 in either direction, so int is plenty wide for the cast.
 */
static float round_tenth(double v)
{
    double scaled;

    scaled = v * 10.0;

    if (scaled >= 0.0)
    {
        scaled = scaled + 0.5;
    }
    else
    {
        scaled = scaled - 0.5;
    }

    return ((float) ((int) scaled)) / 10.0f;
}

int sensor_read(uint32_t *base, time_t now, reading_t *out)
{
    int rc;
    uint32_t raw_temp;
    uint32_t raw_humid;
    double temp_c;
    double rh_pct;

    /* out is a caller bug, but check anyway so a NULL cannot crash the
       whole replay. There is no sensible reading to report, so fail. */
    if (out == NULL)
    {
        return 1;
    }

    /* Read both registers first. If either read fails, return its code
       right away: *out has not been touched yet, which is exactly the
       "then it changes nothing" rule from the interface. */
    rc = 0;
    raw_temp = iom361_readReg(base, TEMP_REG, &rc);
    if (rc != 0)
    {
        return rc;
    }

    rc = 0;
    raw_humid = iom361_readReg(base, HUMID_REG, &rc);
    if (rc != 0)
    {
        return rc;
    }

    /* Keep bits 19..0 of each reading: that is where the 20-bit raw
       value lives, as the register table in iom361_r4.h says. */
    raw_temp = raw_temp & SENSOR_RAW_MASK;
    raw_humid = raw_humid & SENSOR_RAW_MASK;

    /* The formulas from iom361_r4.h, computed in double so the
       rounding below sees every digit the register can express. */
    temp_c = ((double) raw_temp) / SENSOR_FULL_SCALE * 200.0 - 50.0;
    rh_pct = ((double) raw_humid) / SENSOR_FULL_SCALE * 100.0;

    /* Only now, with both values safely in hand, update the caller's
       struct - all three fields at once. */
    out->stamp = now;
    out->temp_c = round_tenth(temp_c);
    out->rh = round_tenth(rh_pct);

    return 0;
}
