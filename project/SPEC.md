# Project 15: Turnstile — Design Specification

**Student:** Xinyi Xu  
**Variant:** device type C, K3 (BST), S2 (five-entry FIFO), Q4 (temperature
rate-of-change anomalies)

## 1. Inputs, outputs, and operating rules

The switch register has three inputs: bit 0 COIN, bit 1 PUSH, and bit 2
RESET. A switch press is a low-to-high edge, not a level. `main.c` remembers
the previous register value and derives the pressed bits with
`now & ~before`. The initial previous value is zero, so a switch already on
at tick 0 is pressed on that tick.

The outputs are LED bit 0 UNLOCK and LED bit 1 ALARM. UNLOCK is lit in
UNLOCKED and PASSING; ALARM is lit only in VIOLATION. The RGB colors are
LOCKED blue `(0, 0, 255)`, UNLOCKED green `(0, 255, 0)`, PASSING yellow
`(255, 255, 0)`, and VIOLATION red `(255, 0, 0)`, in red/green/blue channel
order. The iom361 display is disabled during replay so it cannot mix LED
printouts into the trace.

An immediate coin in LOCKED changes the state to UNLOCKED and pays for the
next passage. Coins arriving while a passage is already unlocked, while a
passage is in progress, during VIOLATION, during fire, or during a humidity
interlock are placed at the back of the pending FIFO. Five coins may wait;
a sixth waiting coin is returned, not stored, and increments the rejected
counter. Coins are removed from the queue only when the machine is about to
unlock for their passage.

A PUSH in LOCKED starts VIOLATION. A PUSH in UNLOCKED starts PASSING; a
PASSING interval ends exactly three seconds after the push that started it.
An extra PUSH in PASSING or VIOLATION is ignored. RESET clears VIOLATION.
RESET in any other state is ignored. A queued coin is served immediately
after a passage completes, or after RESET clears VIOLATION, if no safety
interlock is active.

### Temperature and humidity safety decisions

The required fire thresholds are exact after the sensor module's 0.1-unit
rounding: fire begins at `temperature >= 60.0 °C`; while active it clears
only at `temperature < 45.0 °C`. Thus 60.0 starts fire, 45.0 does not clear
it, and 44.9 does. The fire latch remembers its previous value in the
hysteresis band from 45.0 through 59.9 °C.

The sheet also requires humidity to act as a safety interlock but does not
give humidity limits. This design chooses a safe band of `10.0 <= RH <=
90.0 %`. Exactly 10.0 and 90.0 are safe; below 10.0 or above 90.0 forces
LOCKED. When humidity returns to the safe band, a waiting coin can unlock
the machine. A new coin during the humidity lockout is queued. A humidity
interlock interrupts PASSING and clears the passage timer; the active
passage is not automatically re-credited. This conservative choice avoids
letting a person begin or continue movement while the sensor is outside its
chosen safe band.

The silent cases and their decisions are:

| Situation | Decision |
| --- | --- |
| PUSH during PASSING | Ignore it; do not restart the three-tick timer. |
| PUSH during VIOLATION | Ignore it; the existing alarm remains active. |
| RESET outside VIOLATION | Ignore it. |
| COIN while UNLOCKED or PASSING | Queue it for a later passage. |
| COIN during VIOLATION | Queue it; RESET is still required before it can be served. |
| Sixth waiting coin | Reject it and increment the rejected count. |
| Fire begins during PASSING | Fail open to UNLOCKED and cancel the timer. Fire itself does not dequeue a coin. |
| Fire clears | Return to LOCKED, then serve one queued coin if any is waiting and humidity is safe. |
| Humidity becomes unsafe outside fire | Force LOCKED and cancel any passage timer. |
| Fire and unsafe humidity at once | Fire takes priority: remain fail-open in UNLOCKED. |
| COIN and PUSH pressed on the same normal tick | Process COIN before PUSH; a coin can therefore pay for the same-tick push. |
| RESET, COIN, and PUSH pressed on the same normal tick | Process RESET, then COIN, then PUSH. |
| RESET or PUSH during either safety lockout | Ignore the switch event; a COIN is still queued. |
| No violation when RESET is pressed | No change. |

