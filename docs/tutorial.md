# One device, two channels: letting a program read and not write, on QNX 8.0

**Draft. Not yet run on QNX 8.0.** Every command here must be run on a
QNX 8.0 target and its output checked before this is published; parts
in [square brackets] wait for that run. The program type-checks against
stand-in declarations off QNX, and that is all so far.

You have a device, say a CAN bus or a motor, and two kinds of program
that use it: some only need to read it, one may write to it. On most
systems "only read" is a promise the reading program keeps. On QNX 8.0
you can make the kernel keep it, with two pieces:

1. a **resource manager** that publishes the reading side and the
   writing side **on two different channels**, and
2. a **security policy** that lets each program's type connect only to
   the channels it needs.

This tutorial builds both for a tiny device (one number), runs it on
QNX 8.0 in QEMU, and shows the refusal. carside, the project it comes
from, uses the same shape for a CAN bus (`qnx/carbus.c`).

**You need:** QNX SDP 8.0 (free under QNX Everywhere) on Linux or
Windows, and a QNX 8.0 target; here the QEMU x86_64 image made with
`mkqnximage`.

## 1. Why two channels

A QNX resource manager publishes a path (`/dev/twochan/get`) with
`resmgr_attach()`. Behind that path is a **channel**: clients that open
the path are connected to that channel and send it messages. The
security policy does not reason about paths or read/write flags; it
says which **types** of process may **connect** to which types of
**channel**. So if reading and writing share one channel, any program
that may read may also write. Give each its own channel, and the policy
can tell them apart.

## 2. The resource manager

The whole program is [`tutorial/twochan.c`](tutorial/twochan.c). The
parts that matter:

```c
static dispatch_t *publish(const char *path, iofunc_attr_t *attr, resmgr_io_funcs_t *io, mode_t mode) {
    dispatch_t *dpp = dispatch_create_channel(-1, 0); /* a channel of its own */
    ...
    resmgr_attach(dpp, &ra, path, _FTYPE_ANY, 0, &connect_funcs, io, attr);
    return dpp;
}

int main(void) {
    ...
    get_io.read = get_read;     /* /dev/twochan/get only reads */
    set_io.write = set_write;   /* /dev/twochan/set only writes */
    dispatch_t *get_dpp = publish("/dev/twochan/get", &get_attr, &get_io, 0444);
    dispatch_t *set_dpp = publish("/dev/twochan/set", &set_attr, &set_io, 0222);
    pthread_create(&t, NULL, serve, set_dpp);
    serve(get_dpp);
}
```

`dispatch_create_channel()` is called once per path, so each path has
its own channel, and each channel its own thread running
`dispatch_block()` / `dispatch_handler()`. The read handler answers
with the value as text; the write handler takes a number with
`resmgr_msgget()`.

Build it with the SDP's environment loaded:

```
source ~/qnx800/qnxsdp-env.sh
qcc -Vgcc_ntox86_64 -o twochan twochan.c
```

[After the run: the build's output, and any change qcc asked for.]

## 3. Run it without a policy

Copy `twochan` to the target (`scp -P 2222 twochan root@127.0.0.1:/tmp/`
with the QEMU image's forwarded ssh port) and:

```
/tmp/twochan &
cat /dev/twochan/get        # 0
echo 42 > /dev/twochan/set
cat /dev/twochan/get        # 42
```

[After the run: the real output.]

## 4. The policy

QNX 8.0's documented way to make a policy is to let the system record
what it does, then tighten it:

1. Build an image that records: `mkqnximage --type=qemu --secpol=open`
   (with `--secpol=open`, `secpolgenerate` records each connection as
   it happens).
2. Start the programs under the types you want them to have, with
   `on -T TYPE`, and use them as normal.
3. Take the recorded rules from `/dev/secpolgenerate/policy`, add your
   own, compile with `secpolcompile`, and build the image again with
   `--secpol=secure --policy=FILE`.

The rules this tutorial adds:

```
type twochan_t;        # the resource manager
type twochan_get_t;    # its reading channel
type twochan_set_t;    # its writing channel
type reader_t;         # a program that may only read
type writer_t;         # a program that may write

allow_attach twochan_t /dev/twochan/get twochan_get_t;
allow_attach twochan_t /dev/twochan/set twochan_set_t;

allow { reader_t writer_t } twochan_get_t:channel connect;
allow writer_t twochan_set_t:channel connect;
```

`allow_attach` gives the channel behind each path its own type;
`channel connect` says who may connect to it. `reader_t` has no rule
for `twochan_set_t`, so the kernel refuses its connection.

[After the run: the exact rule names `secpolgenerate` wrote for
`resmgr_attach` (the abilities a resource manager needs to publish a
path), and whether anything else had to be added.]

## 5. See the refusal

On the image with the policy in force:

```
on -T twochan_t /tmp/twochan &
on -T reader_t cat /dev/twochan/get                 # works
on -T reader_t sh -c 'echo 7 > /dev/twochan/set'    # refused
on -T writer_t sh -c 'echo 7 > /dev/twochan/set'    # works
```

[After the run: the real output, including the error the refused
`open()` gives.]

Note what did *not* change: `/dev/twochan/set` is still mode `0222`,
writable by everyone as far as file permissions go. The refusal comes
from the policy, before the resource manager ever sees the request.

## 6. Where to go from here

- carside's `qnx/carbus.c` does this for a CAN bus: `rx0` and `tx0` on
  two channels, answering the same `devctl` requests as QNX's CAN
  drivers, so programs that may only read the bus cannot send a frame.
- Its `qnx/check-policy.sh` checks each refusal in a script, which is
  worth having before you trust a policy.
