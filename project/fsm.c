/*
 * fsm.c: ECE 361, Fall 2026, project - the turnstile transition table.
 *
 * The table is the program: 4 states x 9 events = 36 cells, each one
 * naming the next state and the action. fsm_step is one lookup into
 * it; the rest of the file is names for printing and the status word
 * pack/unpack.
 *
 * The state diagram this table was drawn from (ASCII version also in
 * SPEC.md):
 *
 *                  COIN
 *      LOCKED -------------> UNLOCKED
 *        |  ^                 |     ^
 *   PUSH |  | RESET      PUSH |     | PASS_DONE / CREDIT_READY
 *        v  |                 v     |
 *      VIOLATION <---------- PASSING (3 ticks)
 *
 *   FIRE from any state -> UNLOCKED (fail open)
 *   FIRE_CLEAR from any state -> LOCKED
 *   INTERLOCK from any state -> LOCKED (humidity safety)
 *
 * The cells where an event is ignored stay in the same state and use
 * A_NONE. Designated initializers name the row and column, so the table
 * reads like the diagram even if the enum order changes.
 */

#include "fsm.h"
#include "bits.h"

#include <stddef.h> /* NULL */

const turnstile_transition_t
    turnstile_table[ST_VIOLATION + 1][N_EVENTS] =
{
    /* LOCKED: the arm is locked, waiting for a coin or a violation. */
    [ST_LOCKED] =
    {
        [E_RESET]        = { ST_LOCKED,   A_NONE },    /* nothing to reset */
        [E_COIN]         = { ST_UNLOCKED, A_UNLOCK },  /* coin pays for this passage */
        [E_COIN_QUEUED]  = { ST_LOCKED,   A_QUEUE },   /* coin waits (interlock) */
        [E_PUSH]         = { ST_VIOLATION, A_ALARM },  /* pushing without paying */
        [E_PASS_DONE]    = { ST_LOCKED,   A_NONE },    /* no passage is running */
        [E_CREDIT_READY] = { ST_UNLOCKED, A_CREDIT },  /* take one waiting coin */
        [E_FIRE]         = { ST_UNLOCKED, A_FIRE },    /* fail open */
        [E_FIRE_CLEAR]   = { ST_LOCKED,   A_FIRE_CLEAR },
        [E_INTERLOCK]    = { ST_LOCKED,   A_INTERLOCK }
    },

    /* UNLOCKED: paid, the arm is free for one passage. */
    [ST_UNLOCKED] =
    {
        [E_RESET]        = { ST_UNLOCKED, A_NONE },    /* reset is not a lock */
        [E_COIN]         = { ST_UNLOCKED, A_QUEUE },   /* already paid: queue it */
        [E_COIN_QUEUED]  = { ST_UNLOCKED, A_QUEUE },
        [E_PUSH]         = { ST_PASSING,  A_PASS },    /* the paid person goes */
        [E_PASS_DONE]    = { ST_UNLOCKED, A_NONE },    /* no passage is running */
        [E_CREDIT_READY] = { ST_UNLOCKED, A_NONE },    /* already unlocked */
        [E_FIRE]         = { ST_UNLOCKED, A_FIRE },
        [E_FIRE_CLEAR]   = { ST_LOCKED,   A_FIRE_CLEAR },
        [E_INTERLOCK]    = { ST_LOCKED,   A_INTERLOCK }
    },

    /* PASSING: someone is going through; the state lasts 3 ticks. */
    [ST_PASSING] =
    {
        [E_RESET]        = { ST_PASSING,  A_NONE },    /* reset during passage: nothing */
        [E_COIN]         = { ST_PASSING,  A_QUEUE },   /* pay for a later passage */
        [E_COIN_QUEUED]  = { ST_PASSING,  A_QUEUE },
        [E_PUSH]         = { ST_PASSING,  A_NONE },    /* another push is ignored */
        [E_PASS_DONE]    = { ST_LOCKED,   A_END_PASS },/* back to locked ... */
        [E_CREDIT_READY] = { ST_PASSING,  A_NONE },    /* ... then main may unlock */
        [E_FIRE]         = { ST_UNLOCKED, A_FIRE },    /* fire interrupts the passage */
        [E_FIRE_CLEAR]   = { ST_LOCKED,   A_FIRE_CLEAR },
        [E_INTERLOCK]    = { ST_LOCKED,   A_INTERLOCK }
    },

    /* VIOLATION: pushed while locked; the alarm sounds until RESET. */
    [ST_VIOLATION] =
    {
        [E_RESET]        = { ST_LOCKED,   A_RESET },   /* clear the alarm */
        [E_COIN]         = { ST_VIOLATION, A_QUEUE },  /* coin waits for RESET */
        [E_COIN_QUEUED]  = { ST_VIOLATION, A_QUEUE },
        [E_PUSH]         = { ST_VIOLATION, A_NONE },   /* already alarmed */
        [E_PASS_DONE]    = { ST_VIOLATION, A_NONE },   /* no passage is running */
        [E_CREDIT_READY] = { ST_VIOLATION, A_NONE },   /* alarm first, passage later */
        [E_FIRE]         = { ST_UNLOCKED, A_FIRE },    /* fire overrides the alarm */
        [E_FIRE_CLEAR]   = { ST_VIOLATION, A_FIRE_CLEAR },
        [E_INTERLOCK]    = { ST_LOCKED,   A_INTERLOCK }
    }
};

