/*
 * main.c: ECE 361, Fall 2026, project - the turnstile program.
 *
 * Usage:
 *     ./turnstile scenario.txt            replay and print one trace
 *                                         line per tick
 *     ./turnstile scenario.txt --report   replay and print only the
 *                                         rate-of-change report
 *
 * The program loads a scenario, initializes iom361 with 3 switches and
 * 2 LEDs, turns the model's LED display off, and then walks every tick
 * from 0 to the last tick in the file. Each tick:
 *
 *   1. the line in force sets the "world" (_iom361_set_sensor1 and
 *      _iom361_set_switches), so the registers hold the scenario's
 *      values for this tick;
 *   2. the clock is start + tick, one second per tick;
 *   3. the sensor and the switches are read back through the registers,
 *      the way a program on a real board would;
 *   4. switch edges, the fire latch, and the humidity interlock become
 *      events; the state machine's table decides the next state;
 *   5. the LEDs and the RGB LED are written for the new state;
 *   6. a record is stored in the tree, and the queue is updated.
 *
 * The scenario format, the trace format, and every policy decision are
 * written down in SPEC.md.
 */

#include "aux.h"
#include "clock.h"
#include "fsm.h"
#include "iom361_r4.h"
#include "report.h"
#include "sensor.h"
#include "store.h"

#include <ctype.h>   /* isspace */
#include <stdbool.h> /* bool, true, false */
#include <stdint.h>  /* uint32_t */
#include <stdio.h>   /* printf, fprintf, fopen, fgets, fclose, sscanf */
#include <stdlib.h>  /* strtol, strtoul */
#include <string.h>  /* strchr, strlen, strncmp, strcmp */
#include <time.h>    /* time_t */

/* ------------------------------------------------------------------ *
 * Scenario files                                                     *
 * ------------------------------------------------------------------ */

/* The longest physical line the loader accepts. */
#define SCENARIO_LINE_MAX 512

/* The most tick lines a scenario can hold. */
#define SCENARIO_MAX_LINES 1000

/* One "tick temp rh switches" line. */
typedef struct {
    int      tick;     /* seconds since the start */
    float    temp_c;   /* temperature in degrees C */
    float    rh_pct;   /* humidity in percent */
    uint32_t switches; /* the switch register, one bit per switch */
} scenario_line_t;

/* A whole loaded scenario: the start time plus the tick lines. */
typedef struct {
    time_t          start;     /* from the "start" line */
    int             num_lines; /* how many tick lines were loaded */
    scenario_line_t lines[SCENARIO_MAX_LINES];
} scenario_t;

/*
 * scenario_load - read a scenario file into *s.
 *
 * Comments ('#' to end of line), blank lines, and surrounding
 * whitespace are skipped. The first content line must be
 * "start <unix timestamp>"; every later content line must be
 * "tick temp rh switches". Ticks must strictly increase.
 *
 * Returns 0 on success, or the number of the first wrong physical
 * line (1 for a file that cannot be opened). The line count includes
 * comments and blanks, so it matches what an editor shows.
 */
