/*
 * report.h: ECE 361, Fall 2026, project - the rate-of-change report
 *           (report Q4).
 *
 * The report looks for temperature anomalies: a reading whose
 * temperature is more than the threshold above the reading before it.
 * The first reading has no previous one and is never an anomaly. The
 * threshold is a parameter, so the same function serves the project's
 * 3.0 C rule and any test value.
 *
 * "Tick" in the report means seconds since the first stored reading.
 * The replay always stores tick 0 first, so the trace's tick and the
 * report's tick are the same number.
 *
 * This module reads the store through store.h only. It never looks at
 * the tree's nodes and never calls anything but store_walk and
 * store_count.
 */
#ifndef REPORT_H
#define REPORT_H

#include <stdio.h> /* FILE */

#include "store.h" /* store_t, record_t */

/*
 * report_rate - print every rate-of-change anomaly, in time order.
 *
 * Takes:   out, where to print; s, the store to read; threshold, the
 *          rise in degrees C that is still allowed. A change exactly
 *          equal to the threshold is not an anomaly: the rule says
 *          "more than".
 * Returns: the number of anomalies printed, or -1 when out or s is
 *          NULL. When there are no anomalies the function prints one
 *          line saying so.
 * Assumes: out is open for writing. The store's in-order walk is
 *          grouped by state, so the function first copies the records
 *          into a local array and sorts that array by timestamp; the
 *          comparison is therefore against the previous reading in
 *          time, as the rule requires.
 */
int report_rate(FILE *out, const store_t *s, float threshold);

#endif /* REPORT_H */
