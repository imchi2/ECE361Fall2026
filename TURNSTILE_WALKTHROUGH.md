
# Project 15: Turnstile — Project Walkthrough

This guide explains how the ECE 361 term project works, how the requirements
map to the code in `project/`, and how the project reuses ideas from the
homework modules. It is written as a study aid: follow the runtime flow first,
then use the module sections to understand each piece in more detail.

## 1. Assignment at a glance

The individual project sheet assigns **Project 15: Turnstile** to Xinyi Xu:
device type C (access and motion machine), key **K3**, structure **S2**, and
report **Q4**. The relevant sections in the project PDF are §3, “Behavior”;
§4, “What you build”; §5, “Deliverables”; and §6, “How you test it.”
`project/ASSIGNMENT.md` summarizes the requirements, while
[`project/SPEC.md`](project/SPEC.md) records the design decisions made for
this implementation.

The main requirements include:

> “Each COIN pays for one passage. Coins inserted while UNLOCKED or PASSING
> are queued for later passages. PASSING lasts 3 ticks.”

> “PUSH in LOCKED goes to VIOLATION, which lasts until RESET.”

> “Fire: at or above 60.0 °C, UNLOCKED until the temperature is below 45.0 °C,
> without using up coins.”

The assigned structures and report are specified in §4:

- **K3:** records in a binary search tree, ordered by state and then timestamp.
- **S2:** a FIFO queue for up to five pending paid passages; an extra coin is
  returned and counted.
- **Q4:** report every temperature rise greater than a parameterized threshold;
  the first reading is never an anomaly.

Other homework requirements set the implementation style: keep C code within
C99 features, compile with the assignment's `-std=c11 -Wall -Wextra` flags,
and test under AddressSanitizer and UndefinedBehaviorSanitizer. The project
Makefile follows that pattern.

## 2. The project in one diagram

```mermaid
flowchart TD
    Scenario["Scenario file"] --> Main["main.c: parse and advance ticks"]
    Main --> World["Set iom361 simulated inputs"]
    World --> Sensors["iom361 sensor registers"]
    Sensors --> Sensor["sensor.c: convert and round"]
    Sensor --> Reading["reading_t"]
    World --> Switches["Switch register"]
    Switches --> Edges["Rising-edge events"]
    Reading --> Main
    Edges --> FSM["fsm.c: transition table"]
    FSM --> Decision["Next state and action"]
    Decision --> Outputs["LEDs and RGB LED"]
    Decision --> Queue["aux.c: pending-credit FIFO"]
    Decision --> Record["record_t"]
    Reading --> Record
    Queue --> Record
    Record --> Store["store.c: K3 binary search tree"]
    Store --> Report["report.c: Q4 report (--report)"]
```

The important division of responsibility is:

- **`main.c`** owns the scenario, clock, switch-edge history, environment
  decisions, event sequencing, and overall replay.
- **`sensor.c`** converts iom361's raw sensor registers into a reading. It
  does not print or set the simulated world.
- **`fsm.c`** describes state transitions as a table; it does not parse files
  or directly write hardware.
- **`aux.c`** owns the pending-coin FIFO; **`store.c`** owns recorded ticks.
- **`report.c`** reads records through the public store interface and prints
  Q4 anomalies.

## 3. From scenario text to a tick

The PDF's scenario format uses a Unix start time followed by lines containing
tick, temperature, humidity, and hexadecimal switch bits. Values hold between
lines. The normal scenario begins like this:

```text
start 1791273600
0       20.0   50   0x0
2       20.0   50   0x1      # COIN pressed
3       20.0   50   0x0      # and released
5       20.0   50   0x2      # PUSH pressed
```