static int scenario_load(const char *path, scenario_t *s)
{
    FILE *fp;
    char buf[SCENARIO_LINE_MAX];
    int line_no;
    int have_start;
    int prev_tick;

    s->start = 0;
    s->num_lines = 0;

    fp = fopen(path, "r");
    if (fp == NULL)
    {
        return 1;
    }

    line_no = 0;
    have_start = 0;
    prev_tick = 0;

    while (fgets(buf, (int) sizeof buf, fp) != NULL)
    {
        char *p;
        char *hash;
        size_t len;
        int is_start;

        line_no = line_no + 1;

        /* fgets stops at the buffer edge: a line without a newline
           that is not at end of file was cut in half. Refuse it. */
        if (strchr(buf, '\n') == NULL && !feof(fp))
        {
            fclose(fp);
            return line_no;
        }

        /* Cut the comment off first, so '#' works anywhere. */
        hash = strchr(buf, '#');
        if (hash != NULL)
        {
            *hash = '\0';
        }

        p = buf;
        while (isspace((unsigned char) *p))
        {
            p = p + 1;
        }

        len = strlen(p);
        while (len > 0 && isspace((unsigned char) p[len - 1]))
        {
            len = len - 1;
            p[len] = '\0';
        }

        if (len == 0)
        {
            continue; /* blank or comment-only line */
        }

        /* "start" must be a whole word: "startx" is not the start line. */
        is_start = 0;
        if (len > 5 && strncmp(p, "start", 5) == 0
            && isspace((unsigned char) p[5]))
        {
            is_start = 1;
        }

        if (is_start && !have_start)
        {
            long stamp;
            char extra;

            if (sscanf(p, "start %ld %c", &stamp, &extra) != 1)
            {
                fclose(fp);
                return line_no;
            }

            s->start = (time_t) stamp;
            have_start = 1;
            continue;
        }

        if (!have_start)
        {
            fclose(fp);
            return line_no; /* a tick line before the start line */
        }

        {
            int tick;
            float temp;
            float rh;
            char sw_text[64];
            char extra;
            int fields;
            char *sw_end;
            unsigned long sw;

            fields = sscanf(p, "%d %f %f %63s %c",
                            &tick, &temp, &rh, sw_text, &extra);
            if (fields != 4)
            {
                fclose(fp);
                return line_no;
            }

            if (tick < 0)
            {
                fclose(fp);
                return line_no;
            }

            if (s->num_lines > 0 && tick <= prev_tick)
            {
                fclose(fp);
                return line_no; /* ticks must strictly increase */
            }

            if (s->num_lines >= SCENARIO_MAX_LINES)
            {
                fclose(fp);
                return line_no;
            }

            if (sw_text[0] == '-' || sw_text[0] == '+')
            {
                fclose(fp);
                return line_no;
            }

            sw = strtoul(sw_text, &sw_end, 16);
            if (sw_end == sw_text || *sw_end != '\0' || sw > 0xFFFFFFFFul)
            {
                fclose(fp);
                return line_no;
            }

            s->lines[s->num_lines].tick = tick;
            s->lines[s->num_lines].temp_c = temp;
            s->lines[s->num_lines].rh_pct = rh;
            s->lines[s->num_lines].switches = (uint32_t) sw;
            s->num_lines = s->num_lines + 1;
            prev_tick = tick;
        }
    }

    fclose(fp);

    if (!have_start)
    {
        return 1; /* empty file or no start line */
    }

    return 0;
}

/*
 * scenario_at - the line in force at a tick.
 *
 * Values hold between lines: the answer is the last line whose tick has
 * already happened. Before the first line nothing is in force yet, so
 * the answer is NULL. After the last line, the last line stays in
 * force.
 */
static const scenario_line_t *scenario_at(const scenario_t *s, int tick)
{
    const scenario_line_t *in_force;
    int i;

    in_force = NULL;
    for (i = 0; i < s->num_lines; i++)
    {
        if (s->lines[i].tick <= tick)
        {
            in_force = &s->lines[i];
        }
        else
        {
            break;
        }
    }

    return in_force;
}

/* ------------------------------------------------------------------ *
 * The device                                                        *
 * ------------------------------------------------------------------ */

/* Switch and LED bit numbers, from the project sheet. */
#define COIN_BIT  0x1u
#define PUSH_BIT  0x2u
#define RESET_BIT 0x4u
#define UNLOCK_LED_BIT 0x1u
#define ALARM_LED_BIT  0x2u

/* Rule 3: fire starts at 60.0 C, ends below 45.0 C. */
#define FIRE_ON_TEMP  60.0f
#define FIRE_OFF_TEMP 45.0f

/* Our humidity safety interlock: 10.0 to 90.0 %RH inclusive is safe. */
#define HUMID_MIN 10.0f
#define HUMID_MAX 90.0f

/* A passage lasts three ticks, measured as a timestamp difference. */
#define PASS_TICKS 3

/* Report Q4: a rise of more than 3.0 C is an anomaly. */
#define REPORT_THRESHOLD 3.0f

/*
 * device_t - everything the replay keeps between ticks.
 *
 * state, fire_active, and passing are the machine's memory. pass_start
 * is the timestamp of the PUSH that began the passage, so the three
 * ticks are a subtraction of time_t values, not a counter that could
 * drift. queue and store are the two containers. base is the iom361
 * register block.
 */
