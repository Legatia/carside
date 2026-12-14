# A resource manager behind a security policy on QNX 8.0: from recording to refusal

Every command here was run on QNX 8.0 (SDP 8.0, x86_64 in QEMU, images
made with `mkqnximage`) on 2026-12-14, and the outputs are the real
ones. It also tells where our first idea was wrong, because the way we
found out is the useful part.

You have a device, say a CAN bus or a motor, and programs that should
reach it, and one program that must not: in carside, the project this
comes from, that is the program an AI agent talks to. On most systems
"I will not touch the bus" is a promise that program keeps. On QNX 8.0
the kernel can keep it, with two pieces:

1. a **resource manager** that publishes the device as paths, and
2. a **security policy** that says which types of process may connect
   to it.

This tutorial builds both for a tiny device (one number), and gets the
policy the way QNX means you to: by letting the system record what it
does, then keeping only what you want.

**You need:** QNX SDP 8.0 (free under QNX Everywhere) on Linux or
Windows, and QEMU. The image comes from the SDP's own `mkqnximage`.

## 1. What a policy can and cannot tell apart

A QNX resource manager publishes a path (`/dev/twochan/get`) with
`resmgr_attach()`. Behind the path is a **channel**: a client that
opens the path is connected to that channel and sends it messages.

Our first design gave the reading path and the writing path a channel
each, and planned a policy that gave each *channel* its own type, so a
program could be allowed to connect to one and not the other. **QNX 8.0
does not work that way**, and the recorder in step 4 showed it in one
line. A process has a type; a process may connect to a server when its
type holds the ability `channel_connect` for the *server's* type. All
the channels of one process are behind that one decision.

So the rule to design by: **what must be fenced apart must be in
separate processes.** Reading against writing on one device is then a
matter of the path's permissions and the user, or of two server
processes. The two channels are still worth having (each gets its own
thread, so a slow writer does not hold up readers), but they are not a
security boundary.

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

The read handler answers with the value as text; the write handler
takes a number with `resmgr_msgget()`.

Build it with the SDP's environment loaded:

```
source ~/qnx800/qnxsdp-env.sh        # qnxsdp-env.bat on Windows
qcc -Vgcc_ntox86_64 -Wall -Wextra -o twochan twochan.c
```

One thing `qcc` asked for that reading the documentation had not:
include `<sys/iofunc.h>` **before** `<sys/dispatch.h>`. The other way
round, `RESMGR_OCB_T` is `void` in your handlers and `ocb->offset` does
not compile ("request for member 'offset' in something not a structure
or union").

## 3. An image, and a run without a policy

```
mkdir vm && cd vm
mkqnximage --noprompt --type=qemu --arch=x86_64 --ssh-ident=$HOME/.ssh/id_ed25519.pub
qemu-system-x86_64 -smp 2 -cpu max -m 1G \
  -drive file=output/disk-qemu.vmdk,if=ide,id=drv0 -kernel output/ifs.bin \
  -netdev user,id=net0,hostfwd=tcp:127.0.0.1:2222-:22 -device virtio-net-pci,netdev=net0 \
  -device virtio-rng-pci -display none -serial file:output/qemu.out
```

(`mkqnximage --run` starts QEMU for you on a Linux host. On Windows it
does not set up networking, so start QEMU as above; the user-mode
network with a forwarded port needs no setup on any host.)

Copy the program over and try it:

```
cat twochan | ssh -p 2222 root@127.0.0.1 'cat > /tmp/twochan && chmod +x /tmp/twochan'
ssh -p 2222 root@127.0.0.1
# /tmp/twochan &
# cat /dev/twochan/get
0
# echo 42 > /dev/twochan/set
# cat /dev/twochan/get
42
# ls -l /dev/twochan
nr--r--r--  1 root root 0 2026-12-14 11:46 get
n-w--w--w-  1 root root 0 2026-12-14 11:46 set
```

## 4. Record a policy

Build a second image that records, and boot it the same way:

```
mkqnximage --noprompt --type=qemu --arch=x86_64 --ssh-ident=... --secpol=open
```

With `--secpol=open` nothing is refused, and `secpolgenerate` writes
down everything every process does. Types that do not exist yet are
made as you use them. Start each program under the type you want it to
have, with `on -T`, and use it as you normally would:

```
# on -T twochan_t /tmp/twochan &
# on -T reader_t cat /dev/twochan/get
0
# on -T stranger_t cat /dev/null
# cat /dev/secpolgenerate/policy
```

The last command prints a whole policy: every type on the system and
what it was seen to need. For ours it had recorded:

```
allow_attach twochan_t {
    /dev/twochan/get
    /dev/twochan/set
};
allow twochan_t self:ability {
    pathspace
    prot_exec
    map_fixed
    public_channel
};

allow reader_t self:ability {
    prot_exec
    map_fixed
    channel_connect:twochan_t
};
```

Read it as: `twochan_t` may attach those two paths, and needs
`pathspace` and `public_channel` to publish them; `reader_t` may
connect to channels of processes of type `twochan_t`. That last line,
`channel_connect:twochan_t`, is where we saw that the fence is around
the server's process and not around one of its channels.

## 5. Keep only what you want

Save the recorded policy as the base, take out what it recorded for
your own types, and write those by hand:
[`tutorial/twochan-policy.txt`](tutorial/twochan-policy.txt).
`stranger_t` gets what any program needs to run and no connection:

```
allow stranger_t self:ability {
    prot_exec
    map_fixed
};
```

The login you start things from must be allowed to hand out the types
(`settypeid`); over ssh as root on this image that is `user_root_t`:

```
allow user_root_t self:ability {
    settypeid:twochan_t,reader_t,stranger_t
    channel_connect:twochan_t
};
```

Put base and additions in one file and build the third image with it
(`mkqnximage` compiles it; `secpolcompile -o my.bin my.policy` on the
host checks it first):

```
cat base.policy twochan-policy.txt > my.policy
mkqnximage --noprompt --type=qemu --arch=x86_64 --ssh-ident=... --secpol=secure --policy=$PWD/my.policy
```

## 6. See the refusal

On the image with the policy in force:

```
# on -T twochan_t /tmp/twochan &
# on -T reader_t cat /dev/twochan/get
0
# echo 7 > /dev/twochan/set
# on -T reader_t cat /dev/twochan/get
7
# on -T stranger_t cat /dev/twochan/get
cat: /dev/twochan/get: Operation not permitted
# on -T nosuch_t cat /dev/twochan/get
on: Undefined type nosuch_t
```

Note what did *not* change: `/dev/twochan/get` is still mode `0444`,
readable by everyone as far as file permissions go, and `stranger_t`
runs as root. The refusal comes from the kernel, at the connection,
before the resource manager sees anything.

## 7. Where to go from here

- carside does this for a CAN bus (`qnx/carbus.c`, a resource manager
  answering the same `devctl` requests as QNX's CAN drivers) and for the
  program an agent talks to: `qnx/secpol-carside.txt` gives that
  program's type no `channel_connect` for the bus's type.
- Its `qnx/check-policy.sh` checks each allowance and each refusal in a
  script. Have one before you trust a policy: run on the image without
  the policy, ours fails, which is how you know it is the policy that
  passes it.
- The recorded policy is a starting point, not an answer. It allows
  everything that happened while it recorded, including your mistakes
  and your test commands. Read what it wrote for your own types and
  write those rules yourself.
