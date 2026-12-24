# linphone SDK for AROS, MorphOS and AmigaOS 4

The linphone stack (bctoolbox, belr, belle-sip, ortp, mediastreamer2 and
liblinphone) comes from the upstream `linphone-sdk` monorepo, pinned as the
submodule `third_party/linphone-sdk`. It is built for AROS x86_64, MorphOS
or AmigaOS 4 as static libraries and installed, together with everything it
needs, into one prefix that programs then link against.

## Building

```sh
scripts/build-sdk.sh /path/to/toolchain /path/to/prefix
```

The script needs a cross toolchain: for AROS the directory that holds
`x86_64-aros-gcc`, for MorphOS the one that holds `bin/ppc-morphos-gcc`
(`<work dir>/pkg/gg` of `scripts/build-morphos-toolchain.sh`), for AmigaOS 4
the one that holds `bin/ppc-amigaos-gcc` (`<work dir>/cross` of
`scripts/build-amigaos4-toolchain.sh`); the system follows from it. It also needs CMake 3.22 or later, Ninja, git, bash,
make and yasm: the SDK configuration asks for yasm whenever VP8 is on,
although only the AROS build of libvpx assembles with it. For AROS,
libjpeg-turbo also needs nasm. It runs four steps, each in its own build directory under
the repository root (or under the directory given as a third argument):

1. `build-compat`: the compatibility layer, installed into the prefix
   (`libaosnet`, `libaoscompat`, `libdl` and `aos_compat.h`).
2. `build-deps`: the third-party libraries from `deps/`.
3. `patches/apply.sh`: the few source changes the SDK needs, see
   [patches/README.md](../patches/README.md).
4. `build-sdk`: the SDK itself, configured with `sdk/aros-sdk.cmake`,
   `sdk/morphos-sdk.cmake` or `sdk/amigaos4-sdk.cmake`.

The script checks out only the submodules the build uses. The SDK takes its
version from `git describe`, so the submodule needs the upstream tags;
without them, set `LINPHONESDK_VERSION` (for example `5.5.41`). Running the
script again rebuilds only what changed. `JOBS` sets the number of parallel
jobs (default 8).

CMake keeps the entries of an existing cache over those of an initial cache,
so the script remembers in `build-sdk/aos-sdk-settings.txt` what it
configured `build-sdk` with: a checksum of the initial cache files, the
prefix and the toolchain directory. When any of them differs, it configures
`build-sdk` afresh, as `cmake --fresh` does. The compiled objects stay, and
the build compiles again only what the new settings change; a new prefix
changes the compiler flags and so rebuilds the whole SDK.

## Configuration

`sdk/aros-sdk.cmake`, `sdk/morphos-sdk.cmake` and `sdk/amigaos4-sdk.cmake`
are the initial caches of the SDK build; all take the settings of `sdk/sdk-common.cmake`. It gives every
compiled unit the forced header `aos_compat.h` and every link, including
CMake's configuration checks, `-laosnet -laoscompat -lpthread`. The build
is a small one: SIP, plain chat, audio with G.711, G.722, L16, Speex and
Opus, video with VP8, and SRTP media encryption. It has no ZRTP, no
database, and no tools or tests. mediastreamer2 has no AROS sound or video
backend; its sound card, camera and display APIs stay in, so AROS devices
can be registered at run time (see `devices/`). Of the cameras of
mediastreamer2, the build has the test ones: Mire, a moving picture, and
StaticImage, a still one. OpenGL, X11, AV1, ffmpeg and QR codes are off;
mediastreamer2 would otherwise find the OpenGL of the AROS SDK and then
require GLEW.

`sdk/sdk-common.cmake` also sets `USE_GETADDRINFO_FALLBACK`, so belle-sip
asks `getaddrinfo()` for addresses next to its own DNS queries. With patches
0012 and 0018 it asks `getaddrinfo()` alone when no DNS server is known (the
MorphOS network stack does not report the servers it got from DHCP, and a
zeroconf network has none) and for every `name.local`. SRV records of such
names stay unresolved, and a SIP domain goes to its A record. A name without
a domain that `getaddrinfo()` does not know gets a second try as
`name.local`.

