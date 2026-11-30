#!/bin/sh
# tests/regress.sh - the scenario regression tests.
#
# Every scenarios/<name>.txt is replayed twice:
#   - the trace is compared with scenarios/<name>.trace;
#   - if scenarios/<name>.report exists, --report is compared with it.
#
# Run from project/ after `make`:
#     sh tests/regress.sh
#
# The script exits nonzero if any comparison failed, so `make test`
# fails loudly. It prints one PASS or FAIL line per comparison and a
# final line with the number that passed and failed.

# Work from the project root no matter where the script was started.
cd "$(dirname "$0")/.." || exit 1

passed=0
failed=0

for scen in scenarios/*.txt; do
    name=$(basename "$scen" .txt)

    # ---- the trace ----
    out="tmp_regress_${name}.trace"
    if ! ./turnstile "$scen" > "$out"; then
        echo "FAIL  scenario $name (turnstile exited nonzero)"
        failed=$((failed + 1))
    elif [ ! -f "scenarios/$name.trace" ]; then
        echo "FAIL  scenario $name (missing scenarios/$name.trace)"
        failed=$((failed + 1))
    elif diff -u "scenarios/$name.trace" "$out"; then
        echo "PASS  scenario $name trace"
        passed=$((passed + 1))
    else
        echo "FAIL  scenario $name trace"
        failed=$((failed + 1))
    fi
    rm -f "$out"

    # ---- the report, when this scenario has an expected one ----
    if [ -f "scenarios/$name.report" ]; then
        out="tmp_regress_${name}.report"
        if ! ./turnstile "$scen" --report > "$out"; then
            echo "FAIL  scenario $name report (turnstile exited nonzero)"
            failed=$((failed + 1))
        elif diff -u "scenarios/$name.report" "$out"; then
            echo "PASS  scenario $name report"
            passed=$((passed + 1))
        else
            echo "FAIL  scenario $name report"
            failed=$((failed + 1))
        fi
        rm -f "$out"
    fi
done

echo "SCENARIO tests: $passed passed, $failed failed"

if [ "$failed" -eq 0 ]; then
    exit 0
fi

exit 1