Every sensor reading is recorded even during fire, humidity lockout, or
VIOLATION. Environment events are processed first, then eligible switch
presses, then passage completion, then queued-credit service. Fire therefore
cannot be bypassed by an ordinary switch event in the same tick.

## 2. State machine

`fsm.c` contains the complete transition table, indexed by state and event.
`main.c` derives events from sensor values and switch edges; this is the
right place for that work because it owns the hardware reads, timestamps,
edge history, fire latch, humidity decision, and FIFO. `fsm_step` itself
does only one table lookup and returns the next state and action.

```mermaid
stateDiagram-v2
    [*] --> LOCKED

    LOCKED --> UNLOCKED: COIN / unlock
    LOCKED --> UNLOCKED: CREDIT_READY / dequeue and unlock
    LOCKED --> UNLOCKED: FIRE / fail open
    LOCKED --> VIOLATION: PUSH / alarm
    LOCKED --> LOCKED: COIN_QUEUED / enqueue

    UNLOCKED --> PASSING: PUSH / start passage
    UNLOCKED --> UNLOCKED: COIN / enqueue
    UNLOCKED --> UNLOCKED: FIRE / remain fail-open
    UNLOCKED --> LOCKED: FIRE_CLEAR
    UNLOCKED --> LOCKED: INTERLOCK

    PASSING --> LOCKED: PASS_DONE / after 3 seconds
    PASSING --> PASSING: COIN / enqueue
    PASSING --> PASSING: PUSH / ignore
    PASSING --> UNLOCKED: FIRE / fail open
    PASSING --> LOCKED: INTERLOCK

    VIOLATION --> LOCKED: RESET / clear alarm
    VIOLATION --> VIOLATION: COIN / enqueue
    VIOLATION --> VIOLATION: PUSH / ignore
    VIOLATION --> UNLOCKED: FIRE / fail open
    VIOLATION --> VIOLATION: FIRE_CLEAR / table-defined self-transition
    VIOLATION --> LOCKED: INTERLOCK

    note right of LOCKED
        FIRE_CLEAR from the fail-open state returns to LOCKED.
        If a coin is waiting and interlocks are clear,
        CREDIT_READY unlocks it on that tick. The table keeps
        VIOLATION on FIRE_CLEAR; normal replay does not produce
        that combination because FIRE first moves it to UNLOCKED.
    end note
```

`A_QUEUE` is a queue side effect and does not itself change the state.
`A_PASS` starts the passage timer; `A_END_PASS` ends it. `A_CREDIT` removes
the oldest waiting coin. `A_FIRE`, `A_FIRE_CLEAR`, `A_INTERLOCK`, and
`A_RESET` clear the passage timer; outputs are derived from the resulting
state. `A_UNLOCK` and `A_ALARM` need no separate hardware action because
LEDs and the status word are written from the new state every tick.

### Full transition table

`COIN` means the machine may unlock immediately. `COIN_QUEUED` means
`main.c` has decided a coin must wait. `CREDIT_READY` is generated in LOCKED
when the safety interlocks are clear and the queue is nonempty.

