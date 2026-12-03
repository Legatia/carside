# Stand-ins for QNX's headers

Declarations written for carside from QNX's public documentation, only so
that `scripts/qnx-typecheck.sh` can type-check the programs in `qnx/` with
an ordinary compiler. They are not QNX's headers, are never used for a real
build (qcc uses the SDP's own), and do not behave like QNX.
