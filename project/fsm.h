/*
 * fsm.h: ECE 361, Fall 2026, project - the turnstile state machine.
 *
 * The four states are given by the project sheet. The events and the
 * transition table are our design; every cell of the 4 x 9 table is
 * written out in fsm.c and this header exposes the table so a caller
 * (and the tests) can read it.
 *
 * The machine is a Mealy machine: an action belongs to a transition
 * (state + event), not to a state on its own. fsm_step does exactly
 * one table lookup and returns the next state; it never contains an
 * if/switch chain about states.
 *
 * This header also owns the status word: one uint32_t packed and
 * unpacked with get_field() and set_field() from HW1's bits.c.
 *
 * Status word layout (unused bits 31..5 are always 0):
 *
 *      bits 1..0   state   (0 LOCKED, 1 UNLOCKED, 2 PASSING, 3 VIOLATION)
 *      bit  2      UNLOCK  1 when the lock is released (UNLOCKED/PASSING)
 *      bit  3      ALARM   1 while the violation alarm sounds
 *      bit  4      CREDIT  1 when at least one paid passage is waiting
 */
#ifndef FSM_H
#define FSM_H

#include <stdbool.h> /* bool - a C99 feature */
#include <stdint.h>  /* uint32_t */

/*
 * The four states, in the order the project sheet gives them. The enum
 * values 0..3 are exactly the 2-bit state field of the status word, and
 * they also set the order records are grouped in the store (LOCKED
 * records first, then UNLOCKED, and so on).
 */
typedef enum {
    ST_LOCKED = 0, /* arm locked; the initial state */
    ST_UNLOCKED,   /* paid, arm free for one passage */
    ST_PASSING,    /* someone is going through; lasts 3 ticks */
    ST_VIOLATION   /* pushed while locked; alarm sounding */
} turnstile_state_t;

/*
 * The events the machine reacts to.
 *
 * E_COIN and E_COIN_QUEUED are deliberately separate. E_COIN is a coin
 * that may unlock the machine immediately; E_COIN_QUEUED is a coin that
 * must be put in the waiting queue because the machine is already
 * unlocked, passing, in violation, in fire mode, or in humidity
 * lockout. Splitting them keeps the queue decision out of the table and
 * makes it visible in main.c.
 *
 * The three environment events (E_FIRE, E_FIRE_CLEAR, E_INTERLOCK) are
 * produced from the sensor reading, not from a switch. E_PASS_DONE and
 * E_CREDIT_READY are produced by the clock/queue bookkeeping in main.
 */
typedef enum {
    E_RESET = 0,     /* RESET switch pressed */
    E_COIN,          /* COIN switch pressed, machine may unlock now */
    E_COIN_QUEUED,   /* COIN switch pressed, coin must wait in the queue */
    E_PUSH,          /* PUSH switch pressed */
    E_PASS_DONE,     /* the three-tick passage is over */
    E_CREDIT_READY,  /* machine is locked but a paid passage is waiting */
    E_FIRE,          /* temperature reached 60.0 C or more */
    E_FIRE_CLEAR,    /* temperature fell below 45.0 C */
    E_INTERLOCK,     /* humidity left the safe range 10.0 .. 90.0 %RH */
    N_EVENTS
} turnstile_event_t;

/*
 * What the machine does on a transition. A_UNDEFINED is 0 on purpose:
 * it is what an unwritten table cell keeps, so the unit test can prove
 * that every cell was actually written.
 */
typedef enum {
    A_UNDEFINED = 0, /* not a real action; catches a forgotten cell */
    A_NONE,          /* nothing to do beyond the state change */
    A_UNLOCK,        /* an immediate coin pays for this passage */
    A_QUEUE,         /* put this coin in the waiting queue */
    A_ALARM,         /* start the violation alarm */
    A_PASS,          /* start the three-tick passage timer */
    A_END_PASS,      /* the passage timer runs out */
    A_RESET,         /* clear the violation */
    A_FIRE,          /* fail open because of fire */
    A_FIRE_CLEAR,    /* fire is over; leave the fail-open state */
    A_INTERLOCK,     /* force the safe state because of humidity */
    A_CREDIT,        /* take one waiting coin and unlock */
    N_ACTIONS
} turnstile_action_t;

/* One cell of the table: where the machine goes, what it does. */
typedef struct {
    turnstile_state_t  next;
    turnstile_action_t action;
} turnstile_transition_t;

/*
 * The whole behaviour of the turnstile, as data.
 *
 * Rows are states, columns are events, so
 * turnstile_table[ST_LOCKED][E_COIN] is "a coin while locked unlocks
 * the arm". Every one of the 36 cells is written with a designated
 * initializer in fsm.c. The table is const: the rules never change at
 * run time, only the current state does.
 */
extern const turnstile_transition_t
    turnstile_table[ST_VIOLATION + 1][N_EVENTS];

/*
 * fsm_step - look one transition up.
 *
 * Takes:   state, the current state; event, the event that happened;
 *          action, where to write the action of that transition.
 * Returns: the next state.
 * Assumes: state and event are real enum values (0..3 and 0..N_EVENTS-1).
 *          The caller derives them, so no range check is needed here.
 *          action must not be NULL.
 */
turnstile_state_t fsm_step(turnstile_state_t state, turnstile_event_t event,
                           turnstile_action_t *action);

/* The names used by the trace, in enum order. */
const char *state_name(turnstile_state_t state);
const char *event_name(turnstile_event_t event);
const char *action_name(turnstile_action_t action);

/* ------------------------------------------------------------------ *
 * The status word.                                                   *
 * ------------------------------------------------------------------ */

/* Position and width of every field of the status word. */
#define STATUS_POS_STATE  0  /* bits 1..0: the state */
#define STATUS_WIDTH_STATE 2
#define STATUS_POS_UNLOCK 2  /* bit 2: lock released */
#define STATUS_POS_ALARM  3  /* bit 3: alarm sounding */
#define STATUS_POS_CREDIT 4  /* bit 4: paid passage waiting */
#define STATUS_WIDTH_FLAG 1  /* every flag is one bit wide */

/* All bits this project uses. Everything above bit 4 must stay 0. */
#define STATUS_USED_MASK  0x1Fu

/*
 * status_fields_t: one status word taken apart, one member per field.
 * The members follow the bit order of the word, lowest bit first.
 */
typedef struct {
    turnstile_state_t state;  /* bits 1..0 */
    bool              unlock; /* bit 2 */
    bool              alarm;  /* bit 3 */
    bool              credit; /* bit 4 */
} status_fields_t;

/*
 * status_pack - build a status word from its fields.
 *
 * Takes:   fields, the values to pack (never NULL).
 * Returns: one uint32_t with the fields in their places and every unused
 *          bit 0. Built only with set_field(), so no bare shifts appear
 *          here.
 */
uint32_t status_pack(const status_fields_t *fields);

/*
 * status_unpack - take a status word apart.
 *
 * Takes:   word, a packed status word.
 * Returns: the four fields, read only with get_field(). A word with
 *          unused bits set is still unpacked field by field; the
 *          caller decides whether to believe it.
 */
status_fields_t status_unpack(uint32_t word);

#endif /* FSM_H */