typedef struct {
    uint32_t          *base;
    turnstile_state_t  state;
    bool               fire_active;
    bool               passing;
    time_t             pass_start;
    aux_t             *queue;
    store_t           *store;
} device_t;

/* The RGB color of each state, in enum order: blue, green, yellow,
   red. The sheet asks for one distinct color per state; SPEC.md lists
   them. */
typedef struct {
    uint8_t red;
    uint8_t green;
    uint8_t blue;
} rgb_color_t;

static const rgb_color_t g_state_colors[ST_VIOLATION + 1] =
{
    {   0,   0, 255 }, /* LOCKED:    blue   */
    {   0, 255,   0 }, /* UNLOCKED:  green  */
    { 255, 255,   0 }, /* PASSING:   yellow */
    { 255,   0,   0 }  /* VIOLATION: red    */
};

/*
 * apply_action - do the side effect the transition table asked for.
 *
 * The state itself has already been changed by fsm_step; this function
 * only touches the passage timer, the queue, and the counters. Keeping
 * the side effects here means the table stays pure data.
 */
static void apply_action(device_t *dev, turnstile_action_t action, time_t now,
                         long tick)
{
    if (action == A_NONE)
    {
        return;
    }

    if (action == A_QUEUE)
    {
        /* A full queue counts the rejected coin itself; there is no
           second counter here. */
        aux_enqueue(dev->queue, tick);
        return;
    }

    if (action == A_PASS)
    {
        dev->passing = true;
        dev->pass_start = now;
        return;
    }

    if (action == A_END_PASS)
    {
        dev->passing = false;
        return;
    }

    if (action == A_CREDIT)
    {
        /* main sends E_CREDIT_READY only when the queue is non-empty,
           so this dequeue always succeeds. */
        aux_dequeue(dev->queue, NULL);
        return;
    }

    if (action == A_FIRE || action == A_FIRE_CLEAR
        || action == A_INTERLOCK || action == A_RESET)
    {
        /* Fire, the end of fire, and a humidity lockout all interrupt a
           passage. A reset from VIOLATION happens while no passage can
           be running, so clearing the flag there is harmless. A_UNLOCK
           and A_ALARM have no extra effect: the LEDs and the status
           word are derived from the state after every tick. */
        dev->passing = false;
        return;
    }

    /* A_UNDEFINED would mean a forgotten table cell; the unit test
       catches that. A_UNLOCK and A_ALARM fall through here too: the
       new state already says everything the hardware needs. */
}

/*
 * send_event - step the state machine and run the action it returned.
 *
 * This is the only place the replay changes dev->state. The table, not
 * a chain of ifs, decides the next state and the action.
 */
static void send_event(device_t *dev, turnstile_event_t event, time_t now,
                       long tick)
{
    turnstile_action_t action;

    dev->state = fsm_step(dev->state, event, &action);
    apply_action(dev, action, now, tick);
}

/*
 * write_outputs - light the two LEDs and the RGB LED for the new state.
 *
 * UNLOCK (LED 0) is on whenever the lock is released: in UNLOCKED and
 * during PASSING. ALARM (LED 1) is on only in VIOLATION. The status
 * word uses exactly the same two rules, so the trace and the hardware
 * cannot disagree.
 */
static int write_outputs(device_t *dev, uint32_t *leds_out)
{
    int rc;
    uint32_t leds;
    const rgb_color_t *color;

    leds = 0;
    if (dev->state == ST_UNLOCKED || dev->state == ST_PASSING)
    {
        leds = leds | UNLOCK_LED_BIT;
    }
    if (dev->state == ST_VIOLATION)
    {
        leds = leds | ALARM_LED_BIT;
    }

    rc = 0;
    iom361_writeReg(dev->base, LEDS_REG, leds, &rc);
    if (rc != 0)
    {
        return rc;
    }

    /* Hand the exact word back to the caller for the trace line, so
       the trace and the register cannot disagree. */
    *leds_out = leds;

    color = &g_state_colors[dev->state];

    rc = 0;
    iom361_writeReg(dev->base, RGB_LED_REG,
                    build_rgb_reg(1, color->red, color->green, color->blue),
                    &rc);

    return rc;
}

/*
 * run_scenario - replay every tick, print the trace or the report.
 *
 * Returns 0 on success, nonzero when a register, the sensor, the store,
 * or the clock failed. See the file comment for the tick order.
 */