/* The names the trace prints, in enum order. An out-of-range value
   prints "?" instead of reading past the end of the array. */
static const char *state_names[ST_VIOLATION + 1] =
{
    "LOCKED", "UNLOCKED", "PASSING", "VIOLATION"
};

static const char *event_names[N_EVENTS] =
{
    "RESET", "COIN", "COIN_QUEUED", "PUSH", "PASS_DONE",
    "CREDIT_READY", "FIRE", "FIRE_CLEAR", "INTERLOCK"
};

static const char *action_names[N_ACTIONS] =
{
    "UNDEFINED", "NONE", "UNLOCK", "QUEUE", "ALARM", "PASS",
    "END_PASS", "RESET", "FIRE", "FIRE_CLEAR", "INTERLOCK", "CREDIT"
};

turnstile_state_t fsm_step(turnstile_state_t state, turnstile_event_t event,
                           turnstile_action_t *action)
{
    turnstile_transition_t entry;

    /* One lookup, copied into a local so the cell is read only once.
       The cell itself says where to go and what to do. */
    entry = turnstile_table[state][event];

    /* A C function returns one value; the action goes back through the
       caller's pointer. */
    *action = entry.action;

    return entry.next;
}

const char *state_name(turnstile_state_t state)
{
    int index;

    index = (int) state;

    if (index < 0 || index > ST_VIOLATION)
    {
        return "?";
    }

    return state_names[index];
}

const char *event_name(turnstile_event_t event)
{
    int index;

    index = (int) event;

    if (index < 0 || index >= N_EVENTS)
    {
        return "?";
    }

    return event_names[index];
}

const char *action_name(turnstile_action_t action)
{
    int index;

    index = (int) action;

    if (index < 0 || index >= N_ACTIONS)
    {
        return "?";
    }

    return action_names[index];
}

uint32_t status_pack(const status_fields_t *fields)
{
    uint32_t word;

    if (fields == NULL)
    {
        return 0;
    }

    /* Start with every bit 0, then write each field into its place. A
       field that is not written (bits 31..5) therefore stays 0. */
    word = 0;

    word = set_field(word, STATUS_POS_STATE, STATUS_WIDTH_STATE,
                     (uint32_t) fields->state);

    word = set_field(word, STATUS_POS_UNLOCK, STATUS_WIDTH_FLAG,
                     fields->unlock ? 1u : 0u);

    word = set_field(word, STATUS_POS_ALARM, STATUS_WIDTH_FLAG,
                     fields->alarm ? 1u : 0u);

    word = set_field(word, STATUS_POS_CREDIT, STATUS_WIDTH_FLAG,
                     fields->credit ? 1u : 0u);

    return word;
}

status_fields_t status_unpack(uint32_t word)
{
    status_fields_t fields;

    /* get_field returns the field already shifted down to bit 0. The
       state is a 2-bit value, so casting to the enum is safe: the enum
       has exactly four members, 0..3. */
    fields.state = (turnstile_state_t)
                   get_field(word, STATUS_POS_STATE, STATUS_WIDTH_STATE);

    fields.unlock = get_field(word, STATUS_POS_UNLOCK,
                              STATUS_WIDTH_FLAG) != 0u;
    fields.alarm = get_field(word, STATUS_POS_ALARM,
                             STATUS_WIDTH_FLAG) != 0u;
    fields.credit = get_field(word, STATUS_POS_CREDIT,
                              STATUS_WIDTH_FLAG) != 0u;

    return fields;
}