The parser in [`project/main.c:70-241`](project/main.c#L70-L241) strips
comments and whitespace, requires one start line, rejects negative or
non-increasing ticks, and checks that the switch value fits in 32 bits.
`scenario_at()` finds the most recent line at or before a tick; before the
first line, the initialized iom361 values remain in effect.

At each tick, `main.c` sets the iom361 test hooks for the simulated world,
then reads the registers back through the normal hardware interface. The
tick's timestamp is `scenario start + tick`, so tick 0 is the start time.
The replay runs from tick 0 through the tick on the last scenario line,
inclusive. The loop and register reads are in
[`project/main.c:512-570`](project/main.c#L512-L570).

### A normal paid passage, step by step

For `scenarios/normal.txt`:

1. **Tick 0:** the device starts in `LOCKED`.
2. **Tick 2:** COIN changes from off to on. The table moves `LOCKED` to
   `UNLOCKED`.
3. **Tick 5:** PUSH changes from off to on. The table moves `UNLOCKED` to
   `PASSING` and records the passage start timestamp.
4. **Tick 8:** three seconds have elapsed. `PASS_DONE` moves the device to
   `LOCKED`.

The checked-in trace shows these states and status words:

```text
2026-10-06 08:00:02 state=UNLOCKED temp=20.0 rh=50.0 leds=0x1 status=0x00000005 queue=0 head=-1 rejected=0
2026-10-06 08:00:05 state=PASSING  temp=20.0 rh=50.0 leds=0x1 status=0x00000006 queue=0 head=-1 rejected=0
2026-10-06 08:00:08 state=LOCKED   temp=20.0 rh=50.0 leds=0x0 status=0x00000000 queue=0 head=-1 rejected=0
```

See [`project/scenarios/normal.trace`](project/scenarios/normal.trace).

## 4. Switches are press events, not levels

The assignment says a level switch stays meaningful while on, but a press
event occurs once on the change from 0 to 1. `main.c` implements that with
the previous register snapshot:

```c
pressed = switches & ~switches_before;
switches_before = switches;
```

This is at [`project/main.c:568-570`](project/main.c#L568-L570). A held COIN
does not insert a new coin every tick; it must be released and pressed again.
Since the previous value starts at zero, a switch already on at tick 0 counts
as a press.

When multiple ordinary switch presses occur on one tick, the implementation
handles RESET first, then COIN, then PUSH. Thus a same-tick COIN and PUSH
while locked can unlock the turnstile and immediately start a passage. During
fire or a humidity interlock, RESET and PUSH are ignored but COIN is queued.
These policies are listed in [`project/SPEC.md` §1](project/SPEC.md#1-inputs-outputs-and-operating-rules).

## 5. Sensor readings and safety interlocks

### Sensor module

The iom361 sensor registers hold 20-bit raw values. The project PDF's register
table gives:

```text
temperature = raw / 2^20 * 200 - 50
humidity    = raw / 2^20 * 100
```

`sensor_read()` checks the return code for each register read, masks the
20 valid bits, converts using `double`, and rounds to one decimal place. The
conversion is in [`project/sensor.c:94-108`](project/sensor.c#L94-L108):

```c
raw_temp = raw_temp & SENSOR_RAW_MASK;
raw_humid = raw_humid & SENSOR_RAW_MASK;

temp_c = ((double) raw_temp) / SENSOR_FULL_SCALE * 200.0 - 50.0;
rh_pct = ((double) raw_humid) / SENSOR_FULL_SCALE * 100.0;

out->stamp = now;
out->temp_c = round_tenth(temp_c);
out->rh = round_tenth(rh_pct);
```

Both registers are read before `out` is changed. If either read fails, the
function returns an error and leaves the caller's reading untouched. The
module also has no `printf` and never calls `_iom361_set_sensor1()`; only
`main.c` and tests use those simulation hooks. This carries the sensor
responsibilities forward from **HW6**, with the register base passed into the
function rather than hidden in a global.

### Fire and humidity policy

Fire starts at **60.0 °C or higher**. Once active, it remains active until
temperature is **below 45.0 °C**. Values from 45.0 through 59.9 keep the
previous fire state; this is hysteresis. The corresponding code is
[`project/main.c:572-585`](project/main.c#L572-L585):

```c
if (!dev.fire_active && reading.temp_c >= FIRE_ON_TEMP) {
    dev.fire_active = true;
    fire_enter = true;
} else if (dev.fire_active && reading.temp_c < FIRE_OFF_TEMP) {
    dev.fire_active = false;
    fire_exit = true;
}
```

The assignment requires humidity to be a safety interlock but does not name
limits. This project chooses **10.0–90.0 %RH inclusive** as safe. Exactly
10.0 and 90.0 are safe; 9.9 and 90.1 trigger the interlock. Fire takes
priority if fire and unsafe humidity happen together. Boundary scenarios are
in [`project/scenarios/thresholds.txt`](project/scenarios/thresholds.txt),
and the decisions—including what happens to a passage interrupted by a
humidity interlock—are recorded in [`project/SPEC.md` §1](project/SPEC.md#1-inputs-outputs-and-operating-rules).

Environment events are handled before ordinary switch inputs. If the
temperature enters fire, the table puts the state in `UNLOCKED`. Coins during
fire or humidity lockout are queued rather than consumed for a new immediate
unlock. When the environment recovers, the device returns to `LOCKED`; if a
queued credit is waiting, it can then unlock for that credit.

## 6. FSM: behavior lives in a transition table

The state enum in [`project/fsm.h:36-41`](project/fsm.h#L36-L41) keeps the
four states required by the sheet: `LOCKED`, `UNLOCKED`, `PASSING`, and
`VIOLATION`. The table also has internal events such as `PASS_DONE`,
`CREDIT_READY`, `FIRE`, `FIRE_CLEAR`, and `INTERLOCK`.

Each table cell contains a next state and an action. Representative entries
from [`project/fsm.c:37-90`](project/fsm.c#L37-L90) are:

```c
/* LOCKED */
[E_COIN] = { ST_UNLOCKED,  A_UNLOCK },
[E_PUSH] = { ST_VIOLATION, A_ALARM },

/* UNLOCKED */
[E_COIN] = { ST_UNLOCKED, A_QUEUE },
[E_PUSH] = { ST_PASSING,  A_PASS },

/* PASSING */
[E_PASS_DONE] = { ST_LOCKED, A_END_PASS },
[E_PUSH]      = { ST_PASSING, A_NONE },
```

The separation matters: a coin has a different effect depending on the
current state. A coin in `LOCKED` pays for the immediate unlock; in
`UNLOCKED` or `PASSING`, it joins the queue. A push in `LOCKED` raises the
alarm; a push in `PASSING` is ignored.

The stepping function is intentionally small:

```c
entry = turnstile_table[state][event];
*action = entry.action;
return entry.next;
```

`main.c` turns sensor readings and switch edges into events; the table
decides the transition. This follows the table-driven FSM approach in
**HW5**, particularly `hw05/lock.c` and its `lock_table`. The full project
table and diagram are in [`project/SPEC.md` §2](project/SPEC.md#2-state-machine).

The major state paths are shown below. The `CREDIT_READY` transition happens
after the device returns to `LOCKED` if the queue is nonempty and safety
interlocks are clear.

```mermaid
stateDiagram-v2
    [*] --> LOCKED

    LOCKED --> UNLOCKED: COIN / unlock
    LOCKED --> UNLOCKED: CREDIT_READY / dequeue and unlock
    LOCKED --> UNLOCKED: FIRE / fail open
    LOCKED --> VIOLATION: PUSH / alarm
    LOCKED --> LOCKED: COIN_QUEUED / enqueue

    UNLOCKED --> PASSING: PUSH / start 3-second timer
    UNLOCKED --> UNLOCKED: COIN / enqueue for later
    UNLOCKED --> UNLOCKED: FIRE / remain fail-open
    UNLOCKED --> LOCKED: FIRE_CLEAR
    UNLOCKED --> LOCKED: INTERLOCK

    PASSING --> LOCKED: PASS_DONE / end passage
    PASSING --> PASSING: COIN / enqueue for later
    PASSING --> PASSING: PUSH / ignore
    PASSING --> UNLOCKED: FIRE / cancel timer and fail open
    PASSING --> LOCKED: INTERLOCK / cancel timer

    VIOLATION --> LOCKED: RESET / clear alarm
    VIOLATION --> VIOLATION: COIN / enqueue for later
    VIOLATION --> VIOLATION: PUSH / ignore
    VIOLATION --> UNLOCKED: FIRE / fail open
    VIOLATION --> VIOLATION: FIRE_CLEAR / table-defined self-transition
    VIOLATION --> LOCKED: INTERLOCK
```

The passage timer is based on elapsed time, not on how many times an
arbitrary loop runs: `PASSING` ends when `now - pass_start >= 3`. A PUSH that
starts at tick 5 therefore remains in `PASSING` for ticks 5, 6, and 7, then
returns to `LOCKED` at tick 8.

## 7. Outputs and status word

The two LEDs are calculated from the state every tick:

- `UNLOCK` (LED bit 0) is lit in `UNLOCKED` and `PASSING`.
- `ALARM` (LED bit 1) is lit only in `VIOLATION`.
- The RGB LED uses a distinct color for each state: LOCKED blue, UNLOCKED
  green, PASSING yellow, VIOLATION red.

The status word uses one `uint32_t`:

| Bits | Field | Example meaning |
|---|---|---|
| 1..0 | State | 0 LOCKED, 1 UNLOCKED, 2 PASSING, 3 VIOLATION |
| 2 | UNLOCK | Lock released |
| 3 | ALARM | Violation alarm active |
| 4 | CREDIT | At least one coin waiting |
| 31..5 | Unused | Always zero |

Packing begins at zero and uses `set_field()` from HW1:

```c
word = 0;
word = set_field(word, STATUS_POS_STATE, STATUS_WIDTH_STATE,
                 (uint32_t) fields->state);
word = set_field(word, STATUS_POS_UNLOCK, STATUS_WIDTH_FLAG,
                 fields->unlock ? 1u : 0u);
```

The remaining fields are packed the same way in
[`project/fsm.c:170-215`](project/fsm.c#L170-L215); unpacking uses HW1's
`get_field()`. For example, `UNLOCKED` with no waiting credit is `0x5`:
state bit pattern `01` plus bit 2. `PASSING` with UNLOCK on is `0x6`.
This is why the project includes the HW1 `bits.c` and `bits.h` files.

## 8. K3 store: binary search tree

Each `record_t` stores a `reading_t`, the state at that reading, and the
status word. The comparison key is exactly **state, then timestamp**. The
comparison code in [`project/store.c:67-94`](project/store.c#L67-L94) first
compares state, then `reading.stamp`; temperature, humidity, and status are
not part of the key. Inserting the same state/timestamp pair twice is
rejected.

The tree is opaque to callers: `store.h` declares the type, while `store.c`
defines its nodes. A simplified view of the implementation is:

```c
struct store_node {
    record_t rec;
    struct store_node *left;
    struct store_node *right;
};

/* In-order traversal */
walk_node(node->left, fn, arg);
fn(&node->rec, arg);
walk_node(node->right, fn, arg);
```

Because state is the first key, an in-order walk groups records by state;
within each state, it visits timestamps chronologically. It is **not** a
single global timeline. The Q4 report needs global time order, so it collects
the records through `store_walk()` and sorts a local copy by timestamp.

This continues the opaque-ADT practices in **HW4** and the BST work in
**HW8**. In particular, the search checks for a null node before examining
it, avoiding the empty-tree dereference fixed in the HW8 BST homework. The
assigned K3 requirement is why the project uses a BST rather than the
hash-table implementation from HW9.

One implementation bound is worth remembering: `STORE_RECORDS` is 256.
Because `main.c` stores one record per tick, a replay longer than 256 ticks
will fail when the store fills. The bundled scenarios stay below that limit.
The tree is also unbalanced, so inserting already-sorted keys can produce a
long chain; `store_height()` and the tests make that behavior visible.

## 9. S2 queue: five-entry ring buffer

The opaque queue stores a tick for every pending paid passage. Its five
entries are kept in a circular array with a `head` and `count`. To enqueue,
it calculates the free slot at the back:

```c
back = (q->head + q->count) % AUX_CAPACITY;
q->items[back] = tick;
q->count = q->count + 1;
```

To dequeue, it reads the head and advances it modulo five. No entries need
to shift, so enqueue, dequeue, peek, count, and empty/full checks are all
O(1). If the queue is full, `aux_enqueue()` increments `rejected` and leaves
the existing five entries unchanged. See
[`project/aux.c:92-173`](project/aux.c#L92-L173).

The fixed-capacity ring is simpler than a linked list here: it needs no
per-entry allocation, and the maximum size is only five. A linked list with
front and back pointers can also enqueue and dequeue in O(1), but it needs
node allocation/free and an allocation-failure path; without a back pointer,
enqueue requires a traversal. The tradeoff is discussed in
[`project/SPEC.md` §5](project/SPEC.md#5-pending-passage-queue-s2).

## 10. Q4 report: detect a rise, not a high temperature

The report is about **change since the preceding reading**, not whether the
temperature is high in absolute terms. `report_rate()` compares adjacent
readings after sorting by timestamp:

```c
change = (double) collected.recs[i].reading.temp_c
       - (double) collected.recs[i - 1].reading.temp_c;

if (change > (double) threshold + REPORT_EPSILON) {
    tick = (long) (collected.recs[i].reading.stamp - base);
    fprintf(out, "ANOMALY tick=%ld temp=%.1f rh=%.1f change=+%.1f\n",
            tick,
            collected.recs[i].reading.temp_c,
            collected.recs[i].reading.rh,
            change);
}
```

The implementation is in [`project/report.c:116-129`](project/report.c#L116-L129).
The comparison is strict: exactly +3.0 °C is not an anomaly when the
threshold is 3.0 °C. The first reading is the baseline and is never
compared. If no anomaly is found, it prints
`no rate-of-change anomalies`.

[`scenarios/report.txt`](project/scenarios/report.txt) contains 36 readings.
Its checked-in report includes examples such as:

```text
ANOMALY tick=5 temp=26.1 rh=50.0 change=+3.1
ANOMALY tick=9 temp=24.0 rh=50.0 change=+4.0
```

This report uses the store through `store.h` only; it does not inspect BST
nodes. The assignment specifically requires that separation.

## 11. UTC time and the 2038 question

The project PDF's §4, “Time,” requires timestamps to be `time_t`, with UTC
formatting through `gmtime()` and `strftime()`. `clock_format()` follows that
rule:

```c
utc = gmtime(&now);
written = strftime(buf, len, "%Y-%m-%d %H:%M:%S", utc);
```

See [`project/clock.c:17-44`](project/clock.c#L17-L44). Formatting in UTC
means the same scenario prints the same timestamp regardless of the
computer's local timezone. The midnight scenario checks that 23:59:59 is
followed by 00:00:00 on the next date; the unit tests also check
2027-02-28 → 2027-03-01.

For the assignment's 2038 question: a signed 32-bit `time_t` reaches its
maximum at 2038-01-19 03:14:07 UTC. The following second cannot be represented
as a later signed 32-bit timestamp; the clock may overflow or wrap, making
dates and duration calculations wrong. `SPEC.md` §3 has the full answer.

## 12. How the homework code feeds into the project

The project is a combination of the course's earlier modules, with the
assigned K3/S2/Q4 choices determining which structures are used:

| Homework | Project connection |
|---|---|
| **HW1 — bits/status** | `project/bits.[ch]` supplies `get_field()`/`set_field()` for the packed status word. |
| **HW2 — modules and Makefiles** | The project keeps sensor, FSM, store, queue, report, clock, and main in separate modules; the Makefile explicitly lists sources and tracks header dependencies. |
| **HW3 — pointers** | The iom361 base is passed as a pointer; the store and queue interfaces use opaque ADT pointers and the BST uses child pointers. |
| **HW4 — tally ADT** | The opaque type, fixed pool, validation-before-mutation, and sorted-data ideas inform the store and queue interfaces. |
| **HW5 — state machines** | The lock homework's table-driven state/event/action pattern is extended to the turnstile's four states. |
| **HW6 — iom361 and sensors** | Register reads, raw-value conversion, scenario-driven replay, and the rule against module-level printing are adapted. The supplied iom361 files are copied unchanged. |
| **HW7 — opaque ADTs and dynamic structures** | The queue API and encapsulation follow the ADT practice; this project chooses a fixed ring because S2's capacity is known. |
| **HW8 — BST** | The record store uses BST insertion, search, height, and in-order traversal; the null-before-dereference search discipline is retained. |
| **HW9 — hash table** | The hash table is not used for K3: the project sheet explicitly assigns a BST ordered by two fields. |

This is an integration project, not a literal copy of every homework. The
assigned data structures and behavior determine which homework techniques
fit.

## 13. Tests and running the program

The PDF's §6 asks for unit tests of comparison, clock boundaries, store
operations, queue corner cases, report thresholds, status packing, and sensor
conversion, plus seven scenario tests. The project has these in
`project/tests/test_project.c`, `project/tests/regress.sh`, and
`project/scenarios/`:

1. Normal operation
2. Queue full and overflow
3. Temperature and humidity thresholds
4. Fire and recovery
5. Unexpected switch changes across states
6. A 36-reading report
7. Midnight rollover

The report scenario is checked twice: once for its trace and once for its
`--report` output. The last line of the regression runner summarizes the
scenario comparisons.

Build and test inside WSL Ubuntu, as required by the repository instructions:

```sh
cd /mnt/c/ECE361_C/project
make
make test
make sanitize
```

Run the trace or report modes with:

```sh
./turnstile scenarios/normal.txt
./turnstile scenarios/report.txt --report
```

The verified run passed **156 unit checks and 8 scenario-output comparisons**;
the sanitizer run also completed successfully. To remove generated build
files afterward, use `make clean`.

## 14. Design reflection

The four required states capture the main turnstile situations and map
cleanly to the LEDs. They do not represent fire, humidity lockout, or queued
credit as states, so those are represented as environment/queue memory
outside the four-state enum. This keeps the required state set intact, but it
means `UNLOCKED` can represent either a paid passage or fire fail-open. A
larger design might add explicit fire and interlock states to make the state
meaning clearer, at the cost of a larger table and more transitions to test.

The queue's five-entry ring is a good fit for the fixed S2 capacity: it has
constant-time operations and no per-coin allocation, while a linked list
would provide easier growth but require node management. These tradeoffs and
the full silent-rule decisions are recorded in [`project/SPEC.md`](project/SPEC.md).