static int run_scenario(const scenario_t *sc, bool report_only)
{
    device_t dev;
    int rc;
    int tick;
    int last_tick;
    long tick_number;
    uint32_t switches_before;
    bool ok;

    /* The board: 3 switches and 2 LEDs, exactly as the sheet says. */
    rc = 0;
    dev.base = iom361_initialize(3, 2, &rc);
    if (dev.base == NULL || rc != 0)
    {
        fprintf(stderr, "iom361_initialize failed: %d\n", rc);
        return 1;
    }

    /* The model prints every LED write; turn that off so the trace
       stays one clean line per tick. */
    iom361_set_display(false);

    dev.state = ST_LOCKED;
    dev.fire_active = false;
    dev.passing = false;
    dev.pass_start = 0;

    dev.queue = aux_create();
    if (dev.queue == NULL)
    {
        fprintf(stderr, "aux_create failed\n");
        return 1;
    }

    dev.store = store_create();
    if (dev.store == NULL)
    {
        fprintf(stderr, "store_create failed\n");
        aux_destroy(dev.queue);
        return 1;
    }

    /* Everything starts off, so a switch that is already on at tick 0
       counts as pressed on the very first tick. */
    switches_before = 0;

    /* The last line's tick is the last tick of the replay. */
    last_tick = sc->lines[sc->num_lines - 1].tick;

    ok = true;

    for (tick = 0; tick <= last_tick && ok; tick++)
    {
        const scenario_line_t *line;
        time_t now;
        reading_t reading;
        int rc_sensor;
        int rc_sw;
        uint32_t switches;
        uint32_t pressed;
        bool fire_enter;
        bool fire_exit;
        bool humid_bad;
        bool unlock;
        bool alarm;
        bool credit;
        status_fields_t fields;
        uint32_t status;
        uint32_t leds;
        record_t rec;
        long head;
        char when[32];

        tick_number = (long) tick;

        /* Step 1: the line in force sets the world. */
        line = scenario_at(sc, tick);
        if (line != NULL)
        {
            _iom361_set_sensor1(line->temp_c, line->rh_pct);
            _iom361_set_switches(line->switches);
        }

        /* Step 2: the clock is the start time plus the tick. */
        now = sc->start + (time_t) tick;

        /* Step 3: read the sensor and the switches through the
           registers. Both reads must work before anything is stored. */
        rc_sensor = sensor_read(dev.base, now, &reading);
        if (rc_sensor != 0)
        {
            fprintf(stderr, "sensor_read failed at tick %d: %d\n",
                    tick, rc_sensor);
            ok = false;
            break;
        }

        rc_sw = 0;
        switches = iom361_readReg(dev.base, SWITCHES_REG, &rc_sw);
        if (rc_sw != 0)
        {
            fprintf(stderr, "switch read failed at tick %d: %d\n",
                    tick, rc_sw);
            ok = false;
            break;
        }

        /* A press is a switch that is on now and was off before. */
        pressed = switches & ~switches_before;
        switches_before = switches;

        /* The fire latch has hysteresis: 60.0 starts it, below 45.0
           ends it, and anything in between keeps the old answer. */
        fire_enter = false;
        fire_exit = false;
        if (!dev.fire_active && reading.temp_c >= FIRE_ON_TEMP)
        {
            dev.fire_active = true;
            fire_enter = true;
        }
        else if (dev.fire_active && reading.temp_c < FIRE_OFF_TEMP)
        {
            dev.fire_active = false;
            fire_exit = true;
        }

        humid_bad = (reading.rh < HUMID_MIN || reading.rh > HUMID_MAX);

        /* Environment events come first, so the rest of the tick acts
           on the machine the environment left behind. */
        if (fire_enter)
        {
            send_event(&dev, E_FIRE, now, tick_number);
        }
        if (fire_exit)
        {
            send_event(&dev, E_FIRE_CLEAR, now, tick_number);
        }

        /* Humidity is a safety interlock, but fire wins: egress is
           more important than a wet or dry sensor. */
        if (!dev.fire_active && humid_bad && dev.state != ST_LOCKED)
        {
            send_event(&dev, E_INTERLOCK, now, tick_number);
        }

        /* Switch events. The fixed order is RESET, COIN, PUSH. While
           fire or the humidity interlock is active, PUSH and RESET are
           ignored; a coin is queued instead of unlocking. */
        if (dev.fire_active || humid_bad)
        {
            if ((pressed & COIN_BIT) != 0u)
            {
                send_event(&dev, E_COIN_QUEUED, now, tick_number);
            }
        }
        else
        {
            if ((pressed & RESET_BIT) != 0u)
            {
                send_event(&dev, E_RESET, now, tick_number);
            }
            if ((pressed & COIN_BIT) != 0u)
            {
                send_event(&dev, E_COIN, now, tick_number);
            }
            if ((pressed & PUSH_BIT) != 0u)
            {
                send_event(&dev, E_PUSH, now, tick_number);
            }
        }

        /* The passage timer: three seconds after the PUSH that began
           it, the passage is over. */
        if (dev.state == ST_PASSING && dev.passing)
        {
            if ((long) (now - dev.pass_start) >= PASS_TICKS)
            {
                send_event(&dev, E_PASS_DONE, now, tick_number);
            }
        }

        /* If the machine is locked and a coin is waiting, take it now.
           Fire and the humidity interlock suppress this, so the machine
           really stays open only for them. */
        if (!dev.fire_active && !humid_bad
            && dev.state == ST_LOCKED && aux_count(dev.queue) > 0)
        {
            send_event(&dev, E_CREDIT_READY, now, tick_number);
        }

        /* Pack the status word from the state the tick ended in. */
        unlock = (dev.state == ST_UNLOCKED || dev.state == ST_PASSING);
        alarm = (dev.state == ST_VIOLATION);
        credit = aux_count(dev.queue) > 0;

        fields.state = dev.state;
        fields.unlock = unlock;
        fields.alarm = alarm;
        fields.credit = credit;
        status = status_pack(&fields);

        /* Step 5: the hardware. */
        if (write_outputs(&dev, &leds) != 0)
        {
            fprintf(stderr, "LED write failed at tick %d\n", tick);
            ok = false;
            break;
        }

        /* Step 6: one record per tick. A duplicate key or a full store
           would mean the replay itself is wrong; report it loudly. */
        rec.reading = reading;
        rec.state = dev.state;
        rec.status = status;

        if (store_insert(dev.store, &rec) != 0)
        {
            fprintf(stderr, "store_insert failed at tick %d\n", tick);
            ok = false;
            break;
        }

        /* The trace line. Tick 0 prints the start time exactly. */
        if (!report_only)
        {
            if (clock_format(now, when, sizeof when) != 0)
            {
                fprintf(stderr, "clock_format failed at tick %d\n", tick);
                ok = false;
                break;
            }

            head = -1;
            aux_peek(dev.queue, &head);

            printf("%s state=%s temp=%.1f rh=%.1f leds=0x%X "
                   "status=0x%08X queue=%d head=%ld rejected=%d\n",
                   when,
                   state_name(dev.state),
                   reading.temp_c,
                   reading.rh,
                   leds,
                   status,
                   aux_count(dev.queue),
                   head,
                   aux_rejected(dev.queue));
        }
    }

    if (ok && report_only)
    {
        report_rate(stdout, dev.store, REPORT_THRESHOLD);
    }

    store_destroy(dev.store);
    aux_destroy(dev.queue);

    return ok ? 0 : 1;
}

/* ------------------------------------------------------------------ *
 * main                                                              *
 * ------------------------------------------------------------------ */

int main(int argc, char *argv[])
{
    scenario_t sc;
    int bad;
    bool report_only;

    if (argc == 2)
    {
        report_only = false;
    }
    else if (argc == 3 && strcmp(argv[2], "--report") == 0)
    {
        report_only = true;
    }
    else
    {
        fprintf(stderr, "usage: %s scenario.txt [--report]\n", argv[0]);
        return 1;
    }

    bad = scenario_load(argv[1], &sc);
    if (bad != 0)
    {
        fprintf(stderr, "%s: wrong scenario, first wrong line %d\n",
                argv[1], bad);
        return 1;
    }

    if (sc.num_lines == 0)
    {
        fprintf(stderr, "%s: no tick lines to replay\n", argv[1]);
        return 1;
    }

    return run_scenario(&sc, report_only);
}
