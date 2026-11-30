# Project 15: Turnstile

**Student:** Xinyi Xu  
**Course:** ECE 361, Fall 2026  
**Assigned variant:** Project 15, device type C, key K3, structure S2,
report Q4

This directory contains the coin-operated subway turnstile project. The
design decisions, transition table, status layout, and testing plan are in
[`SPEC.md`](SPEC.md). [`ASSIGNMENT.md`](ASSIGNMENT.md) summarizes the
assigned project sheet. The original PDF is
`ece361_project_15_Xu_Xinyi.pdf` and is intentionally not tracked because
repository build rules ignore PDFs.

## Build and run

Build and test in WSL Ubuntu, not with the native Windows compiler:

```sh
cd /mnt/c/ECE361_C/project
make
make test
make sanitize
make clean
```

Replay a scenario to print one UTC trace line per tick:

```sh
./turnstile scenarios/normal.txt
```

Replay it and print only the Q4 rate-of-change report:

```sh
./turnstile scenarios/report.txt --report
```

Scenario inputs, expected traces, and the expected report are all in
`scenarios/`. `make test` runs the unit tests and compares every scenario
output with its checked-in expected file.

## Source layout

- `main.c`: scenario parsing, clock advancement, switch-edge detection,
  event generation, replay, hardware output, and record creation.
- `sensor.[ch]`: register reads and conversion to rounded `reading_t` values.
- `fsm.[ch]`: transition table, state/event/action enums, and the HW1-based
  status word pack/unpack functions.
- `store.[ch]`: opaque binary search tree ordered by state then timestamp.
- `aux.[ch]`: opaque five-entry FIFO ring queue of pending paid passages.
- `report.[ch]`: the time-ordered temperature-rise anomaly report.
- `clock.[ch]`: UTC formatting using `gmtime()` and `strftime()`.
- `iom361_r4.[ch]`: the supplied hardware model, copied unchanged.
- `bits.[ch]`: the HW1 bit-field library used by the status word.
- `tests/`: unit tests and the scenario regression runner.

The temperature fire interlock is 60.0 °C on and below 45.0 °C off. The
additional humidity safety band is 10.0 through 90.0 %RH, inclusive. These
values and the behavior at their boundaries are documented and tested.