| State | Event | Next state | Action |
| --- | --- | --- | --- |
| LOCKED | RESET | LOCKED | NONE |
| LOCKED | COIN | UNLOCKED | UNLOCK |
| LOCKED | COIN_QUEUED | LOCKED | QUEUE |
| LOCKED | PUSH | VIOLATION | ALARM |
| LOCKED | PASS_DONE | LOCKED | NONE |
| LOCKED | CREDIT_READY | UNLOCKED | CREDIT |
| LOCKED | FIRE | UNLOCKED | FIRE |
| LOCKED | FIRE_CLEAR | LOCKED | FIRE_CLEAR |
| LOCKED | INTERLOCK | LOCKED | INTERLOCK |
| UNLOCKED | RESET | UNLOCKED | NONE |
| UNLOCKED | COIN | UNLOCKED | QUEUE |
| UNLOCKED | COIN_QUEUED | UNLOCKED | QUEUE |
| UNLOCKED | PUSH | PASSING | PASS |
| UNLOCKED | PASS_DONE | UNLOCKED | NONE |
| UNLOCKED | CREDIT_READY | UNLOCKED | NONE |
| UNLOCKED | FIRE | UNLOCKED | FIRE |
| UNLOCKED | FIRE_CLEAR | LOCKED | FIRE_CLEAR |
| UNLOCKED | INTERLOCK | LOCKED | INTERLOCK |
| PASSING | RESET | PASSING | NONE |
| PASSING | COIN | PASSING | QUEUE |
| PASSING | COIN_QUEUED | PASSING | QUEUE |
| PASSING | PUSH | PASSING | NONE |
| PASSING | PASS_DONE | LOCKED | END_PASS |
| PASSING | CREDIT_READY | PASSING | NONE |
| PASSING | FIRE | UNLOCKED | FIRE |
| PASSING | FIRE_CLEAR | LOCKED | FIRE_CLEAR |
| PASSING | INTERLOCK | LOCKED | INTERLOCK |
| VIOLATION | RESET | LOCKED | RESET |
| VIOLATION | COIN | VIOLATION | QUEUE |
| VIOLATION | COIN_QUEUED | VIOLATION | QUEUE |
| VIOLATION | PUSH | VIOLATION | NONE |
| VIOLATION | PASS_DONE | VIOLATION | NONE |
| VIOLATION | CREDIT_READY | VIOLATION | NONE |
| VIOLATION | FIRE | UNLOCKED | FIRE |
| VIOLATION | FIRE_CLEAR | VIOLATION | FIRE_CLEAR |
| VIOLATION | INTERLOCK | LOCKED | INTERLOCK |

## 3. Time and trace

The scenario's first `start <unix-seconds>` line sets a `time_t` UTC start
time. Replay takes one tick per second from tick 0 through the tick on the
last scenario data line, inclusive. At tick `t`, `now = start + t`. Each
record stores that timestamp. `clock_format` uses `gmtime()` followed by
`strftime("%Y-%m-%d %H:%M:%S")`; it never uses local time.

The trace includes timestamp, state, rounded temperature and humidity, LED
register value, packed status, queue length, oldest queued coin tick (or -1
when empty), and rejected coin count. Ticks without a new scenario line
reuse the last sensor and switch values. Scenario ticks must be nonnegative
and strictly increasing; the first wrong physical line is reported.

### The 2038 question

If `time_t` were a signed 32-bit integer, its largest value would be
2,147,483,647 seconds after the Unix epoch. It reaches that limit on
19 January 2038 at 03:14:07 UTC. The next second would overflow and the
clock could wrap to a date in 1901 (or otherwise behave in an
implementation-dependent way). Timestamps and durations would then be
wrong, and `gmtime()` could fail or format an incorrect date. A 64-bit
`time_t` avoids this 2038 limit for this project.

## 4. Record and binary search tree (K3)

`record_t` contains:

```text
reading_t reading;         /* time_t stamp, float temp_c, float rh */
turnstile_state_t state;
uint32_t status;
```

`record_compare(a, b)` compares exactly two fields: `state` first, then
`reading.stamp`. Lower state enum values sort first; for equal states,
earlier timestamps sort first. Temperature, humidity, and status do not
affect comparison. Equal state and timestamp is a duplicate key and
`store_insert` refuses it, so `store_find` has at most one answer.

The opaque `store_t` is a binary search tree. Its in-order walk returns
records grouped by state, and chronological within each state; it is not a
single global chronological sequence. The report copies records from that
walk and sorts its local copy by timestamp before comparing readings.
Insertion and search take O(h), where `h` is tree height; an in-order walk
and destruction take O(n); count is O(1); height is O(n). This is an
unbalanced BST, so sorted input can make `h = n`. The fixed store pool holds
up to `STORE_RECORDS` records per store; the replay and bundled scenarios
are smaller than this limit.

## 5. Pending passage queue (S2)

`aux_t` is an opaque FIFO ring with capacity five. Each entry is a `long`
tick value measured in seconds since scenario start. It uses a fixed array,
`head`, and `count`; it does not shift entries. Enqueue writes at
`(head + count) % AUX_CAPACITY`, dequeue reads at `head` and advances it
modulo five. Enqueue, dequeue, peek, count, empty, and full checks are all
O(1). A full enqueue leaves the queue unchanged except for incrementing
`rejected`.

