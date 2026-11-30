/*
 * tests/test_project.c: ECE 361, Fall 2026, project - unit tests.
 *
 * One program, one summary line, so `make test` can stop on a failure
 * and tell the reader exactly how many checks passed and failed. The
 * sections follow the project sheet's list:
 *
 *   1. record_compare
 *   2. the clock
 *   3. the store
 *   4. aux (the queue)
 *   5. report
 *   6. the status word
 *   7. the sensor conversion
 *   8. the state machine table
 *
 * Scenario tests live in scenarios/ and are run by tests/regress.sh.
 *
 * Build and run, from project/ under WSL:
 *     wsl -d Ubuntu -- sh -c "cd /mnt/c/ECE361_C/project && make test"
 */

#include "aux.h"
#include "clock.h"
#include "fsm.h"
#include "iom361_r4.h"
#include "report.h"
#include "sensor.h"
#include "store.h"

#include <stdio.h>  /* printf, tmpfile, fgets, fflush, rewind, fclose */
#include <string.h> /* strcmp, strstr */

/* How many checks have run, and how many printed FAIL. */
static int g_tests = 0;
static int g_failures = 0;

/* ------------------------------------------------------------------ *
 * Small check helpers                                                *
 * ------------------------------------------------------------------ */

static void check(int ok, const char *what)
{
    g_tests = g_tests + 1;

    if (ok)
    {
        printf("PASS  %s\n", what);
    }
    else
    {
        printf("FAIL  %s\n", what);
        g_failures = g_failures + 1;
    }
}

static void check_int(const char *what, int want, int got)
{
    g_tests = g_tests + 1;

    if (want == got)
    {
        printf("PASS  %s\n", what);
    }
    else
    {
        printf("FAIL  %s: expected %d, got %d\n", what, want, got);
        g_failures = g_failures + 1;
    }
}

static void check_long(const char *what, long want, long got)
{
    g_tests = g_tests + 1;

    if (want == got)
    {
        printf("PASS  %s\n", what);
    }
    else
    {
        printf("FAIL  %s: expected %ld, got %ld\n", what, want, got);
        g_failures = g_failures + 1;
    }
}

static void check_float(const char *what, float want, float got)
{
    float difference;

    g_tests = g_tests + 1;

    difference = want - got;
    if (difference < 0.0f)
    {
        difference = -difference;
    }

    /* Readings are rounded to 0.1, so 0.05 is a generous tolerance. */
    if (difference <= 0.05f)
    {
        printf("PASS  %s\n", what);
    }
    else
    {
        printf("FAIL  %s: expected %.1f, got %.1f\n", what, want, got);
        g_failures = g_failures + 1;
    }
}

static void check_text(const char *what, const char *want, const char *got)
{
    g_tests = g_tests + 1;

    if (strcmp(want, got) == 0)
    {
        printf("PASS  %s\n", what);
    }
    else
    {
        printf("FAIL  %s: expected \"%s\", got \"%s\"\n", what, want, got);
        g_failures = g_failures + 1;
    }
}

/* Build a record with the fields the tests care about. */
static record_t make_record(turnstile_state_t state, time_t stamp, float temp)
{
    record_t rec;

    rec.reading.stamp = stamp;
    rec.reading.temp_c = temp;
    rec.reading.rh = 50.0f;
    rec.state = state;
    rec.status = 0;

    return rec;
}

/* The store_walk callback: collect records in a fixed array. */
typedef struct {
    record_t recs[32];
    int      n;
} walk_result_t;

static void collect_walk(const record_t *rec, void *arg)
{
    walk_result_t *result;

    result = (walk_result_t *) arg;

    if (result->n < 32)
    {
        result->recs[result->n] = *rec;
        result->n = result->n + 1;
    }
}

/*
 * run_report - put n records in a fresh store, run report_rate into a
 * temporary file, and copy the file's text into out.
 *
 * Returns report_rate's answer, or -2 when the temporary file or the
 * store could not be made (-1 is a legitimate report answer for NULL
 * arguments, so it cannot double as "setup failed").
 */
