#!/usr/bin/env bash
# Builds the cross toolchain of the AmigaOS 4 build without root: GCC 11.5
# and binutils 2.40 with the AmigaOS patches of adtools, the C libraries
# newlib (from the SDK), clib2 and clib4, and the AmigaOS 4.1 SDK 54.25 with
# its pthreads and MUI 5 packages.
#
# usage: scripts/build-amigaos4-toolchain.sh <work dir>
#
# The compiler ends up in <work dir>/cross/bin (ppc-amigaos-gcc, -g++, ...)
# and the SDK in <work dir>/cross/ppc-amigaos/SDK; <work dir>/cross is the
# toolchain directory of the AmigaOS 4 build. GCC records the path of the
# SDK, so the tree cannot be moved after the build.
#
# adtools comes from GitHub at a pinned commit. As its gild tool does, the
# script clones the GCC and binutils tags that the adtools series files name
# and applies the adtools patches with git am; GMP, MPFR, MPC and ISL are
# built inside the GCC tree (contrib/download_prerequisites), GMP and MPFR
# also inside the binutils tree. The adtools makefile then builds binutils,
# GCC and clib2 and clib4 at the commits it pins; the script changes one line
# of it, so that GCC installs as one job. The makefile unpacks LhA archives
# with "lha xf", which the script hands to 7-Zip, since some lha ports skip
# files. The host needs a C/C++ compiler, make, git, curl, wget, m4, flex,
# bison, texinfo and 7z. The SDK archive comes from
# hyperion-entertainment.com and is checked against its SHA-256;
# AMIGAOS4_SDK_DISTFILE names a local copy to use instead. JOBS sets the
# number of parallel jobs (default: all processors).
#
# The installed toolchain records the pins: a run with the same ones does
# nothing, other pins need a new work directory. The build directories are
# removed after a successful build; the sources stay for a rerun after a
# failure, which resumes where the adtools makefile stopped. A full build
# with the downloads takes about 10 minutes with 16 jobs and needs up to
# 6.7 GB; afterwards cross/ holds 1.6 GB, the sources 2 GB and the SDK
# archive 330 MB.
#
# The SDK is copyright Hyperion Entertainment, all rights reserved: keep the
# toolchain, which holds it, to yourself.
set -euo pipefail

ADTOOLS_COMMIT=4551c9fb986f05decb37312641c96a9f0d240f4b
GCC_BRANCH=11
BINUTILS_BRANCH=2.40
SDK_VERSION=54.25
SDK_SHA256=0e9093f9797886570d16a30fdbc62ed6860be13e40d32076cccec6fc38730589
SDK_URL='https://www.hyperion-entertainment.com/index.php/downloads?view=download&format=raw&file=137'

