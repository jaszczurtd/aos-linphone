# aos-linphone architecture

[Project overview](README.md) | [Contributing](CONTRIBUTING.md)

This document describes how aos-linphone is built: its layers, the
repository layout, the compatibility layer that lets the linphone stack run
on the system and the tests. Every part builds for AROS x86_64 and for
MorphOS; where MorphOS differs, the sections say so.

## Layers

The linphone stack is written for POSIX systems. aos-linphone keeps the
upstream code almost untouched and adds what the system lacks underneath
it. From the bottom up:

1. The compatibility layer (`compat/`) gives the stack a POSIX view of the
   AROS (and MorphOS) network API and the few system functions it needs,
   so the stack builds without changes for each system quirk. See
   [the compatibility layer](#using-the-compatibility-layer) below.
2. The libraries in `deps/` are ports of the third-party code the SDK
   needs: jsoncpp, speex, libxml2, mbedtls, libsrtp, opus, libvpx, libyuv
   and libjpeg-turbo.
3. The linphone stack itself (bctoolbox, belr, belle-sip, ortp,
   mediastreamer2 and liblinphone) comes from the upstream `linphone-sdk`,
   built with a few source changes from `patches/`. See
   [sdk/README.md](sdk/README.md).
4. The devices in `devices/` plug into mediastreamer2: an AHI sound card,
   a camera, a video display that hands call pictures to the user
   interface, and the Mire test camera, with the sources the card and the
   camera take their data from: the microphone on `ahi.device`, USB
   cameras through VHI, and raw files. See
   [Devices and sources](#devices-and-sources) below.
5. The programs in `apps/` link all of the above statically. `aos-phone`
   runs the linphone core in its own thread and talks to its Zune windows
   through fixed-size queues; its [README](apps/aos-phone/README.md)
   describes the structure.
6. `drivers/` holds system modules ported from AROS to MorphOS, each a
   separate CMake project under the AROS Public License: `drivers/uvc/`
   is the Poseidon class for USB video cameras, and `drivers/xhci/` the
   USB 3 host controller driver `pcixhci.device`, whose ports carry the
   isochronous transfers of high-speed cameras, which the EHCI driver of
   MorphOS does not.

### Devices and sources

The program registers its devices with the mediastreamer2 factory of the
linphone core, since AROS loads no mediastreamer2 plugins. liblinphone
calls the program's `aos_ms_factory_init()` for that (patch 0014 of the
SDK) as soon as it creates the factory, before the core picks its sound
devices and camera from `linphonerc`. Each unit of `ahi.device`, 0 to 3, is
a sound card of its own (`AHI: unit 0` and on), and
`devices/ahi/ahi_units.c` reads which audio mode the AHI preferences give
each unit, so the settings window can name it. The AHI cards
and the camera run threads of their own while their streams run: a card
plays through a writer thread and captures through a reader thread, and
the camera grabs pictures in a thread too. These threads exchange data
with the MSTicker thread of the stream through a queue under a mutex, so
a slow device never holds up the ticker.

The camera and the microphone of an AHI card take their data from a
source (`devices/source.h`). A source only opens itself for a stream,
waits for the next picture or the next 20 ms of sound, and closes; the
device does the rest. There are three kinds:

- `devices/ahi/ahi_source.c` records a unit of `ahi.device` at 48 kHz mono.
  A thread of its own holds the message port and the I/O request and reads
  20 ms portions with `CMD_READ`, each continuing at the `io_Offset` of the
  one before, so AHI records without gaps. It waits for each request
  together with `SIGBREAKF_CTRL_F`, which closing the source sends, and
  aborts a request that never completes (an AHI mode that cannot record),
  so a call can always end. The writer of an AHI card waits the same way.
- `devices/vhi/vhi_camera.c` grabs from the VHI libraries that
  `uvc.class` publishes for USB cameras (`uvc0.vhi` and on). It picks the
  uncompressed (YUY2) mode nearest to the size the stream asks for and
  takes each picture as RGB24, converted by `uvc.class`. Each library
  present at start becomes a camera `VHI: <card name> (uvc<n>)`. On
  MorphOS it compiles against the headers of the port in `drivers/uvc/`;
  its cameras deliver pictures on a controller of `drivers/xhci/`.
  Systems without `uvc.class` build `vhi_none.c`, which registers no
  camera.
- `devices/files/` plays raw files, which `aos-phone` offers as test
  options.

The microphone and the loudspeaker run on clocks of their own, and the
MSTicker of the stream on the system clock. The writer of an AHI card
therefore drives the ticker from the number of samples AHI has played
(`ms_ticker_synchronizer_update()`), so the stream neither starves the
card nor piles up sound in front of it.

A source delivers whatever format it has. mediastreamer2 resamples the
captured sound for the codec, and the camera converts each picture from
RGB24 to YUV420P with libyuv in its own thread. The camera does that
conversion itself because mediastreamer2 built with libyuv reads its
RGB24 formats unlike their names: `MS_RGB24` as blue, green, red into
full-range YUV, and `MS_RGB24_REV` as red, green, blue stored from the
bottom row up.

## Layout

| Path | Contents |
|---|---|
| `compat/` | compatibility layer: `libaosnet` and `libaoscompat` |
| `tests/` | tests of the layer, run on the target system (so far AROS and MorphOS) |
| `cmake/` | CMake toolchain files and platform descriptions for AROS x86_64, MorphOS and AmigaOS 4 |
| `third_party/linphone-sdk` | upstream linphone-sdk, pinned as a submodule |
| `patches/` | source changes applied to the submodule, and the GCC patches of the MorphOS toolchain, see [patches/README.md](patches/README.md) |
| `deps/` | ports of the libraries the SDK needs: jsoncpp, speex, libxml2, mbedtls, libsrtp, opus, libvpx, libyuv, libjpeg-turbo |
| `sdk/` | SDK build settings and documentation |
| `scripts/` | `build-sdk.sh`, which builds and installs everything above, `package.sh`, which packs the programs (and the MorphOS drivers), `build-release.sh`, which does both and builds the programs in between, `build-morphos-toolchain.sh` and `build-amigaos4-toolchain.sh`, which build the MorphOS and AmigaOS 4 cross toolchains, and `cpd.sh`, which looks for copied code (see [CONTRIBUTING.md](CONTRIBUTING.md)) |
| `devices/` | devices for mediastreamer2: the AHI sound card, the camera, the video display, the Mire test camera, and the sources: the AHI microphone, the VHI cameras and raw files |
| `apps/aos-register/` | SIP registration test program, see [its README](apps/aos-register/README.md) |
| `apps/aos-phone/` | the SIP client with a Zune (AROS) or MUI (MorphOS) interface, see [its README](apps/aos-phone/README.md) |
| `drivers/` | USB drivers ported from AROS to MorphOS: `uvc.class` and `pcixhci.device`, see [drivers/README.md](drivers/README.md) |
| `tools/` | host tools for the tests: `sip-registrar` |
| `.githooks/` | git hooks, see [CONTRIBUTING.md](CONTRIBUTING.md) |
| `.github/workflows/` | the GitHub Actions workflow that builds and packs the programs for both systems, see [Packing](#packing) |

## Building the compatibility layer

You need the AROS x86_64 cross toolchain built by the AROS `configure`
(crosstools), which also provides the AROS SDK as its sysroot, plus CMake
3.16 or later.

```sh
cmake -S . -B build -G Ninja \
      -DCMAKE_TOOLCHAIN_FILE=cmake/aros-x86_64.cmake \
      -DAROS_TOOLCHAIN_DIR=/path/to/toolchain
cmake --build build
```

`AROS_TOOLCHAIN_DIR` is the directory that holds `x86_64-aros-gcc`. The
build produces `compat/libaosnet.a`, `compat/libaoscompat.a` and the test
programs. Warnings are errors in this project's code; `-DAOS_WERROR=OFF`
turns that off.

For MorphOS, `scripts/build-morphos-toolchain.sh <work dir>` builds the
cross toolchain without root: GCC 15.2 with the MorphOS SDK 3.20 from
pkgsrc, plus the patches in `patches/ppc-morphos-gcc/`. Its toolchain
directory is `<work dir>/pkg/gg`; configure with
`-DCMAKE_TOOLCHAIN_FILE=cmake/morphos-ppc.cmake` and
`-DMORPHOS_TOOLCHAIN_DIR=<work dir>/pkg/gg`. The script header tells what
it downloads and how long it takes. The SDK it installs may not be
distributed separately, so keep the toolchain to yourself.

For AmigaOS 4, `scripts/build-amigaos4-toolchain.sh <work dir>` also builds
the cross toolchain without root: GCC 11.5 and binutils 2.40 with the adtools
patches, the C libraries newlib, clib2 and clib4, and the AmigaOS 4.1 SDK
54.25, all in `<work dir>/cross`. Configure with
`-DCMAKE_TOOLCHAIN_FILE=cmake/amigaos4-ppc.cmake` and
`-DAMIGAOS4_TOOLCHAIN_DIR=<work dir>/cross`. The layer, its tests, the
linphone SDK and the programs build; none of them has run on AmigaOS 4 yet
([PORTS.md](PORTS.md)). The AmigaOS SDK is copyright Hyperion Entertainment, so this toolchain stays with you too.

The whole SDK, with the layer, the libraries from `deps/` and the patched
linphone stack, is built by `scripts/build-sdk.sh`; see
[sdk/README.md](sdk/README.md).

## Running the tests

The tests are AROS programs. CTest runs them through a command you supply
that copies a program to a running AROS system, starts it and returns its
exit code:

```sh
cmake -B build -DAOS_TEST_RUNNER="/path/to/runner;--timeout;120"
ctest --test-dir build --output-on-failure
```

The tests also build for MorphOS (`cmake/morphos-ppc.cmake`), where they
are started by hand.

The runner receives the program path followed by its arguments. Each test
prints one `PASS` or `FAIL` line per check and returns 0 when all of them
pass. Lines starting with `info:` report measurements and properties of the
AROS network stack that the tests do not judge.

The network tests need AROSTCP running with a configured interface.
`test_net_resolve` also expects at least one DNS server from the network
configuration. `test_dns` (in `apps/aos-phone/tests`) resolves real names,
`sip.linphone.org` by default, with `getaddrinfo()` and with the resolver of
belle-sip (A and SRV records), so its DNS server has to reach the internet.
Its optional third argument names a host of the local link (`name.local`),
which belle-sip then has to resolve through mDNS; the fourth, a name without
a domain that only mDNS knows (as `name.local`), which belle-sip has to try
under `.local`. Both need a system that asks mDNS, such as AROS with `mdnsd`;
the MorphOS network stack does not. `test_direct_from` runs a
linphone core without an account and checks the From of a message and of
a call to a peer on 127.0.0.1; it fails without patch 0017 only when the
system has a default route.
`test_https` fetches `https://subscribe.linphone.org/api/ping` through
belle-sip's HTTP client, the one liblinphone's account services use, and
checks the certificate against `share/linphone/rootca.pem`, which has to lie
next to the program, as the belr grammars do.
`test_hw_sources` records from AHI unit 0 and grabs from a USB camera of
`uvc.class`; without such a camera it skips the camera part. No other
program may use the devices meanwhile.

## Packing

`scripts/package.sh` packs a build of `aos-phone` (and, with `-r`,
`aos-register`) into `aos-linphone-<version>-<target>.lha` and `.zip` in
`builds/`, which git ignores; `<target>` is `aros-x86_64` or `morphos-ppc`,
whichever system the build was configured for. The SDK, the programs and
the drivers build with `-O2 -g1`, the compatibility layer with `-g1`
(function names and line tables, without types and local variables), and
every archive comes in two variants of that one build. The release
archives hold the programs and drivers stripped with the `strip` of the
toolchain (`--strip-unneeded -R .comment`, as AROS and the MorphOS SDK
strip their own), and the `-debug` archives hold them as built. Both run
the same code, so an address from a crash of the release program can be
looked up in the debug one, for example with `addr2line`. The libraries
from `deps/` build without debug information. Each archive holds the
drawer `aos-linphone` with the programs, their icons, the files they read
from `share/`, the documentation and `SOURCE.txt`, which names the commits
of the source as the AGPL asks, plus the drawer icon `aos-linphone.info`
next to it. With `-d`, the script also packs the given drivers into
`aos-linphone-drivers-<version>-<target>.lha` and `.zip`: the drawer
`aos-linphone-drivers` with the drivers in the directories of the system
they go to, [drivers/README.md](drivers/README.md), their licence and
`SOURCE.txt`. The LHA archive needs an lha archiver (LHa for UNIX or
jlha-utils); `--no-lha` makes the ZIP archives alone.
The script header lists the options.

The version lives in `cmake/version.cmake`: version.revision, the form of
AmigaOS version strings, and the date of the release. The programs carry it
in their `$VER:` string, which the `Version` command shows. Archive names
follow the release tags: `0.1` on the commit tagged `v0.1`,
`0.1-3-g1234abc` three commits later. A release sets both lines in that
file, commits, and tags the commit:

```
git tag -a v0.1 -m "aos-linphone 0.1"
git push origin v0.1
```

`package.sh` stops when a commit tagged `v*` carries another version, so a
tag cannot publish archives with a different version inside.

`scripts/build-release.sh <toolchain> <work dir>` does the whole chain for
the system of the toolchain: the SDK (skipped when the prefix in the work
directory already holds it), both programs, on MorphOS also both drivers
in `drivers/`, then `package.sh`. Neither script packs AmigaOS 4 builds yet;
`build-release.sh` stops before it builds anything.

The workflow `.github/workflows/package.yml` runs that chain on GitHub, in
one job per system on Ubuntu 24.04 runners, and keeps the archives of each
system as an artifact of the run. On a tag `v*`, a third job publishes the
archives of both systems as a GitHub release once both have built.

- AROS: the port needs the AROS toolchain and SDK of one AROS revision
  (older SDKs lack parts of bsdsocket.library that the compatibility layer
  uses), so the first run builds them from the AROS sources, as the AROS
  project's own CI does, and caches them under `/opt/aros`, the path the
  toolchain records. That first run takes about 40 minutes, most of it the
  AROS build.
- MorphOS: the job builds the toolchain with
  `scripts/build-morphos-toolchain.sh` into `/opt/morphos` and caches it
  until the pkgsrc commit, the SDK archive or the GCC patches change. It
  builds `ilbmtoicon` for the icons from its one source file in the AROS
  revision above.

Later runs restore the toolchains and the built linphone SDKs from the
cache.

### Submit an AROS release to apkg

Each tagged release carries an apkg manifest beside its stripped AROS ZIP.
The manifest describes x86_64 mainline AROS (ABIv1). It requires a system
built from `21200a1` or later, as described in [AROS.md](AROS.md).

Use the public download URL of that specific ZIP, the accompanying TOML,
and [apkg-pack 0.3.0-rc2](https://github.com/tomaszstaniak/arospkg/releases/tag/apkg-pack-v0.3.0-rc2)
with Python 3.11 or later. The first command previews the submission to
[arospkg-index](https://github.com/tomaszstaniak/arospkg-index). The second
opens the PR through `gh`.

```sh
python3 apkg-pack-0.3.0-rc2.pyz submit "$zip_url" --manifest "$manifest" --dry-run
python3 apkg-pack-0.3.0-rc2.pyz submit "$zip_url" --manifest "$manifest" --pr
```

For a release that predates the TOML asset, generate it with
`bash scripts/apkg-manifest.sh <version> > manifest.toml`, using the
version from the ZIP name. Run the local check with the matching ZIP.

```sh
python3 apkg-pack-0.3.0-rc2.pyz check --manifest manifest.toml "$zip"
```

For a packaging-only update, pass the next package revision as the second
argument and publish the new ZIP at a new URL. Keep the original ZIP at
its URL for clients that still have the older catalogue.

## Using the compatibility layer

Compile every source that calls socket functions, which means the whole
linphone stack, with the layer's header forced in first, and link both
archives:

```sh
-I<prefix>/include -include aos_compat.h ... -laosnet -laoscompat
```

CMake targets that link `aosnet` get both options automatically. With a
hand-written link line, put both archives after the libraries that use
them: the AROS C library supplies weak placeholder `select()` and `pipe()`
functions, which take over silently when the linker meets a reference to
them only after `libaosnet`. Do not link the SDK's `libnet.a`, which
defines its own `select()` and `inet_ntoa()`.

### libaosnet

`aos_compat.h` replaces the bsdsocket.library prototypes and macros of the
AROS SDK with plain POSIX declarations (`socket()`, `sendto()`,
`getaddrinfo()`, `select()` and the rest) that C and C++ code reach under
the same names. The header also:

- sets `FD_SETSIZE` to 1024, because AROS descriptor numbers are
  system-wide and can be larger than the default of 64;
- gives C sources the same feature environment that g++ uses (POSIX.1-2008,
  XSI and BSD), whatever the include order;
- keeps the cancellation-point macros of the AROS `<pthread.h>` out, so C++
  methods named `send()`, `connect()` or `select()` compile.

Behaviour of the library:

- bsdsocket.library is opened once, before `main()` and before C++ static
  constructors, and shared by all threads. Each thread sees its own `errno`.
  When AROSTCP is not running the program still starts, every network call
  fails with `ENETDOWN`, and `select()` or `poll()` on no descriptors still
  sleep for the timeout. `pipe()` fails too, so a linphone core cannot be
  created: check `aos_net_status()` first and tell the user.
- `close()`, `read()`, `write()`, `fcntl()` and `ioctl()` on sockets stay
  with the AROS C library, which hands them to the network stack.
- `select()` and `poll()` wait on sockets only. `poll()` reports any other
  descriptor as `POLLNVAL`, and reports end of stream and socket errors as
  readiness, as `select()` does.
- `pipe()` returns a connected pair of loopback TCP sockets, because only
  sockets can be waited on. It keeps stream semantics, including end of
  stream when the write end is closed. The replacement applies to the whole
  program; it lives in its own object file, linked only when the program
  calls `pipe()`.
- `getaddrinfo()` supports `AI_V4MAPPED` and `AI_ALL`, which the AROS stack
  lacks. Results are copied, so `freeaddrinfo()` may run in any thread.
- `in6addr_any` and `in6addr_loopback` are defined here; the AROS SDK has
  them only in its `net.lib`, which this library replaces.
- `aos_net_dns_servers()` lists the DNS servers configured in AROSTCP, for
  `linphone_core_set_dns_servers()`: the linphone resolver otherwise looks
  for `/etc/resolv.conf`.
- The program must not define its own `SocketBase`; the library provides it.

### libaoscompat

- `iconv()` converts between UTF-8, US-ASCII, ISO-8859-1 and the 8-bit
  character sets of codesets.library. The name `unknown`, which
  `nl_langinfo(CODESET)` returns on AROS, means the system code page.
  Other multi-byte encodings such as UTF-16 are refused.
- `dlopen()` and `dlsym()` always fail and `dlerror()` says why: programs are
  linked statically and load no modules at run time. The same functions are
  also installed as `libdl.a`, so that build systems testing `-ldl` find
  them.
- `get_current_dir_name()` and `getpagesize()`, which the AROS C library
  lacks. `aos_compat.h` also declares `srandom()`, which the AROS C library
  implements but declares only with `_GNU_SOURCE`.
- Entropy, time and timers for mbedtls built with the hooks in
  `deps/mbedtls/aros_user_config.h`: `mbedtls_hardware_poll()` reads
  `getentropy()`, and `mbedtls_ms_time()` and the `mbedtls_timing_*()`
  functions use `CLOCK_MONOTONIC`.
- `backtrace()` reports no frames.
- `setpriority()` refuses with `EPERM`. Threads change their Exec priority
  with `pthread_setschedparam()` (range -2 to 2 on AROS). The rest of
  `<sys/resource.h>` comes from the AROS C library.


### MorphOS

The same headers and archives build for MorphOS with
`cmake/morphos-ppc.cmake` (libnix with libpthread). The MorphOS network
stack keeps socket descriptors per task and numbers them like the files of
the C library, so the backend differs:

- Sockets get numbers of their own, from 512. Each thread works on its own
  copy of a socket, taken from the network stack the first time the thread
  uses it; the copies share the socket's state. `close()` shuts the socket
  down for every thread. A copy in another thread is closed at that
  thread's next call into the library or when the thread ends; until then
  a UDP port stays bound. At exit the library closes what is left of the
  sockets still open, which the network stack would otherwise keep, with
  their ports, until a reboot.
- libnix keeps `close()`, `read()`, `write()` and `fcntl()` for its own
  files, so programs are linked with
  `-Wl,--wrap=close,--wrap=read,--wrap=write,--wrap=fcntl,-u,__wrap_close`.
  CMake targets that link `aosnet` get these options.
- The library does `MSG_DONTWAIT` itself, since the network stack ignores
  it.
- Names are resolved with `gethostbyname()`, IPv4 only. IPv6 sockets fail
  with `EAFNOSUPPORT`; IPv6 address strings are still converted.
- `getaddrinfo()` puts the addresses of a name that lie on a network of
  this computer first, as glibc does. The network stack accepts `connect()`
  of a UDP socket to an address it has no route to and fails only when
  sending, so belle-sip cannot skip such an address and would stop at it.
  This happens without a default route, when a name also has addresses on
  other networks.
- `aos_net_dns_servers()` lists only the servers set by hand
  (`ENV:sys/net/resolv.conf`): the network stack does not report the ones
  it got from DHCP. Without them, belle-sip resolves addresses with
  `getaddrinfo()`, see [sdk/README.md](sdk/README.md#configuration).
- `iconv()` uses the system iconv.library through functions that set
  `errno`, which the library does not. `nl_langinfo(CODESET)` names the
  character set of the user's locale, and mbedtls takes its entropy from
  random.library.
- C++ code is built with `-fuse-cxa-atexit` (the platform files add it to
  every C++ compile), because with GCC's default for MorphOS the
  destructors of `thread_local` objects never run. libaoscompat provides
  `__dso_handle` and `__cxa_atexit()`, which libnix lacks; each
  registration goes to `atexit()` through a trampoline of its own, so static
  destructors keep their place among the other exit handlers.
  `tests/test_cxx_runtime.cpp` checks both.

### AmigaOS 4

`cmake/amigaos4-ppc.cmake` builds the layer with newlib, the pthreads of
the SDK and the native thread model of libstdc++ (`-athread=native`). It
has not run on AmigaOS 4 yet. Roadshow has IPv4 only and numbers its
sockets like the files of newlib, so the backend shares its socket,
`select()`/`poll()` and resolver code with MorphOS (`compat/src/net/mapped/`):

- bsdsocket.library is opened before `main()` and its base shared by all
  threads, as on AROS, so all threads see the same socket descriptors.
  libaosnet gives them numbers of its own, from 512.
- newlib keeps `close()`, `read()`, `write()`, `fcntl()` and `ioctl()` for
  its own files, so programs are linked with
  `-Wl,--wrap=close,--wrap=read,--wrap=write,--wrap=fcntl,--wrap=ioctl,-u,__wrap_close`.
- Name resolution, `MSG_DONTWAIT` and the order of addresses work as on
  MorphOS. `aos_net_dns_servers()` lists the servers Roadshow knows,
  including the ones from DHCP.
- `iconv()` and `nl_langinfo()` come from newlib. libaoscompat adds
  what newlib lacks: `nanosleep()`, `getpagesize()`, the POSIX `timezone`
  and the semaphores of `semaphore.h`, which libvpx needs. mbedtls takes its
  entropy from timer.device.
- newlib hides its POSIX functions from strict C++ (`-std=c++17`);
  `aos_compat.h` turns that off by undefining `__STRICT_ANSI__`.
- The programs keep the classic names of the system calls
  (`__USE_INLINE__`, set in `cmake/amiga-api.cmake`). libauto opens most
  libraries; `apps/aos-phone/src/amigaos4_libs.c` opens muimaster.library
  and cybergraphics.library, which libauto lacks.
- C++ code is built with `-fuse-cxa-atexit`, as on MorphOS. newlib has
  `__cxa_atexit()`; libaoscompat provides `__dso_handle`.

## Known limitations of AROS

- An IPv6 socket without `IPV6_V6ONLY` receives IPv4 traffic as
  IPv4-mapped addresses, but `sendto()` to such an address fails with
  `EADDRNOTAVAIL`. liblinphone therefore has to run with IPv6 disabled
  (`use_ipv6=0`).
- The AROS `e1000.device` network driver allocates and frees memory in
  interrupt context. With network traffic and allocations in tasks at the
  same time (copying test programs to `RAM:` over the network does it), the
  system heap gets corrupted and AROS fails after a while. Restart AROS
  between longer test series on machines with an Intel PRO/1000 adapter,
  including QEMU's `e1000` model.
- At program exit, the pthread library waits for every thread to end. A
  thread that never ends keeps the program alive without a window until
  AROS restarts; on Linux, `exit()` would kill it. liblinphone left such a
  thread behind after calls whose video never started, which
  `patches/linphone-sdk/0008-liblinphone-ticker-of-prepared-stream.patch`
  fixes.
- `usbaudio.class` makes AHI modes only for USB audio devices that play.
  A device that only records, such as the microphone of a web camera, gets
  no mode, so AHI cannot record from it.
- The initial task of a program has the pthread id 0, which belle-sip and
  liblinphone take to mean "no thread": belle-sip then never frees its
  pools of unowned objects, and memory grows with SIP traffic. Run the
  linphone core in a thread started with `pthread_create()`, which gets an
  id of 1 or more, with a stack of about 1 MiB; `aos-register` and
  `aos-phone` do so.