static int run_report(const record_t *recs, int n, float threshold,
                      char *out, size_t out_len)
{
    store_t *s;
    FILE *fp;
    int i;
    int result;
    size_t used;

    s = store_create();
    if (s == NULL)
    {
        return -2;
    }

    for (i = 0; i < n; i++)
    {
        if (store_insert(s, &recs[i]) != 0)
        {
            store_destroy(s);
            return -2;
        }
    }

    fp = tmpfile();
    if (fp == NULL)
    {
        store_destroy(s);
        return -2;
    }

    result = report_rate(fp, s, threshold);
    fflush(fp);
    rewind(fp);

    used = 0;
    out[0] = '\0';
    while (used + 1 < out_len && fgets(out + used, (int) (out_len - used), fp)
           != NULL)
    {
        used = strlen(out);
    }

    fclose(fp);
    store_destroy(s);

    return result;
}

/* ------------------------------------------------------------------ *
 * 1. record_compare                                                 *
 * ------------------------------------------------------------------ */

static void test_record_compare(void)
{
    record_t a;
    record_t b;

    printf("\n---- record_compare ----\n");

    /* Same state, different timestamps: the earlier one comes first. */
    a = make_record(ST_LOCKED, (time_t) 10, 20.0f);
    b = make_record(ST_LOCKED, (time_t) 20, 20.0f);
    check(record_compare(&a, &b) < 0,
          "same state, earlier timestamp compares before later");
    check(record_compare(&b, &a) > 0,
          "same state, later timestamp compares after earlier");

    /* Different states, same timestamp: the state decides. */
    a = make_record(ST_LOCKED, (time_t) 10, 20.0f);
    b = make_record(ST_UNLOCKED, (time_t) 10, 20.0f);
    check(record_compare(&a, &b) < 0,
          "different states, same timestamp: LOCKED before UNLOCKED");
    check(record_compare(&b, &a) > 0,
          "different states, same timestamp: UNLOCKED after LOCKED");

    /* Equal on the key, even when the readings differ. */
    a = make_record(ST_PASSING, (time_t) 5, 20.0f);
    b = make_record(ST_PASSING, (time_t) 5, 30.0f);
    check_int("equal state and timestamp compare equal", 0,
              record_compare(&a, &b));
}

/* ------------------------------------------------------------------ *
 * 2. the clock                                                      *
 * ------------------------------------------------------------------ */

static void test_clock(void)
{
    char buf[32];

    printf("\n---- clock ----\n");

    check_int("clock_format succeeds",
              0, clock_format((time_t) 1791273600, buf, sizeof buf));
    check_text("the start time prints as given",
               "2026-10-06 08:00:00", buf);

    check_int("59 seconds later succeeds",
              0, clock_format((time_t) 1791273659, buf, sizeof buf));
    check_text("59 seconds later prints 08:00:59",
               "2026-10-06 08:00:59", buf);

    check_int("last second of the day",
              0, clock_format((time_t) 1791331199, buf, sizeof buf));
    check_text("23:59:59 stays on its own date",
               "2026-10-06 23:59:59", buf);

    check_int("one second after 23:59:59",
              0, clock_format((time_t) 1791331200, buf, sizeof buf));
    check_text("one second after 23:59:59 is the next day",
               "2026-10-07 00:00:00", buf);

    check_int("last second of 28 February 2027",
              0, clock_format((time_t) 1803859199, buf, sizeof buf));
    check_text("28 February 2027 to 1 March: first side",
               "2027-02-28 23:59:59", buf);

    check_int("first second of 1 March 2027",
              0, clock_format((time_t) 1803859200, buf, sizeof buf));
    check_text("28 February 2027 to 1 March: second side",
               "2027-03-01 00:00:00", buf);

    /* A buffer that is too small must be refused, not overflowed. */
    check(clock_format((time_t) 1791273600, buf, 4) != 0,
          "a buffer that is too small is refused");
}

/* ------------------------------------------------------------------ *
 * 3. the store                                                      *
 * ------------------------------------------------------------------ */

