/*
 * report.c: ECE 361, Fall 2026, project - the rate-of-change report.
 *
 * The store's key is state first, timestamp second, so its in-order
 * walk is grouped by state and is NOT one global time line. The report
 * needs "the reading before this one" in time, so it does two things:
 *
 *   1. store_walk copies every record into a local array;
 *   2. an insertion sort puts that array in timestamp order (the array
 *      is at most STORE_RECORDS = 256 entries, so the simple sort is
 *      plenty and reads more clearly than qsort).
 *
 * Then one pass compares each temperature with the previous one and
 * prints the anomalies. The first record is kept as the baseline for
 * the tick numbers and is never compared with anything.
 */

#include "report.h"

#include <stddef.h> /* NULL */

/*
 * A rise is an anomaly when it is more than the threshold. Sensor
 * readings are rounded to 0.1, but they are floats, so a mathematical
 * 3.0 can land a hair above 3.0 in binary (for example 23.3 - 20.3).
 * The small epsilon keeps "exactly at the threshold" from being
 * reported by accident.
 */
#define REPORT_EPSILON 0.0001

/* The collector: a fixed array plus its fill level, passed to
   store_walk as the void * argument. */
typedef struct {
    record_t recs[STORE_RECORDS];
    int      n;
} collect_t;

/*
 * collect_one - the store_walk callback: copy one record.
 *
 * The store never holds more than STORE_RECORDS records, so the bound
 * check can never fire in a correct program; it is here so a future
 * larger STORE_RECORDS cannot overflow this array silently.
 */
static void collect_one(const record_t *rec, void *arg)
{
    collect_t *c;

    c = (collect_t *) arg;

    if (c->n < STORE_RECORDS)
    {
        c->recs[c->n] = *rec;
        c->n = c->n + 1;
    }
}

/*
 * sort_by_time - insertion sort the collected records by timestamp.
 *
 * For i from 1 to n-1, take recs[i] and slide it left while the record
 * before it is later in time. The records are only moved, never
 * changed, and equal timestamps keep their relative order.
 */
static void sort_by_time(collect_t *c)
{
    int i;
    int j;
    record_t key;

    for (i = 1; i < c->n; i++)
    {
        key = c->recs[i];
        j = i - 1;

        while (j >= 0 && c->recs[j].reading.stamp > key.reading.stamp)
        {
            c->recs[j + 1] = c->recs[j];
            j = j - 1;
        }

        c->recs[j + 1] = key;
    }
}

int report_rate(FILE *out, const store_t *s, float threshold)
{
    collect_t collected;
    int i;
    int anomalies;
    time_t base;
    long tick;
    double change;

    if (out == NULL || s == NULL)
    {
        return -1;
    }

    collected.n = 0;
    store_walk(s, collect_one, &collected);

    if (collected.n == 0)
    {
        fprintf(out, "no rate-of-change anomalies\n");
        return 0;
    }

    sort_by_time(&collected);

    /* The first record is the time baseline. It is never an anomaly:
       there is no reading before it to compare with. */
    base = collected.recs[0].reading.stamp;
    anomalies = 0;

    for (i = 1; i < collected.n; i++)
    {
        change = (double) collected.recs[i].reading.temp_c
               - (double) collected.recs[i - 1].reading.temp_c;

        if (change > (double) threshold + REPORT_EPSILON)
        {
            tick = (long) (collected.recs[i].reading.stamp - base);
            fprintf(out, "ANOMALY tick=%ld temp=%.1f rh=%.1f change=+%.1f\n",
                    tick,
                    collected.recs[i].reading.temp_c,
                    collected.recs[i].reading.rh,
                    change);
            anomalies = anomalies + 1;
        }
    }

    if (anomalies == 0)
    {
        fprintf(out, "no rate-of-change anomalies\n");
    }

    return anomalies;
}
