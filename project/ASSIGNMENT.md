# Assigned Project Sheet — Project 15: Turnstile

**Student:** Xinyi Xu  
**Course:** ECE 361, Fall 2026  
**Assigned variant:** Project 15, device type C (access and motion machine),
key K3, second structure S2, report Q4.

The source assignment is `ece361_project_15_Xu_Xinyi.pdf` in this directory.
This Markdown file records the requirements and assigned variant needed to
understand the implementation; the PDF remains the authoritative full sheet.
PDFs are excluded from the repository by its `.gitignore` rules.

## Device and hardware

Build a coin-operated subway turnstile using the ECE 361 `iom361` version 4.0
model. It reads three switches and drives two LEDs plus an RGB LED. Each tick
also reads temperature and humidity. The supplied `iom361_r4.c` and
`iom361_r4.h` must remain unchanged.

Switches are rising-edge events:

| Bit | Switch | Meaning |
| --- | --- | --- |
| 0 | COIN | Insert one coin |
| 1 | PUSH | Someone pushes the arm |
| 2 | RESET | Clear VIOLATION |

| LED bit | Name | Meaning |
| --- | --- | --- |
| 0 | UNLOCK | Lock released |
| 1 | ALARM | Violation alarm |

Required states are LOCKED (initial), UNLOCKED (paid), PASSING (a passage is
under way), and VIOLATION (pushed while locked). Each coin pays for one
passage; PASSING lasts three ticks. A push while locked causes VIOLATION,
which lasts until RESET. At or above 60.0 °C, the machine fails open and stays
UNLOCKED until the temperature is below 45.0 °C; fire must not consume queued
coins. Temperature and humidity readings must still be recorded during
interlocks.

The assigned additions are:

- **K3:** binary search tree ordered by state, then timestamp.
- **S2:** FIFO queue for pending paid passages, capacity five; reject and
  count a sixth waiting coin.
- **Q4:** report each reading whose temperature rose by more than 3.0 °C since
  the previous reading. The threshold is a parameter; the first reading is
  never an anomaly.

## Required program behavior and files

The program must support:

```text
./turnstile scenario.txt
./turnstile scenario.txt --report
```

A scenario begins with a Unix start timestamp. Later lines contain tick,
temperature, humidity, and hexadecimal switch register; comments start with
`#`, and values hold between scenario lines. Replay advances one second per
tick, reads inputs through iom361, applies the state machine, writes outputs,
stores one record per tick, and prints a UTC trace. `--report` prints only the
rate-of-change report.

The project deliverables are `sensor.[ch]`, `fsm.[ch]`, `store.[ch]`,
`aux.[ch]`, `report.[ch]`, `main.c`, unchanged `iom361_r4.[ch]`, a Makefile,
unit and scenario tests, scenario input and expected-output files, `SPEC.md`,
`AI_USAGE.md`, and this `ASSIGNMENT.md`.

## Required tests

The Makefile must provide `make`, `make test`, and `make clean`. The build is
`gcc -std=c11 -Wall -Wextra` with no warnings; the suite must also run cleanly
under AddressSanitizer and UndefinedBehaviorSanitizer.

Unit tests cover the record comparison; clock formatting across midnight and
the 2027 February/March boundary; tree insertion, search, in-order traversal,
count, height, and destruction; FIFO empty/full/rejection/wrap behavior;
report boundary cases; status pack/unpack; and sensor conversions at 0 °C,
100 °C, and a rule threshold.

At least seven scenario tests cover normal operation, queue overflow,
threshold boundaries, fire, unexpected switch inputs, a 30-or-more-reading
report, and midnight. Each input has its expected trace; the report scenario
also has expected `--report` output.

See [`SPEC.md`](SPEC.md) for this variant's complete decisions, including the
humidity safety band and other cases the sheet leaves open.