static void test_store(void)
{
    store_t *s;
    record_t rec;
    const record_t *found;
    walk_result_t walk;
    int i;

    printf("\n---- store ----\n");

    /* Destroying an empty store and NULL is safe. */
    s = store_create();
    check(s != NULL, "store_create makes an empty store");
    check_int("an empty store counts 0", 0, store_count(s));
    check_int("an empty store has height 0", 0, store_height(s));
    store_destroy(s);
    store_destroy(NULL);
    check(1, "destroying an empty store and NULL does not crash");

    /* Insert into an empty tree. */
    s = store_create();
    rec = make_record(ST_LOCKED, (time_t) 100, 20.0f);
    check_int("insert into an empty tree succeeds", 0,
              store_insert(s, &rec));
    check_int("one insert gives count 1", 1, store_count(s));
    check_int("one insert gives height 1", 1, store_height(s));

    /* A second, later key goes to the right: count 2, height 2. */
    rec = make_record(ST_LOCKED, (time_t) 200, 21.0f);
    check_int("second insert succeeds", 0, store_insert(s, &rec));
    check_int("two inserts give count 2", 2, store_count(s));
    check_int("two increasing inserts give height 2", 2, store_height(s));

    /* Find a record that is there and one that is not. */
    found = store_find(s, ST_LOCKED, (time_t) 100);
    check(found != NULL, "find a record that is there");
    if (found != NULL)
    {
        check_float("the found record has the right temperature",
                    20.0f, found->reading.temp_c);
    }

    check(store_find(s, ST_LOCKED, (time_t) 300) == NULL,
          "find a record that is not there returns NULL");
    check(store_find(s, ST_UNLOCKED, (time_t) 100) == NULL,
          "find with the wrong state returns NULL");

    /* Duplicate keys are refused. */
    rec = make_record(ST_LOCKED, (time_t) 100, 99.0f);
    check(store_insert(s, &rec) != 0, "a duplicate key is refused");
    check_int("the refused duplicate changed nothing", 2, store_count(s));

    store_destroy(s);

    /* The in-order walk: state first, timestamp second. */
    s = store_create();
    rec = make_record(ST_UNLOCKED, (time_t) 100, 20.0f);
    store_insert(s, &rec);
    rec = make_record(ST_LOCKED, (time_t) 200, 20.0f);
    store_insert(s, &rec);
    rec = make_record(ST_PASSING, (time_t) 50, 20.0f);
    store_insert(s, &rec);
    rec = make_record(ST_LOCKED, (time_t) 100, 20.0f);
    store_insert(s, &rec);
    rec = make_record(ST_VIOLATION, (time_t) 10, 20.0f);
    store_insert(s, &rec);

    walk.n = 0;
    store_walk(s, collect_walk, &walk);
    check_int("the walk visits every record", 5, walk.n);

    if (walk.n == 5)
    {
        check_int("walk 1 is LOCKED/100", ST_LOCKED,
                  (int) walk.recs[0].state);
        check_long("walk 1 timestamp", 100,
                   (long) walk.recs[0].reading.stamp);
        check_int("walk 2 is LOCKED/200", ST_LOCKED,
                  (int) walk.recs[1].state);
        check_long("walk 2 timestamp", 200,
                   (long) walk.recs[1].reading.stamp);
        check_int("walk 3 is UNLOCKED/100", ST_UNLOCKED,
                  (int) walk.recs[2].state);
        check_int("walk 4 is PASSING/50", ST_PASSING,
                  (int) walk.recs[3].state);
        check_int("walk 5 is VIOLATION/10", ST_VIOLATION,
                  (int) walk.recs[4].state);
    }

    store_destroy(s);

    /* 100 inserts in increasing key order make a right-leaning chain:
       count 100, height 100. This also checks that the fixed node pool
       is large enough. */
    s = store_create();
    for (i = 0; i < 100; i++)
    {
        rec = make_record(ST_LOCKED, (time_t) i, 20.0f);
        if (store_insert(s, &rec) != 0)
        {
            break;
        }
    }
    check_int("100 inserts all succeed", 100, store_count(s));
    check_int("100 increasing inserts give height 100", 100,
              store_height(s));
    store_destroy(s);
}

/* ------------------------------------------------------------------ *
 * 4. aux (the queue)                                                *
 * ------------------------------------------------------------------ */