The libraries the SDK would build from its own submodules come from
`deps/` instead: jsoncpp, speex/speexdsp, libxml2, mbedtls 3.6.8, libsrtp,
which uses mbedtls for its cryptography, opus, libvpx, libyuv and
libjpeg-turbo. libvpx builds with its own configure script for the x86_64
Linux target with the AROS tools, which gives ELF objects AROS loads.
libyuv builds without the AROS SDK's libjpeg, so that programs need not
link it. libjpeg-turbo installs `turbojpeg.h` into `include/turbojpeg`,
where the `FindTurboJpeg` module of mediastreamer2 does not look; the
initial cache gives that directory, and without it the build silently
leaves out JPEG, which the StaticImage camera and video snapshots need. The AROS SDK's mbedtls
is a minimal TLS client without thread support that lacks about a third of
the functions bctoolbox uses. The port in `deps/` adds
`deps/mbedtls/aros_user_config.h`, which takes entropy, time and timers
from `libaoscompat`. zlib comes from the AROS SDK.

AROS relocates programs when it loads them and has no shared libraries. Its
loader refuses GOT relocations, which position-independent code needs, with
"file is not executable". `cmake/Platform/AROS-GNU-C.cmake` and
`AROS-GNU-CXX.cmake` therefore clear CMake's PIC flags, which several SDK
libraries ask for. libvpx turns PIC on by itself for its x86_64 target and
libyuv adds `-fPIC` to its flags; `deps/CMakeLists.txt` switches both off.

## MorphOS

`sdk/morphos-sdk.cmake` adds to the common settings:

- the link options `-Wl,--wrap=close,--wrap=read,--wrap=write,--wrap=fcntl,-u,__wrap_close`
  next to `-laosnet`, so that these libnix functions reach the socket
  numbers of the compatibility layer (see
  [ARCHITECTURE.md](../ARCHITECTURE.md#morphos));
- no zlib, which the SDK uses only when found and MorphOS has only as a
  shared library, and libm linked as `-lm`.

libvpx builds for the generic target (big-endian, no SIMD) and
libjpeg-turbo without SIMD. Programs link with libnix and libpthread
(`-mclib=libnix -pthread`, from the toolchain file); MUI and the other
system libraries are called inline and opened by libauto.

## AmigaOS 4

The SDK and the programs build, but have not run on AmigaOS 4 yet.
`sdk/amigaos4-sdk.cmake` adds the same as for MorphOS, with `ioctl()` as one
more wrapped function and `-u,__dso_handle` for the C++ runtime. libvpx and
libjpeg-turbo build without SIMD. Programs link with newlib and the pthreads
of the AmigaOS SDK (`-mcrt=newlib -athread=native -pthread`, from the
toolchain file); those that call system libraries also need `-lauto`.

## Linking a program

A CMake project configured with the same toolchain file and initial cache
finds the installed packages:

```sh
cmake -S <project> -B <build> -G Ninja -DAOS_PREFIX=<prefix> \
      -C sdk/aros-sdk.cmake \
      -DCMAKE_TOOLCHAIN_FILE=<repo>/cmake/aros-x86_64.cmake \
      -DAROS_TOOLCHAIN_DIR=<toolchain>
```

For MorphOS: `-C sdk/morphos-sdk.cmake`,
`-DCMAKE_TOOLCHAIN_FILE=<repo>/cmake/morphos-ppc.cmake` and
`-DMORPHOS_TOOLCHAIN_DIR=<toolchain>`. For AmigaOS 4:
`-C sdk/amigaos4-sdk.cmake`,
`-DCMAKE_TOOLCHAIN_FILE=<repo>/cmake/amigaos4-ppc.cmake` and
`-DAMIGAOS4_TOOLCHAIN_DIR=<toolchain>`.

A program's build directory keeps its cache in the same way: after a change
to `sdk/aros-sdk.cmake`, configure it again with `cmake --fresh` (CMake 3.24
or later) or after removing its `CMakeCache.txt`.

Each SDK package config loads its targets before it looks for its own
dependencies, so the program has to find the packages in dependency order,
as [apps/aos-register/CMakeLists.txt](../apps/aos-register/CMakeLists.txt)
does: Iconv, ZLIB (AROS only), LibXml2 and jsoncpp first, then BCToolbox, Belr,
BelleSIP, Ortp, Mediastreamer2 and LibLinphone. Link with the C++ driver.

At run time the SIP, SDP and address parsers load their grammars from
`belr/grammars/*.belr` under the factory's resource directory. Ship the files
from `<prefix>/share/belr/grammars` with the program and point
`linphone_factory_set_top_resources_dir()` at their parent, for example
`PROGDIR:share`. Without them the first address parsed stops the program.
The StaticImage camera reads `images/nowebcamCIF.jpg` under the same
directory, installed into `<prefix>/share/images`; without it, it sends a
black picture.

A change in the compatibility layer's sources leaves the SDK archives
alone: the SDK build compiles nothing again, and programs only need a new
link. A change in its headers, `aos_compat.h` above all, recompiles the
whole SDK.