The array is appropriate because the project gives a small fixed maximum
capacity. It avoids per-node allocation and pointer bookkeeping and makes
full/empty boundaries easy to test. A linked-list queue is the alternative:
with front and back pointers, enqueue/dequeue can also be O(1), but each
entry needs a node allocation and free, extra pointers, and an allocation
failure path; counting is O(1) only if a separate count is maintained. A
simple linked list without a back pointer would make enqueue O(n). For a
maximum of five entries, the ring is smaller and more predictable.

## 6. Rate-of-change report (Q4)

`report_rate(out, store, threshold)` reports every reading whose
temperature minus the immediately previous reading in timestamp order is
strictly greater than `threshold`. A rise exactly equal to the threshold
does not qualify. The first time-ordered reading has no predecessor and
is never an anomaly. Each anomaly prints its tick (seconds from the first
stored timestamp), rounded temperature, humidity, and positive change.
If no anomaly exists, it prints `no rate-of-change anomalies`.

The store's tree order is state-first, so `report.c` collects records via
the public `store_walk` interface and insertion-sorts its copy by timestamp
before comparing adjacent readings. The report does not inspect the tree.
The threshold for the project run is 3.0 °C. A small floating-point
epsilon prevents a computed 3.0 rise from being called greater than 3.0
because of binary representation noise.

## 7. Status word

The status is built and read with the HW1 `set_field()` and `get_field()`
functions. All unspecified bits are zero.

| Bits | Width | Field |
| --- | --- | --- |
| 1..0 | 2 | State enum: LOCKED 0, UNLOCKED 1, PASSING 2, VIOLATION 3 |
| 2 | 1 | UNLOCK: 1 in UNLOCKED or PASSING |
| 3 | 1 | ALARM: 1 in VIOLATION |
| 4 | 1 | CREDIT: 1 when one or more coins are waiting in the queue |
| 31..5 | — | Unused, always 0 |

For example, LOCKED with no queued credit is `0x00000000`; UNLOCKED with no
queued credit is `0x00000005`; VIOLATION with a queued coin is
`0x0000001B`.

## 8. Scenario and unit tests

`make test` runs the unit-test program and then compares the replay against
the checked-in expected outputs. Scenario coverage:

| Scenario | Coverage |
| --- | --- |
| `normal.txt` | Coin, push, three-tick passage, and return to LOCKED. |
| `full_queue.txt` | Five waiting coins, one rejected extra, FIFO service. |
| `thresholds.txt` | Exact fire and humidity boundaries and both sides. |
| `fire.txt` | Fire fail-open, coins waiting through fire, recovery and service. |
| `unexpected.txt` | Every switch changes while each state is active; ignored and queued inputs. |
| `report.txt` | 36 readings, including first-reading, exact-threshold, rise, and fall cases; expected report included. |
| `midnight.txt` | UTC trace crosses from 2026-10-06 to 2026-10-07. |

Unit tests separately cover `record_compare`, clock boundaries, BST operations
and in-order order, queue empty/full/rejection/FIFO wrap, report boundaries,
status round-tripping and unused bits, sensor conversion, and all state
machine table cells. `make sanitize` rebuilds and runs the suite with
AddressSanitizer and UndefinedBehaviorSanitizer.

## 9. Reflection on the given states

The four states are a reasonable small model of the central turnstile
behavior: LOCKED, UNLOCKED, PASSING, and VIOLATION distinguish the important
access decisions and map cleanly to the two LEDs. They do not explicitly
represent fire, humidity lockout, or a waiting queue, so the project keeps
those as environmental/queue memory outside the enum and uses events to
enter and leave the four given states. This keeps the required states
unchanged, but it means an event's origin and side effects matter: for
example, UNLOCKED can mean a paid passage or the fire fail-open condition.
If the machine grew more complex, explicit FIRE and INTERLOCK states would
make the state meaning clearer, at the cost of a larger transition table
and more states to test.