static void test_aux(void)
{
    aux_t *q;
    long tick;

    printf("\n---- aux ----\n");

    q = aux_create();
    check(q != NULL, "aux_create makes a queue");
    check(aux_is_empty(q), "a new queue is empty");
    check(!aux_is_full(q), "a new queue is not full");
    check_int("a new queue counts 0", 0, aux_count(q));
    check_int("a new queue has rejected 0", 0, aux_rejected(q));

    /* Dequeue from an empty queue fails and leaves *tick alone. */
    tick = 777;
    check_int("dequeue from an empty queue fails", -1,
              aux_dequeue(q, &tick));
    check_long("a failed dequeue leaves the tick alone", 777, tick);
    check_int("peek on an empty queue fails", -1, aux_peek(q, &tick));
    check_long("a failed peek leaves the tick alone", 777, tick);

    /* Fill it. */
    check_int("enqueue 10", 0, aux_enqueue(q, 10));
    check_int("enqueue 20", 0, aux_enqueue(q, 20));
    check_int("enqueue 30", 0, aux_enqueue(q, 30));
    check_int("enqueue 40", 0, aux_enqueue(q, 40));
    check_int("enqueue 50", 0, aux_enqueue(q, 50));
    check_int("a full queue counts 5", 5, aux_count(q));
    check(aux_is_full(q), "the queue reports full");
    check(!aux_is_empty(q), "the queue reports not empty");

    /* One more is rejected and counted, and leaves the entries alone. */
    check(aux_enqueue(q, 60) != 0, "the sixth coin is rejected");
    check_int("the rejected coin is counted", 1, aux_rejected(q));
    check_int("the rejected coin did not enter the queue", 5,
              aux_count(q));
    check_int("peek still shows the first coin", 0, aux_peek(q, &tick));
    check_long("peek returns tick 10", 10, tick);

    /* First in, first out. */
    check_int("dequeue 10", 0, aux_dequeue(q, &tick));
    check_long("first out is 10", 10, tick);
    check_int("dequeue 20", 0, aux_dequeue(q, &tick));
    check_long("second out is 20", 20, tick);
    check_int("dequeue 30", 0, aux_dequeue(q, &tick));
    check_long("third out is 30", 30, tick);
    check_int("dequeue 40", 0, aux_dequeue(q, &tick));
    check_long("fourth out is 40", 40, tick);
    check_int("dequeue 50", 0, aux_dequeue(q, &tick));
    check_long("fifth out is 50", 50, tick);
    check(aux_is_empty(q), "the queue is empty after five dequeues");
    check_int("dequeue from a drained queue fails", -1,
              aux_dequeue(q, &tick));

    aux_destroy(q);

    /* The ring wraps: fill, remove three, add three, and read the
       remaining old entries before the new ones. */
    q = aux_create();
    aux_enqueue(q, 1);
    aux_enqueue(q, 2);
    aux_enqueue(q, 3);
    aux_enqueue(q, 4);
    aux_enqueue(q, 5);

    aux_dequeue(q, &tick); /* 1 */
    aux_dequeue(q, &tick); /* 2 */
    aux_dequeue(q, &tick); /* 3 */

    aux_enqueue(q, 6);
    aux_enqueue(q, 7);
    aux_enqueue(q, 8);
    check_int("a wrapped queue counts 5 again", 5, aux_count(q));

    check_int("wrapped dequeue 1", 0, aux_dequeue(q, &tick));
    check_long("wrapped first out is 4", 4, tick);
    check_int("wrapped dequeue 2", 0, aux_dequeue(q, &tick));
    check_long("wrapped second out is 5", 5, tick);
    check_int("wrapped dequeue 3", 0, aux_dequeue(q, &tick));
    check_long("wrapped third out is 6", 6, tick);
    check_int("wrapped dequeue 4", 0, aux_dequeue(q, &tick));
    check_long("wrapped fourth out is 7", 7, tick);
    check_int("wrapped dequeue 5", 0, aux_dequeue(q, &tick));
    check_long("wrapped fifth out is 8", 8, tick);

    aux_destroy(q);
    aux_destroy(NULL);
    check(1, "destroying a queue and NULL does not crash");
}

/* ------------------------------------------------------------------ *
 * 5. report                                                         *
 * ------------------------------------------------------------------ */