if [[ $# -ne 1 ]]; then
    echo "usage: $0 <work dir>" >&2
    exit 2
fi
mkdir -p "$1"
work=$(cd "$1" && pwd)
prefix=$work/cross
adtools=$work/adtools
jobs=${JOBS:-$(nproc)}
stamp=$prefix/.toolchain-stamp
export LC_ALL=C

want="adtools $ADTOOLS_COMMIT"$'\n'"gcc $GCC_BRANCH"$'\n'"binutils $BINUTILS_BRANCH"
want+=$'\n'"sdk $SDK_SHA256"
if [[ -x "$prefix/bin/ppc-amigaos-gcc" && "$(cat "$stamp" 2>/dev/null)" == "$want" ]]; then
    echo "$prefix: $("$prefix/bin/ppc-amigaos-gcc" --version | head -1)"
    exit 0
fi

for tool in gcc g++ make git curl wget m4 flex bison makeinfo 7z; do
    command -v "$tool" >/dev/null || { echo "error: $tool not found" >&2; exit 1; }
done

if [[ ! -d "$adtools" ]]; then
    echo "== adtools $ADTOOLS_COMMIT"
    curl -fsSL -o "$work/adtools.tar.gz" \
        "https://github.com/AmigaLabs/adtools/archive/$ADTOOLS_COMMIT.tar.gz"
    tar -xzf "$work/adtools.tar.gz" -C "$work"
    mv "$work/adtools-$ADTOOLS_COMMIT" "$adtools"
    rm "$work/adtools.tar.gz"
    echo "$ADTOOLS_COMMIT" > "$adtools/.commit"
fi
if [[ "$(cat "$adtools/.commit" 2>/dev/null)" != "$ADTOOLS_COMMIT" ]]; then
    echo "error: $adtools is not at $ADTOOLS_COMMIT; use a new work directory" >&2
    exit 1
fi

# What "gild checkout <component> <branch>" does, stopping on errors: a
# shallow clone of the tag from the series file, a branch named after the
# series entry (the adtools makefile reads the binutils version from it),
# and the patches applied in order.
checkout() {
    local comp=$1 branch=$2 dir=$adtools/$1 tag
    [[ -f "$dir/.repo-done" ]] && return
    tag=$(awk -F'\t' -v b="$branch" '$1 == b { print $2 }' "$dir/series")
    [[ -n "$tag" ]] || { echo "error: no $comp $branch in $dir/series" >&2; exit 1; }
    echo "== $comp $tag with the adtools patches"
    rm -rf "$dir/repo"
    git clone -q --depth=1 -b "$tag" "$(head -1 "$dir/repo.url")" "$dir/repo"
    git -C "$dir/repo" checkout -q -B "$branch"
    git -C "$dir/repo" -c user.name=adtools -c user.email=adtools@invalid \
        am -q --3way --committer-date-is-author-date "$dir/$branch"/patches/*.patch
    touch "$dir/.repo-done"
}
checkout binutils "$BINUTILS_BRANCH"
checkout gcc "$GCC_BRANCH"
if [[ ! -f "$adtools/gcc/.prerequisites-done" ]]; then
    echo "== GMP, MPFR, MPC and ISL in the GCC tree"
    (cd "$adtools/gcc/repo" && ./contrib/download_prerequisites)
    touch "$adtools/gcc/.prerequisites-done"
fi
# binutils from git has the gdb directory, so its configure asks for GMP and
# MPFR even with gdb disabled: it gets the copies of the GCC tree.
for lib in gmp mpfr; do
    ln -sfn "$(readlink -f "$adtools/gcc/repo/$lib")" "$adtools/binutils/repo/$lib"
done

sdk=$work/distfiles/SDK_$SDK_VERSION.lha
if [[ ! -f "$sdk" ]]; then
    mkdir -p "$work/distfiles"
    if [[ -n "${AMIGAOS4_SDK_DISTFILE:-}" ]]; then
        cp "$AMIGAOS4_SDK_DISTFILE" "$sdk.part"
    else
        echo "== AmigaOS 4.1 SDK $SDK_VERSION"
        curl -fsSL --retry 3 -o "$sdk.part" "$SDK_URL"
    fi
    mv "$sdk.part" "$sdk"
fi
if ! echo "$SDK_SHA256  $sdk" | sha256sum -c --quiet -; then
    echo "error: $sdk is not SDK $SDK_VERSION; remove it and run again" >&2
    exit 1
fi

# The adtools makefile unpacks with "lha xf <archive>" only.
mkdir -p "$work/bin"
cat > "$work/bin/lha" <<'EOF'
#!/bin/sh
# Written by aos-linphone/scripts/build-amigaos4-toolchain.sh: "lha xf" by 7-Zip.
if [ "$1" != xf ] || [ $# -ne 2 ]; then
    echo "lha: only \"lha xf <archive>\" is supported here" >&2
    exit 1
fi
exec 7z x -y -bd -bso0 -bsp0 "$2"
EOF
chmod +x "$work/bin/lha"

# The adtools makefile installs GCC with the jobs of the whole build, and
# then the newlib, clib2 and clib4 builds of libssp install the same headers
# at once and collide on them ("File exists"). The install runs as one job.
nb=$adtools/native-build
install_cmd='$(MAKE) -C $(ROOT_DIR)/gcc-cross-build-$(GCC_VERSION) install'
if ! grep -qF -- "${install_cmd/-C/-j1 -C}" "$nb/makefile"; then
    [[ $(grep -cxF -- $'\t'"$install_cmd" "$nb/makefile") -eq 1 ]] ||
        { echo "error: no GCC install line in $nb/makefile" >&2; exit 1; }
    sed -i "s|^\t\$(MAKE) -C \$(ROOT_DIR)/gcc-cross-build-\$(GCC_VERSION) install\$|\t\$(MAKE) -j1 -C \$(ROOT_DIR)/gcc-cross-build-\$(GCC_VERSION) install|" "$nb/makefile"
    grep -qF -- "${install_cmd/-C/-j1 -C}" "$nb/makefile"
fi

echo "== binutils, GCC, clib2 and clib4 into $prefix"
PATH=$work/bin:$PATH CCACHE_DISABLE=1 \
    make -C "$nb" -j"$jobs" gcc-cross \
        CROSS_PREFIX="$prefix" SDK_VERSION="$SDK_VERSION" SDK_LOC="$work/distfiles"

# The SDK packages the adtools makefile leaves out: pthreads for newlib and
# clib2 (its headers go next to those C libraries, so that they do not hide
# the pthreads of clib4) and the MUI 5 headers.
echo "== pthreads and MUI 5 from the SDK"
sdkdir=$prefix/ppc-amigaos/SDK
tmp=$(mktemp -d "$work/.sdk-extra.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
(cd "$tmp" && 7z x -y -bd -bso0 -bsp0 "$sdk" 'SDK_Install/pthreads-*.lha' 'SDK_Install/MUI-*.lha')
(cd "$tmp" && for a in SDK_Install/*.lha; do 7z x -y -bd -bso0 -bsp0 "$a"; done)
for crt in newlib clib2; do
    mkdir -p "$sdkdir/local/$crt/include" "$sdkdir/local/$crt/lib"
    cp "$tmp"/Local/common/include/{pthread,sched}.h "$sdkdir/local/$crt/include/"
    cp "$tmp/Local/$crt/lib/libpthread.a" "$sdkdir/local/$crt/lib/"
done
mkdir -p "$sdkdir/local/common/include"
cp -R "$tmp"/MUI/C/include/* "$sdkdir/local/common/include/"

printf '#include <stdio.h>\nint main(void) { puts("ok"); return 0; }\n' > "$tmp/t.c"
"$prefix/bin/ppc-amigaos-gcc" -o "$tmp/t" "$tmp/t.c"
"$prefix/bin/ppc-amigaos-gcc" -mcrt=clib4 -o "$tmp/t4" "$tmp/t.c"

printf '%s\n' "$want" > "$stamp"
# Only the build directories: the adtools makefile keeps its own stamps
# (binutils-cross-build-done-* among them) next to them.
rm -rf "$nb/binutils-cross-build-$BINUTILS_BRANCH" \
    "$nb/gcc-cross-build-$(cat "$adtools/gcc/repo/gcc/BASE-VER")" \
    "$nb/downloads/SDK_Install" "$nb"/downloads/*.lha
echo "$prefix: $("$prefix/bin/ppc-amigaos-gcc" --version | head -1)"
