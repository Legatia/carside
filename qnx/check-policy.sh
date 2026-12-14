#!/bin/sh
# On the target, with the policy in force (an image built with
# --secpol=secure and qnx/secpol-carside.txt in its policy) and carside
# started by qnx/start.sh: what each program's type may and may not
# reach. Prints ok / not ok lines. Run on QNX 8.0; each refusal is the
# kernel's "Operation not permitted" at open().
n=0
fail=0
check() {
	n=$((n + 1))
	if eval "$2" >/dev/null 2>&1; then echo "ok $n - $1"; else echo "not ok $n - $1"; fail=1; fi
}
check "carside-mcp's type may read the car's side" 'on -T carside_mcp_t cat /dev/carside/status'
check "carside-mcp's type may not open the bus to read" '! on -T carside_mcp_t cat /dev/can0/rx0'
check "carside-mcp's type may not open the bus to write" '! on -T carside_mcp_t dd if=/dev/null of=/dev/can0/tx0 count=0'
check "carside-mcp's type may not read the bus's clock" '! on -T carside_mcp_t cat /dev/carbus/clock'
check "carsided's type may reach the bus" 'on -T carsided_t cat /dev/carbus/clock'
check "carside-act's type may open the bus to write" 'on -T carside_act_t dd if=/dev/null of=/dev/can0/tx0 count=0'
check "a type the policy does not know cannot be used" '! on -T nosuch_t cat /dev/carside/status'
echo "# $n checks"
exit $fail