static void test_report(void)
{
    record_t recs[8];
    char out[512];

    printf("\n---- report ----\n");

    /* A single reading has no previous one and is never an anomaly. */
    recs[0] = make_record(ST_LOCKED, (time_t) 0, 90.0f);
    check_int("a single reading reports no anomalies", 0,
              run_report(recs, 1, 3.0f, out, sizeof out));
    check(strstr(out, "no rate-of-change anomalies") != NULL,
          "the single-reading report says there are no anomalies");

    /* A change exactly at the threshold is not an anomaly. */
    recs[0] = make_record(ST_LOCKED, (time_t) 0, 20.0f);
    recs[1] = make_record(ST_LOCKED, (time_t) 1, 23.0f);
    check_int("a change exactly at the threshold is not an anomaly", 0,
              run_report(recs, 2, 3.0f, out, sizeof out));
    check(strstr(out, "no rate-of-change anomalies") != NULL,
          "the exact-threshold report says there are no anomalies");

    /* No anomalies at all: small rises and falls. */
    recs[0] = make_record(ST_LOCKED, (time_t) 0, 20.0f);
    recs[1] = make_record(ST_LOCKED, (time_t) 1, 22.0f);
    recs[2] = make_record(ST_LOCKED, (time_t) 2, 21.0f);
    check_int("a run without anomalies reports none", 0,
              run_report(recs, 3, 3.0f, out, sizeof out));

    /* One rise above the threshold is an anomaly, with its tick,
       reading, and change. */
    recs[0] = make_record(ST_LOCKED, (time_t) 0, 20.0f);
    recs[1] = make_record(ST_LOCKED, (time_t) 1, 23.1f);
    check_int("a rise above the threshold is an anomaly", 1,
              run_report(recs, 2, 3.0f, out, sizeof out));
    check(strstr(out, "tick=1") != NULL,
          "the anomaly prints its tick");
    check(strstr(out, "temp=23.1") != NULL,
          "the anomaly prints the reading");
    check(strstr(out, "change=+3.1") != NULL,
          "the anomaly prints the change");

    /* The first reading is never an anomaly, even when it is high. */
    recs[0] = make_record(ST_LOCKED, (time_t) 0, 100.0f);
    recs[1] = make_record(ST_LOCKED, (time_t) 1, 20.0f);
    check_int("the first high reading is not an anomaly", 0,
              run_report(recs, 2, 3.0f, out, sizeof out));

    /* The store's walk is state-major, so the report must sort by time
       before comparing. Insert 20.0 at tick 0, 40.0 at tick 10, and
       50.0 at tick 11, with the states scrambled. */
    recs[0] = make_record(ST_LOCKED, (time_t) 10, 40.0f);
    recs[1] = make_record(ST_UNLOCKED, (time_t) 0, 20.0f);
    recs[2] = make_record(ST_UNLOCKED, (time_t) 11, 50.0f);
    check_int("the report sorts by time, not by state", 2,
              run_report(recs, 3, 3.0f, out, sizeof out));
    check(strstr(out, "tick=10") != NULL,
          "the sorted report finds the tick-10 anomaly");
    check(strstr(out, "tick=11") != NULL,
          "the sorted report finds the tick-11 anomaly");
}

/* ------------------------------------------------------------------ *
 * 6. the status word                                                *
 * ------------------------------------------------------------------ */

