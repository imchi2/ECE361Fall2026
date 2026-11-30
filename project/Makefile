# project - ECE 361, Fall 2026, Project 15: Turnstile.
#
# Build only under WSL (Ubuntu), never with the native Windows gcc:
#
#     wsl -d Ubuntu -- sh -c "cd /mnt/c/ECE361_C/project && make"
#     wsl -d Ubuntu -- sh -c "cd /mnt/c/ECE361_C/project && make test"
#     wsl -d Ubuntu -- sh -c "cd /mnt/c/ECE361_C/project && make clean"
#     wsl -d Ubuntu -- sh -c "cd /mnt/c/ECE361_C/project && make sanitize"
#
# What the flags mean:
#     -std=c11        required by the assignment; the code itself only uses
#                     features that existed by C99
#     -Wall -Wextra   warnings, and the build must stay warning-free
#     -g3 -O0         debug information and no optimisation, so a debugger
#                     shows real variables and exact line numbers
#     -MMD -MP        write a .d file per object, listing the headers it
#                     used, so editing a header rebuilds that object
#     -I.             add project/ to the header search path, so
#                     tests/test_project.c can #include "sensor.h" and so on

CC      := gcc
CFLAGS  := -std=c11 -Wall -Wextra -g3 -O0 -I. -MMD -MP
LDFLAGS :=

# The modules, the program, the unchanged iom361 model, and the tests,
# as an explicit list rather than a wildcard, for readability.
SRCS    := bits.c sensor.c fsm.c store.c aux.c report.c clock.c main.c \
           iom361_r4.c tests/test_project.c
OBJS    := $(SRCS:.c=.o)
DEPS    := $(OBJS:.o=.d)

TURNSTILE_BIN := turnstile
TEST_BIN      := tests/test_project

.PHONY: all test clean sanitize

# Default target: link the program and compile every source file to its
# own object, so a plain `make` also catches a warning in the tests.
all: $(TURNSTILE_BIN) $(OBJS)

# Pattern rule: sensor.c becomes sensor.o, tests/test_project.c becomes
# tests/test_project.o, and so on.
%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

# The program: every module except the test file.
turnstile: bits.o sensor.o fsm.o store.o aux.o report.o clock.o main.o \
           iom361_r4.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@

# The unit tests have their own main(), so main.o is not linked in.
$(TEST_BIN): tests/test_project.o bits.o sensor.o fsm.o store.o aux.o \
             report.o clock.o iom361_r4.o
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -o $@

# Run the unit tests first. They exit nonzero on a failure, which stops
# make before the scenario regression runs. Then replay every scenario
# in scenarios/ and diff each trace (and report) against its expected
# output.
test: $(TEST_BIN) $(TURNSTILE_BIN)
	./$(TEST_BIN)
	sh tests/regress.sh

# Rebuild and run everything under the sanitizers the project sheet
# names. The CFLAGS on the command line replaces the normal CFLAGS, so
# the original flags are carried along explicitly.
sanitize:
	$(MAKE) clean
	$(MAKE) CFLAGS="$(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer" \
	        LDFLAGS="-fsanitize=address,undefined" test

# Remove everything the build produced, including both programs and any
# temporary files the regression script leaves behind.
clean:
	rm -f $(OBJS) $(DEPS) $(TURNSTILE_BIN) $(TEST_BIN)
	rm -f tmp_regress_*.trace tmp_regress_*.report

# Read back the header dependencies written by -MMD. They are included
# last so the rules above are already known when they load.
-include $(DEPS)
