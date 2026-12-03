#!/bin/sh
# On the target, with the policy in force: what each program may and may
# not reach. Prints ok / not ok lines. NOT YET RUN on QNX.
n=0
fail=0
check() {
	n=$((n + 1))
	if eval "$2" >/dev/null 2>&1; then echo "ok $n - $1"; else echo "not ok $n - $1"; fail=1; fi
}
check "carside-mcp's type may read the car's side" 'on -T carside_mcp_t cat /dev/carside/status'
check "carside-mcp's type may not open the bus to write" '! on -T carside_mcp_t sh -c "echo x > /dev/can0/tx0"'
check "carside-mcp's type may not open the bus to read" '! on -T carside_mcp_t sh -c "exec 3</dev/can0/rx0"'
check "carsided's type may read the bus" 'on -T carsided_t sh -c "exec 3</dev/can0/rx0"'
check "carsided's type may not write to the bus" '! on -T carsided_t sh -c "echo x > /dev/can0/tx0"'
check "carside-act's type may write to the bus" 'on -T carside_act_t sh -c "exec 3>/dev/can0/tx0"'
echo "# $n checks"
exit $fail