static void test_status(void)
{
    status_fields_t fields;
    status_fields_t back;
    uint32_t word;

    printf("\n---- status word ----\n");

    /* All fields 0 gives word 0, and no unused bit is set. */
    fields.state = ST_LOCKED;
    fields.unlock = false;
    fields.alarm = false;
    fields.credit = false;
    word = status_pack(&fields);
    check_int("all-zero fields pack to 0", 0, (int) word);
    check((word & ~STATUS_USED_MASK) == 0, "unused bits are 0");

    /* Every field set: state 3 plus all three flag bits = 0x1F. */
    fields.state = ST_VIOLATION;
    fields.unlock = true;
    fields.alarm = true;
    fields.credit = true;
    word = status_pack(&fields);
    check_int("all fields set pack to 0x1F", 0x1F, (int) word);
    check((word & ~STATUS_USED_MASK) == 0, "unused bits stay 0");

    back = status_unpack(word);
    check_int("unpack gives the state back", ST_VIOLATION, (int) back.state);
    check(back.unlock, "unpack gives UNLOCK back");
    check(back.alarm, "unpack gives ALARM back");
    check(back.credit, "unpack gives CREDIT back");

    /* Each state round-trips on its own. */
    fields.state = ST_PASSING;
    fields.unlock = false;
    fields.alarm = false;
    fields.credit = false;
    word = status_pack(&fields);
    back = status_unpack(word);
    check_int("PASSING round-trips", ST_PASSING, (int) back.state);
    check(!back.unlock && !back.alarm && !back.credit,
          "clear flags stay clear through pack/unpack");

    /* Each flag on its own. */
    fields.state = ST_LOCKED;
    fields.unlock = true;
    fields.alarm = false;
    fields.credit = false;
    back = status_unpack(status_pack(&fields));
    check(back.unlock && !back.alarm && !back.credit,
          "UNLOCK alone round-trips");

    fields.unlock = false;
    fields.alarm = true;
    back = status_unpack(status_pack(&fields));
    check(!back.unlock && back.alarm && !back.credit,
          "ALARM alone round-trips");

    fields.alarm = false;
    fields.credit = true;
    back = status_unpack(status_pack(&fields));
    check(!back.unlock && !back.alarm && back.credit,
          "CREDIT alone round-trips");
}

/* ------------------------------------------------------------------ *
 * 7. the sensor                                                     *
 * ------------------------------------------------------------------ */

static void test_sensor(void)
{
    uint32_t *base;
    int rc;
    reading_t r;
    reading_t kept;

    printf("\n---- sensor ----\n");

    rc = 0;
    base = iom361_initialize(3, 2, &rc);
    if (base == NULL || rc != 0)
    {
        check(0, "iom361_initialize for the sensor tests");
        return;
    }
    iom361_set_display(false);

    /* 0 C, 50 %RH. */
    _iom361_set_sensor1(0.0f, 50.0f);
    rc = sensor_read(base, (time_t) 12345, &r);
    check_int("sensor_read at 0 C succeeds", 0, rc);
    check_long("sensor_read stamps the timestamp", 12345, (long) r.stamp);
    check_float("0 C reads back as 0.0", 0.0f, r.temp_c);
    check_float("50 %RH reads back as 50.0", 50.0f, r.rh);

    /* 100 C, 0 %RH. */
    _iom361_set_sensor1(100.0f, 0.0f);
    rc = sensor_read(base, (time_t) 20000, &r);
    check_int("sensor_read at 100 C succeeds", 0, rc);
    check_float("100 C reads back as 100.0", 100.0f, r.temp_c);
    check_float("0 %RH reads back as 0.0", 0.0f, r.rh);

    /* The fire threshold, exactly. */
    _iom361_set_sensor1(60.0f, 75.0f);
    rc = sensor_read(base, (time_t) 30000, &r);
    check_int("sensor_read at 60 C succeeds", 0, rc);
    check_float("60 C reads back as 60.0", 60.0f, r.temp_c);
    check_float("75 %RH reads back as 75.0", 75.0f, r.rh);

    /* A failed read changes nothing at all. */
    kept.stamp = (time_t) 777;
    kept.temp_c = 1.5f;
    kept.rh = 2.5f;

    rc = sensor_read(NULL, (time_t) 999, &kept);
    check(rc != 0, "a failed sensor read returns nonzero");
    check_long("a failed read leaves the timestamp alone", 777,
               (long) kept.stamp);
    check_float("a failed read leaves the temperature alone", 1.5f,
                kept.temp_c);
    check_float("a failed read leaves the humidity alone", 2.5f, kept.rh);
}

/* ------------------------------------------------------------------ *
 * 8. the state machine                                              *
 * ------------------------------------------------------------------ */

static void test_fsm(void)
{
    turnstile_state_t next;
    turnstile_action_t action;
    int state;
    int event;
    int complete;

    printf("\n---- fsm ----\n");

    next = fsm_step(ST_LOCKED, E_COIN, &action);
    check_int("LOCKED + COIN goes to UNLOCKED", ST_UNLOCKED, (int) next);
    check_int("LOCKED + COIN unlocks", A_UNLOCK, (int) action);

    next = fsm_step(ST_LOCKED, E_PUSH, &action);
    check_int("LOCKED + PUSH goes to VIOLATION", ST_VIOLATION, (int) next);
    check_int("LOCKED + PUSH raises the alarm", A_ALARM, (int) action);

    next = fsm_step(ST_UNLOCKED, E_PUSH, &action);
    check_int("UNLOCKED + PUSH goes to PASSING", ST_PASSING, (int) next);
    check_int("UNLOCKED + PUSH starts the passage", A_PASS, (int) action);

    next = fsm_step(ST_PASSING, E_PASS_DONE, &action);
    check_int("PASSING + PASS_DONE goes to LOCKED", ST_LOCKED, (int) next);
    check_int("PASSING + PASS_DONE ends the passage", A_END_PASS,
              (int) action);

    next = fsm_step(ST_PASSING, E_PUSH, &action);
    check_int("PASSING + PUSH stays in PASSING", ST_PASSING, (int) next);
    check_int("PASSING + PUSH is ignored", A_NONE, (int) action);

    next = fsm_step(ST_VIOLATION, E_RESET, &action);
    check_int("VIOLATION + RESET goes to LOCKED", ST_LOCKED, (int) next);
    check_int("VIOLATION + RESET clears the alarm", A_RESET, (int) action);

    next = fsm_step(ST_LOCKED, E_CREDIT_READY, &action);
    check_int("LOCKED + CREDIT_READY goes to UNLOCKED", ST_UNLOCKED,
              (int) next);
    check_int("LOCKED + CREDIT_READY takes a coin", A_CREDIT, (int) action);

    next = fsm_step(ST_VIOLATION, E_FIRE, &action);
    check_int("FIRE from VIOLATION fails open", ST_UNLOCKED, (int) next);
    check_int("FIRE action", A_FIRE, (int) action);

    next = fsm_step(ST_UNLOCKED, E_FIRE_CLEAR, &action);
    check_int("FIRE_CLEAR goes back to LOCKED", ST_LOCKED, (int) next);
    check_int("FIRE_CLEAR action", A_FIRE_CLEAR, (int) action);

    next = fsm_step(ST_UNLOCKED, E_INTERLOCK, &action);
    check_int("INTERLOCK forces LOCKED", ST_LOCKED, (int) next);
    check_int("INTERLOCK action", A_INTERLOCK, (int) action);

    /* Every cell must have been written: no A_UNDEFINED anywhere. */
    complete = 1;
    for (state = 0; state <= ST_VIOLATION; state++)
    {
        for (event = 0; event < N_EVENTS; event++)
        {
            next = fsm_step((turnstile_state_t) state,
                            (turnstile_event_t) event, &action);
            if (action == A_UNDEFINED || action >= N_ACTIONS)
            {
                complete = 0;
            }
            if ((int) next < 0 || (int) next > ST_VIOLATION)
            {
                complete = 0;
            }
        }
    }
    check(complete, "every table cell has a real action and next state");

    check_text("state_name(LOCKED)", "LOCKED", state_name(ST_LOCKED));
    check_text("state_name(VIOLATION)", "VIOLATION",
               state_name(ST_VIOLATION));
    check_text("event_name(COIN)", "COIN", event_name(E_COIN));
    check_text("action_name(A_PASS)", "PASS", action_name(A_PASS));
    check_text("an invalid state name is ?", "?", state_name((turnstile_state_t) 9));
}

/* ------------------------------------------------------------------ *
 * main                                                              *
 * ------------------------------------------------------------------ */

int main(void)
{
    printf("project unit tests\n");

    test_record_compare();
    test_clock();
    test_store();
    test_aux();
    test_report();
    test_status();
    test_sensor();
    test_fsm();

    printf("\n---- summary ----\n");
    printf("UNIT tests: %d passed, %d failed\n",
           g_tests - g_failures, g_failures);

    if (g_failures == 0)
    {
        printf("ALL UNIT TESTS PASSED\n");
        return 0;
    }

    printf("SOME UNIT TESTS FAILED\n");
    return 1;
}
