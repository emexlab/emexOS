#!/bin/sh

set -eu

# raise file descriptor limit just in case
for n in 65536 10240 4096; do
    if ulimit -n "$n" 2>/dev/null; then
        break
    fi
done

# getting mode
fetch=1
[ "${1:-}" = "--no-fetch" ] && fetch=0
FETCH=
[ $fetch = 0 ] && FETCH=--no-fetch

# getting versions
HERE=$(cd "$(dirname "$0")" && pwd)
HOST_DIR=$HERE/host
. "$HERE/VERSIONS"

# toolchain related stuff
EMEX64_ISA_LEVEL=${EMEX64_ISA_LEVEL:-22}
EMEX64_LLVM=$(cd "${EMEX64_LLVM:-$HERE/../EmexToolchain/llvm/install/bin}" && pwd)
GCC_PREFIX=${GCC_PREFIX:-$HERE/../EmexToolchain/gcc/install}
if [ -z "${JOBS:-}" ]; then
    JOBS=$(getconf _NPROCESSORS_ONLN 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)
fi

# host tools
HOSTCC=${HOSTCC:-cc}
CMAKE=${CMAKE:-cmake}
MESON=${MESON:-meson}
NINJA=${NINJA:-ninja}
KEYMAP=${KEYMAP:-us}
KERNEL_ARGS=${KERNEL_ARGS:-}

# build location
SRC=${SRC:-$HERE/src}
BUILD=${BUILD:-$HERE/build-gnu}

# dependency checks (the boring part...)
if [ "$(uname -s)" = Darwin ]; then
    BREW=$(brew --prefix 2>/dev/null || echo /opt/homebrew)
    for p in make gnu-sed findutils coreutils grep gawk bison flex ncurses e2fsprogs; do
        d=$BREW/opt/$p/libexec/gnubin
        case $p in
        ncurses|bison|flex) d=$BREW/opt/$p/bin ;;
        gawk) d=$BREW/opt/$p/bin ;;
        e2fsprogs) d=$BREW/opt/$p/sbin ;;
        esac
        if [ ! -d "$d" ]; then
            echo "on macOS build.sh needs these from Homebrew:" >&2
            echo "    brew install make gnu-sed findutils coreutils grep gawk bison flex ncurses e2fsprogs meson ninja gperf pkgconf cmake" >&2
            exit 1
        fi
        PATH=$d:$PATH
    done
    export PATH
fi

if [ "$(uname -s)" = Darwin ]; then
    for p in m4 gettext automake autoconf; do
        [ -d "$BREW/opt/$p/bin" ] && PATH=$BREW/opt/$p/bin:$PATH
    done
    [ -d "$BREW/opt/libtool/libexec/gnubin" ] && PATH=$BREW/opt/libtool/libexec/gnubin:$PATH
    export PATH
fi

PATH=$PATH:/sbin:/usr/sbin
for t in autoreconf libtoolize autopoint perl; do
    command -v "$t" >/dev/null 2>&1 ||
        { echo "build.sh needs $t (on macOS: brew install autoconf automake libtool gettext)" >&2; exit 1; }
done
for t in mke2fs debugfs pkg-config gawk bison gperf "$MESON" "$NINJA"; do
    command -v "$t" >/dev/null 2>&1 || { echo "build.sh needs $t" >&2; exit 1; }
done

TARGET=emex64e-linux-gnu    # has pac
HOST=$TARGET

GCC_SUM=$(find "$HERE/../EmexToolchain/gcc/overlay" "$HERE/../EmexToolchain/gcc/patches" "$HERE/../EmexToolchain/gcc/build.sh" -type f | LC_ALL=C sort | while read -r f; do cat "$f"; done | cksum | cut -d' ' -f1)

PYTHON=
for p in "${PYTHON3:-}" $(which -a python3 2>/dev/null) /usr/bin/python3 \
         /opt/homebrew/bin/python3 /usr/local/bin/python3; do
    [ -n "$p" ] && [ -x "$p" ] || continue
    if "$p" -c 'import jinja2' 2>/dev/null; then PYTHON=$p; break; fi
done
[ -n "$PYTHON" ] || { echo "build.sh needs a python3 with jinja2 (pip3 install jinja2) for systemd." >&2; exit 1; }

gnu_make4() {
    command -v "$1" >/dev/null 2>&1 && "$1" --version 2>/dev/null | head -1 | grep -Eq 'GNU Make ([4-9]|[1-9][0-9])\.'
}

if [ -z "${MAKE:-}" ] || ! gnu_make4 "$MAKE"; then
    MAKE=
    for m in gmake make; do
        if gnu_make4 $m; then MAKE=$m; break; fi
    done
fi
[ -n "$MAKE" ] || { echo "build.sh needs GNU Make 4.0 or newer (on macOS: brew install make)" >&2; exit 1; }

# the actual building process

detach_glibc_volume() {
    mount | grep -q " on $BUILD/glibc-volume " || return 0
    hdiutil detach -quiet "$BUILD/glibc-volume" 2>/dev/null || hdiutil detach -quiet -force "$BUILD/glibc-volume"
}

if [ -d "$BUILD" ] && [ "$(cat "$BUILD/.target" 2>/dev/null)" != "$TARGET $GCC_SUM" ]; then
    echo "== building for $TARGET with GCC $GCC_SUM: starting over in $BUILD"
    detach_glibc_volume
    rm -rf "$BUILD"
fi

mkdir -p "$BUILD"
echo "$TARGET $GCC_SUM" > "$BUILD/.target"

mkdir -p "$BUILD/host-bin"
ln -sf "$(command -v "$MAKE")" "$BUILD/host-bin/make"
ln -sf "$(command -v "$MAKE")" "$BUILD/host-bin/gnumake"
ln -sf "$PYTHON" "$BUILD/host-bin/python3"

for c in ncursesw6-config ncurses6-config ncursesw5-config ncurses5-config; do
    printf '#!/bin/sh\n# not the build machine'"'"'s ncurses (build.sh)\nexit 1\n' > "$BUILD/host-bin/$c"
    chmod 755 "$BUILD/host-bin/$c"
done

# okay okay one more
PATH=$BUILD/host-bin:$PATH
export PATH

SYSROOT=$BUILD/sysroot
mkdir -p "$SRC" "$BUILD" "$SYSROOT/usr/bin" "$SYSROOT/usr/sbin" "$SYSROOT/usr/lib"
for d in bin sbin lib; do
    [ -e "$SYSROOT/$d" ] || ln -s "usr/$d" "$SYSROOT/$d"
done

# the apt type shit
MANIFESTS=$BUILD/manifests
mkdir -p "$MANIFESTS"
touch "$MANIFESTS/owners"
if grep -q -v "	.*	" "$MANIFESTS/owners" || [ "$(cat "$MANIFESTS/.format" 2>/dev/null)" != 2 ]; then
    : > "$MANIFESTS/owners"
    echo 2 > "$MANIFESTS/.format"
fi
rm -f "$MANIFESTS/.current"

once() {
    [ ! -f "$BUILD/$1/.emex64-installed" ] || ! grep -q "	$1	" "$MANIFESTS/owners"
}
installed() {
    : > "$BUILD/$1/.emex64-installed"
}

pkg_close() {
    [ -f "$MANIFESTS/.current" ] || return 0
    IFS='	' read -r pkg_name pkg_version pkg_root < "$MANIFESTS/.current"
    rm -f "$MANIFESTS/.current"
    [ -d "$pkg_root" ] || return 0
    "$PYTHON" "$HERE/host/pkgclose.py" "$MANIFESTS" "$pkg_root" "$pkg_name" "$pkg_version"
}

stage() {
    STAGE=$BUILD/.pkgroot/$1
    rm -rf "$STAGE"
    mkdir -p "$STAGE"
}
unstage() {
    "$PYTHON" "$HERE/host/pkgstage.py" "$STAGE" "$SYSROOT" "$MANIFESTS/lists/$1"
    rm -rf "$STAGE"
}

owns() {
    mkdir -p "$MANIFESTS/lists"
    grep -q -x -F "$2" "$MANIFESTS/lists/$1" 2>/dev/null || echo "$2" >> "$MANIFESTS/lists/$1"
}

pkg_local() {
    pkg_local_var=$(printf '%s' "$1" | tr 'a-z' 'A-Z' | tr -c 'A-Z0-9' '_')
    case $pkg_local_var in
    [0-9]*) pkg_local_var=PKG_$pkg_local_var ;;
    esac
    eval "printf '%s' \"\${${pkg_local_var}_LOCALVERSION:-}\""
}
pkg() {
    pkg_close
    printf '%s\t%s\t%s\n' "$1" "${2:-0}$(pkg_local "$1")" "${3:-$SYSROOT}" > "$MANIFESTS/.current"
    : > "$MANIFESTS/.mark"
    sleep 0.05
}

# to clone and fetch sources
clone() {
    dir=$1 tag=$2
    shift 2
    [ -d "$dir/.git" ] && return 0
    [ $fetch = 1 ] || { echo "no checkout at $dir" >&2; exit 1; }
    for url; do
        echo "== fetching $tag from $url"
        git clone --depth 1 --branch "$tag" "$url" "$dir" && return 0
        rm -rf "$dir"
    done
    echo "could not fetch $tag" >&2
    exit 1
}

tarball() {
    dir=$1
    shift
    [ -d "$dir" ] && return 0
    [ $fetch = 1 ] || { echo "no sources at $dir" >&2; exit 1; }
    for url; do
        echo "== fetching $url"
        if curl -fSL --progress-bar --connect-timeout 30 --speed-limit 1024 --speed-time 60 \
                --retry 2 --max-time 900 -o "$dir.tar" "$url"; then
            mkdir -p "$dir"
            if tar xf "$dir.tar" -C "$dir" --strip-components=1; then
                rm -f "$dir.tar"
                return 0
            fi
            rm -rf "$dir"
        fi
    done
    rm -f "$dir.tar"
    echo "could not fetch $(basename "$dir")" >&2
    exit 1
}

# if mom says no, ask dad x3
gnu() {
    u=${3:-$1}
    tarball "$SRC/$1" \
        "https://ftpmirror.gnu.org/gnu/$1/$1-$2.tar.xz" \
        "https://ftp.gnu.org/gnu/$1/$1-$2.tar.xz" \
        "https://ftpmirror.gnu.org/gnu/$1/$1-$2.tar.gz" \
        "https://ftp.gnu.org/gnu/$1/$1-$2.tar.gz" \
        "http://archive.ubuntu.com/ubuntu/pool/main/$(echo "$u" | cut -c1)/$u/${u}_$2.orig.tar.xz"
}

# now let's ask them
clone "$SRC/linux" "$LINUX_VERSION" \
    https://git.kernel.org/pub/scm/linux/kernel/git/stable/linux.git \
    https://github.com/gregkh/linux.git
clone "$SRC/glibc" "glibc-$GLIBC_VERSION" \
    https://sourceware.org/git/glibc.git \
    https://github.com/bminor/glibc.git
clone "$SRC/systemd" "v$SYSTEMD_VERSION" \
    https://github.com/systemd/systemd.git
tarball "$SRC/ncurses" \
    "https://ftpmirror.gnu.org/gnu/ncurses/ncurses-$NCURSES_VERSION.tar.gz" \
    "https://ftp.gnu.org/gnu/ncurses/ncurses-$NCURSES_VERSION.tar.gz" \
    "https://invisible-island.net/archives/ncurses/ncurses-$NCURSES_VERSION.tar.gz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/n/ncurses/ncurses_$NCURSES_VERSION+20250216.orig.tar.gz"
# (the Debian name of a libedit version is the other way around: 3.1-DATE)
tarball "$SRC/libedit" \
    "https://thrysoee.dk/editline/libedit-$LIBEDIT_VERSION.tar.gz" \
    "https://www.thrysoee.dk/editline/libedit-$LIBEDIT_VERSION.tar.gz" \
    "https://deb.debian.org/debian/pool/main/libe/libedit/libedit_${LIBEDIT_VERSION#*-}-${LIBEDIT_VERSION%-*}.orig.tar.gz"
tarball "$SRC/dialog" \
    "https://invisible-island.net/archives/dialog/dialog-$DIALOG_VERSION.tgz" \
    "https://invisible-mirror.net/archives/dialog/dialog-$DIALOG_VERSION.tgz" \
    "https://deb.debian.org/debian/pool/main/d/dialog/dialog_$DIALOG_VERSION.orig.tar.gz"
tarball "$SRC/bash" \
    "https://ftpmirror.gnu.org/gnu/bash/bash-$GNU_BASH_VERSION.tar.gz" \
    "https://ftp.gnu.org/gnu/bash/bash-$GNU_BASH_VERSION.tar.gz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/b/bash/bash_$GNU_BASH_VERSION.orig.tar.xz"
gnu coreutils "$COREUTILS_VERSION"
gnu findutils "$FINDUTILS_VERSION"
gnu grep "$GREP_VERSION"
gnu sed "$SED_VERSION"
gnu diffutils "$DIFFUTILS_VERSION"
gnu gzip "$GZIP_VERSION"
tarball "$SRC/tar" \
    "https://ftpmirror.gnu.org/gnu/tar/tar-$TAR_VERSION.tar.xz" \
    "https://ftp.gnu.org/gnu/tar/tar-$TAR_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/t/tar/tar_$TAR_VERSION+dfsg.orig.tar.xz"
tarball "$SRC/less" \
    "https://www.greenwoodsoftware.com/less/less-$LESS_VERSION.tar.gz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/l/less/less_$LESS_VERSION.orig.tar.gz"
tarball "$SRC/nano" \
    "https://www.nano-editor.org/dist/v${NANO_VERSION%%.*}/nano-$NANO_VERSION.tar.xz" \
    "https://ftpmirror.gnu.org/gnu/nano/nano-$NANO_VERSION.tar.xz" \
    "https://ftp.gnu.org/gnu/nano/nano-$NANO_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/n/nano/nano_$NANO_VERSION.orig.tar.xz"
tarball "$SRC/util-linux" \
    "https://mirrors.edge.kernel.org/pub/linux/utils/util-linux/v${UTIL_LINUX_VERSION%.*}/util-linux-$UTIL_LINUX_VERSION.tar.xz" \
    "https://www.kernel.org/pub/linux/utils/util-linux/v${UTIL_LINUX_VERSION%.*}/util-linux-$UTIL_LINUX_VERSION.tar.xz"
tarball "$SRC/e2fsprogs" \
    "https://mirrors.edge.kernel.org/pub/linux/kernel/people/tytso/e2fsprogs/v$E2FSPROGS_VERSION/e2fsprogs-$E2FSPROGS_VERSION.tar.xz" \
    "https://downloads.sourceforge.net/project/e2fsprogs/e2fsprogs/v$E2FSPROGS_VERSION/e2fsprogs-$E2FSPROGS_VERSION.tar.gz" \
    "http://deb.debian.org/debian/pool/main/e/e2fsprogs/e2fsprogs_$E2FSPROGS_VERSION.orig.tar.gz"
tarball "$SRC/libcap" \
    "https://mirrors.edge.kernel.org/pub/linux/libs/security/linux-privs/libcap2/libcap-$LIBCAP_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/libc/libcap2/libcap2_$LIBCAP_VERSION.orig.tar.xz"
tarball "$SRC/libxcrypt" \
    "https://github.com/besser82/libxcrypt/releases/download/v$LIBXCRYPT_VERSION/libxcrypt-$LIBXCRYPT_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/libx/libxcrypt/libxcrypt_$LIBXCRYPT_VERSION.orig.tar.xz"
tarball "$SRC/expat" \
    "https://github.com/libexpat/libexpat/releases/download/R_$(echo "$EXPAT_VERSION" | tr . _)/expat-$EXPAT_VERSION.tar.xz" \
    "https://downloads.sourceforge.net/project/expat/expat/$EXPAT_VERSION/expat-$EXPAT_VERSION.tar.xz"
tarball "$SRC/dbus" \
    "https://dbus.freedesktop.org/releases/dbus/dbus-$DBUS_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/d/dbus/dbus_$DBUS_VERSION.orig.tar.xz"
tarball "$SRC/shadow" \
    "https://github.com/shadow-maint/shadow/releases/download/$SHADOW_VERSION/shadow-$SHADOW_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/s/shadow/shadow_$SHADOW_VERSION.orig.tar.xz"
tarball "$SRC/procps" \
    "https://downloads.sourceforge.net/project/procps-ng/Production/procps-ng-$PROCPS_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/p/procps/procps_$PROCPS_VERSION.orig.tar.xz"
tarball "$SRC/iproute2" \
    "https://mirrors.edge.kernel.org/pub/linux/utils/net/iproute2/iproute2-$IPROUTE2_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/i/iproute2/iproute2_$IPROUTE2_VERSION.orig.tar.xz"
tarball "$SRC/kbd" \
    "https://mirrors.edge.kernel.org/pub/linux/utils/kbd/kbd-$KBD_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/k/kbd/kbd_$KBD_VERSION.orig.tar.gz"
tarball "$SRC/sudo" \
    "https://www.sudo.ws/dist/sudo-$SUDO_VERSION.tar.gz" \
    "https://github.com/sudo-project/sudo/releases/download/v$SUDO_VERSION/sudo-$SUDO_VERSION.tar.gz"
tarball "$SRC/zlib" \
    "https://github.com/madler/zlib/releases/download/v$ZLIB_VERSION/zlib-$ZLIB_VERSION.tar.gz" \
    "https://zlib.net/zlib-$ZLIB_VERSION.tar.gz"
tarball "$SRC/openssl" \
    "https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL_VERSION/openssl-$OPENSSL_VERSION.tar.gz" \
    "https://www.openssl.org/source/openssl-$OPENSSL_VERSION.tar.gz"
tarball "$SRC/openssh" \
    "https://cdn.openbsd.org/pub/OpenBSD/OpenSSH/portable/openssh-$OPENSSH_VERSION.tar.gz" \
    "https://ftp.openbsd.org/pub/OpenBSD/OpenSSH/portable/openssh-$OPENSSH_VERSION.tar.gz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/o/openssh/openssh_$OPENSSH_VERSION.orig.tar.gz"
tarball "$SRC/curl" \
    "https://github.com/curl/curl/releases/download/curl-$(echo "$CURL_VERSION" | tr . _)/curl-$CURL_VERSION.tar.xz" \
    "https://curl.se/download/curl-$CURL_VERSION.tar.xz"
tarball "$SRC/wget" \
    "https://ftpmirror.gnu.org/gnu/wget/wget-$WGET_VERSION.tar.gz" \
    "https://ftp.gnu.org/gnu/wget/wget-$WGET_VERSION.tar.gz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/w/wget/wget_$WGET_VERSION.orig.tar.gz"
tarball "$SRC/inetutils" \
    "https://ftpmirror.gnu.org/gnu/inetutils/inetutils-$INETUTILS_VERSION.tar.gz" \
    "https://ftp.gnu.org/gnu/inetutils/inetutils-$INETUTILS_VERSION.tar.gz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/i/inetutils/inetutils_$INETUTILS_VERSION.orig.tar.gz"

gcrypt() {
    tarball "$SRC/$1" "https://gnupg.org/ftp/gcrypt/$1/$1-$2.tar.bz2" \
        "https://www.gnupg.org/ftp/gcrypt/$1/$1-$2.tar.bz2" \
        "https://mirrors.dotsrc.org/gcrypt/$1/$1-$2.tar.bz2" \
        "https://ftp.heanet.ie/mirrors/ftp.gnupg.org/gcrypt/$1/$1-$2.tar.bz2"
}

if [ ! -f "$SRC/cacert.pem" ]; then
    [ $fetch = 1 ] || { echo "no $SRC/cacert.pem" >&2; exit 1; }
    for url in https://curl.se/ca/cacert.pem \
               https://raw.githubusercontent.com/certifi/python-certifi/master/certifi/cacert.pem; do
        echo "== fetching $url"
        curl -fSL --progress-bar --connect-timeout 30 --max-time 300 -o "$SRC/cacert.pem.new" "$url" &&
            mv "$SRC/cacert.pem.new" "$SRC/cacert.pem" && break
    done
    [ -f "$SRC/cacert.pem" ] || { echo "could not fetch the CA certificates" >&2; exit 1; }
fi

tarball "$SRC/xz" \
    "https://github.com/tukaani-project/xz/releases/download/v$XZ_VERSION/xz-$XZ_VERSION.tar.xz" \
    "https://downloads.sourceforge.net/project/lzmautils/xz-$XZ_VERSION.tar.xz"
tarball "$SRC/zstd" \
    "https://github.com/facebook/zstd/releases/download/v$ZSTD_VERSION/zstd-$ZSTD_VERSION.tar.gz"
clone "$SRC/libmd" "$LIBMD_VERSION" \
    https://git.hadrons.org/git/libmd.git https://github.com/guillemj/libmd.git
clone "$SRC/dpkg" "$DPKG_VERSION" \
    https://git.dpkg.org/git/dpkg/dpkg.git https://salsa.debian.org/dpkg-team/dpkg.git \
    https://github.com/guillemj/dpkg.git
tarball "$SRC/kmod" \
    "https://www.kernel.org/pub/linux/utils/kernel/kmod/kmod-$KMOD_VERSION.tar.xz" \
    "https://mirrors.edge.kernel.org/pub/linux/utils/kernel/kmod/kmod-$KMOD_VERSION.tar.xz"
tarball "$SRC/bzip2" "https://sourceware.org/pub/bzip2/bzip2-$BZIP2_VERSION.tar.gz"
tarball "$SRC/lz4" "https://github.com/lz4/lz4/releases/download/v$LZ4_VERSION/lz4-$LZ4_VERSION.tar.gz"
clone "$SRC/xxhash" "v$XXHASH_VERSION" https://github.com/Cyan4973/xxHash.git
tarball "$SRC/db" "https://download.oracle.com/berkeley-db/db-$BDB_VERSION.tar.gz" \
    "https://deb.debian.org/debian/pool/main/d/db5.3/db5.3_$BDB_VERSION+dfsg2.orig.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/d/db5.3/db5.3_$BDB_VERSION+dfsg2.orig.tar.xz"
clone "$SRC/triehash" "v$TRIEHASH_VERSION" https://github.com/julian-klode/triehash.git
clone "$SRC/apt" "$APT_VERSION" https://salsa.debian.org/apt-team/apt.git \
    https://github.com/Debian/apt.git

gcrypt() {
    tarball "$SRC/$1" "https://gnupg.org/ftp/gcrypt/$1/$1-$2.tar.bz2" \
        "https://www.gnupg.org/ftp/gcrypt/$1/$1-$2.tar.bz2" \
        "https://mirrors.dotsrc.org/gcrypt/$1/$1-$2.tar.bz2" \
        "https://ftp.heanet.ie/mirrors/ftp.gnupg.org/gcrypt/$1/$1-$2.tar.bz2"
}

gcrypt libgpg-error "$LIBGPG_ERROR_VERSION"
gcrypt libgcrypt "$LIBGCRYPT_VERSION"
gcrypt libassuan "$LIBASSUAN_VERSION"
gcrypt libksba "$LIBKSBA_VERSION"
gcrypt npth "$NPTH_VERSION"
gcrypt gnupg "$GNUPG_VERSION"

for d in libmd dpkg; do
    [ -x "$SRC/$d/configure" ] || (cd "$SRC/$d" && ./autogen) >/dev/null
done

grep -q '^emex64' "$SRC/dpkg/data/cputable" ||
    printf 'emex64\t\tla64\t\t(la64|emex64)\t\t64\tlittle\nemex64e\t\tla64e\t\t(la64e|emex64e)\t\t64\tlittle\n' \
        >> "$SRC/dpkg/data/cputable"

clone "$SRC/2048" "$GAME2048_VERSION" \
    https://github.com/mevdschee/2048.c.git
clone "$SRC/fastfetch" "$FASTFETCH_VERSION" \
    https://github.com/fastfetch-cli/fastfetch.git
tarball "$SRC/htop" \
    "https://github.com/htop-dev/htop/releases/download/$HTOP_VERSION/htop-$HTOP_VERSION.tar.xz"
tarball "$SRC/zsh" \
    "https://www.zsh.org/pub/zsh-$ZSH_VERSION.tar.xz" \
    "https://downloads.sourceforge.net/project/zsh/zsh/$ZSH_VERSION/zsh-$ZSH_VERSION.tar.xz" \
    "http://archive.ubuntu.com/ubuntu/pool/main/z/zsh/zsh_$ZSH_VERSION.orig.tar.xz"

# patching stage
apply() {
    dir=$1 patch=$2
    [ -f "$patch" ] || return 0
    sum=$(cksum < "$patch" | cut -d' ' -f1)
    if [ "$(cat "$dir/.emex64-applied" 2>/dev/null)" != "$sum" ]; then
        echo "== applying $(basename "$patch")"
        if [ -f "$dir/.emex64-applied" ]; then
            (cd "$dir" && git checkout -- .)
        fi
        (cd "$dir" && git apply --whitespace=nowarn "$patch")
        echo "$sum" > "$dir/.emex64-applied"
    fi
}

apply "$SRC/linux" "$HERE/patches/linux.patch"
apply "$SRC/glibc" "$HERE/patches/glibc.patch"
apply "$SRC/systemd" "$HERE/patches/systemd.patch"
cp -R "$HERE/overlay/linux/." "$SRC/linux/"
cp -R "$HERE/overlay/glibc/." "$SRC/glibc/"

la64_config_sub() {
    grep -q la64e "$1" && return 0
    awk '
/^case \$cpu-\$vendor in$/ && !done {
    print
    print "\t# emex64 and emex64e are the Emex Labs names of la64 and la64e"
    print "\temex64-unknown)"
    print "\t\tcpu=la64"
    print "\t\tvendor=emexlabs"
    print "\t\t;;"
    print "\temex64e-unknown)"
    print "\t\tcpu=la64e"
    print "\t\tvendor=emexlabs"
    print "\t\t;;"
    print "\temex64-*)"
    print "\t\tcpu=la64"
    print "\t\t;;"
    print "\temex64e-*)"
    print "\t\tcpu=la64e"
    print "\t\t;;"
    done = 1
    next
}
{ print }' "$1" |
    sed -e 's/^\([[:space:]]*| e2k\)\( | emex64\)\{0,1\} \\$/\1 | la64 | la64e \\/' \
        -e 's/| e2k | elxsi\( | emex64\)\{0,1\}\( | emex64e\)\{0,1\} | epiphany \\/| e2k | elxsi | epiphany | la64 | la64e \\/' \
        > "$1.new"
    mv "$1.new" "$1"
    chmod +x "$1"
    if ! grep -q la64e "$1"; then
        cp "$SRC/glibc/scripts/config.sub" "$1"
        chmod +x "$1"
    fi
}

for f in $(find -H "$SRC/ncurses" "$SRC/bash" "$SRC/coreutils" "$SRC/findutils" "$SRC/grep" \
                   "$SRC/sed" "$SRC/diffutils" "$SRC/gzip" "$SRC/tar" "$SRC/less" "$SRC/nano" \
                   "$SRC/util-linux" "$SRC/e2fsprogs" "$SRC/libxcrypt" "$SRC/shadow" "$SRC/procps" \
                   "$SRC/kbd" "$SRC/htop" "$SRC/zsh" "$SRC/expat" "$SRC/openssh" "$SRC/curl" \
                   "$SRC/wget" "$SRC/inetutils" "$SRC/xz" "$SRC/libmd" "$SRC/dpkg" \
                   "$SRC/libgpg-error" "$SRC/libgcrypt" "$SRC/libassuan" "$SRC/libksba" \
                   "$SRC/npth" "$SRC/gnupg" "$SRC/dialog" "$SRC/sudo" "$SRC/libedit" \
                   -maxdepth 3 -name config.sub); do
    la64_config_sub "$f"
    sh "$f" $HOST >/dev/null
done

KHOSTCFLAGS=
if [ "$(uname -s)" != Linux ]; then
    HOSTINC=$BUILD/host-include
    mkdir -p "$HOSTINC"
    cp "$SRC/glibc/elf/elf.h" "$HOST_DIR/byteswap.h" "$HOST_DIR/host-compat.h" "$HOSTINC/"
    KHOSTCFLAGS="-I$HOSTINC -include $HOSTINC/host-compat.h"
fi

kmake() {
    HOSTCFLAGS="$KHOSTCFLAGS" $MAKE -C "$SRC/linux" O="$BUILD/linux" ARCH=emex64 LLVM="$EMEX64_LLVM/" CLANG_TARGET_FLAGS_emex64=emex64-linux-gnu HOSTCC="$HOSTCC" EXTRAVERSION="${LINUX_LOCALVERSION:-}" LOCALVERSION= "$@"
}

echo "== Linux $LINUX_VERSION headers"
mkdir -p "$BUILD/linux"
DEFCONFIG=$HERE/overlay/linux/arch/emex64/configs/emex64_defconfig
cmp -s "$DEFCONFIG" "$BUILD/linux/.defconfig.emex64" || {
    kmake emex64_defconfig >/dev/null
    cp "$DEFCONFIG" "$BUILD/linux/.defconfig.emex64"
}
pkg linux-libc-dev "${LINUX_VERSION#v}${LINUX_LOCALVERSION:-}"
kmake headers >/dev/null

stage linux-libc-dev
(cd "$BUILD/linux/usr/include" && find . -name '*.h' | while read -r h; do
    mkdir -p "$STAGE/usr/include/$(dirname "$h")"
    cp -p "$h" "$STAGE/usr/include/$h"
done)
unstage linux-libc-dev

GCC_ENV="TARGET=$TARGET PREFIX=$GCC_PREFIX SYSROOT=$SYSROOT EMEX64_LLVM=$EMEX64_LLVM JOBS=$JOBS"
if [ ! -x "$GCC_PREFIX/bin/$TARGET-gcc" ] || [ ! -f "$SYSROOT/usr/include/stdio.h" ]; then
    echo "== GCC (stage 1)"
    env $GCC_ENV STAGE=1 "$HERE/../EmexToolchain/gcc/build.sh" $FETCH
fi
PATH=$GCC_PREFIX/bin:$PATH
export PATH

# glibc
pkg glibc "$GLIBC_VERSION"
echo "== glibc $GLIBC_VERSION"

owns glibc usr/include/gnu/stubs.h
owns glibc usr/bin/ld.so
GLIBC_BUILD=$BUILD/glibc
rm -f "$BUILD/.case-test" "$BUILD/.CASE-TEST"
touch "$BUILD/.case-test"
if [ -e "$BUILD/.CASE-TEST" ]; then
    GLIBC_VOLUME=$BUILD/glibc-volume
    if [ ! -f "$BUILD/glibc-volume.sparseimage" ]; then
        hdiutil create -size 16g -type SPARSE -fs "Case-sensitive APFS" \
            -volname emex64-glibc "$BUILD/glibc-volume" >/dev/null
    fi
    if ! mount | grep -q " on $GLIBC_VOLUME "; then
        mkdir -p "$GLIBC_VOLUME"
        hdiutil attach -nobrowse -mountpoint "$GLIBC_VOLUME" \
            "$BUILD/glibc-volume.sparseimage" >/dev/null
    fi
    touch "$GLIBC_VOLUME/.metadata_never_index"
    mdutil -i off "$GLIBC_VOLUME" >/dev/null 2>&1 || true
    GLIBC_BUILD=$GLIBC_VOLUME/build
fi

rm -f "$BUILD/.case-test"
mkdir -p "$GLIBC_BUILD"
if [ ! -f "$GLIBC_BUILD/config.make" ]; then
    (cd "$GLIBC_BUILD" && "$SRC/glibc/configure" --host=$TARGET \
        --build="$(sh "$SRC/glibc/scripts/config.guess")" \
        --prefix=/usr --with-headers="$SYSROOT/usr/include" --enable-kernel=6.18.0 \
        --disable-multi-arch --disable-werror --disable-nscd --disable-profile \
        --disable-build-nscd CC=$TARGET-gcc CXX=false AR=$TARGET-ar RANLIB=$TARGET-ranlib \
        OBJDUMP=$TARGET-objdump OBJCOPY=$TARGET-objcopy NM=$TARGET-nm STRIP=$TARGET-strip \
        READELF=$TARGET-readelf BUILD_CC="$HOSTCC" MAKE="$(command -v "$MAKE")") >/dev/null
fi

GLIBC_SUM=$( (cat "$HERE/patches/glibc.patch"
              find "$HERE/overlay/glibc" -type f | LC_ALL=C sort |
                  while read -r f; do cat "$f"; done) | cksum | cut -d' ' -f1)
if [ ! -f "$SYSROOT/usr/lib/libc.so.6" ] || ! grep -q "	glibc	" "$MANIFESTS/owners" ||
   [ "$(cat "$BUILD/.glibc" 2>/dev/null)" != "$GLIBC_SUM" ]; then
    $MAKE -C "$GLIBC_BUILD" -j "$JOBS" >/dev/null
    $MAKE -C "$GLIBC_BUILD" install install_root="$SYSROOT" LINGUAS= >/dev/null
    echo "$GLIBC_SUM" > "$BUILD/.glibc"
fi

pkg libgcc "$(ls "$GCC_PREFIX/lib/gcc/$TARGET" 2>/dev/null | head -1)"

# GCC stage 2
if [ ! -x "$GCC_PREFIX/bin/$TARGET-g++" ] ||
   [ "$(cat "$BUILD/.gcc-stage2" 2>/dev/null)" != "$GCC_SUM" ]; then
    echo "== GCC (stage 2)"
    env $GCC_ENV STAGE=2 "$HERE/../EmexToolchain/gcc/build.sh" --no-fetch
    echo "$GCC_SUM" > "$BUILD/.gcc-stage2"
fi
for l in libgcc_s.so libgcc_s.so.1 libstdc++.so libstdc++.so.6 libatomic.so libatomic.so.1; do
    for d in "$GCC_PREFIX/$TARGET/lib" "$GCC_PREFIX/$TARGET/lib64"; do
        [ -e "$d/$l" ] && cp -P "$d/$l"* "$SYSROOT/usr/lib/" 2>/dev/null || true
    done
done

# The cross environment for everything else
CC=$TARGET-gcc
CXX=$TARGET-g++
export PKG_CONFIG_SYSROOT_DIR="$SYSROOT"
export PKG_CONFIG_LIBDIR="$SYSROOT/usr/lib/pkgconfig:$SYSROOT/usr/share/pkgconfig"
unset PKG_CONFIG_PATH
BUILD_TRIPLE=$(sh "$SRC/glibc/scripts/config.guess")
XCONF="--host=$HOST --build=$BUILD_TRIPLE --prefix=/usr --sysconfdir=/etc --localstatedir=/var"
XENV="CC=$CC CXX=$CXX AR=$TARGET-ar RANLIB=$TARGET-ranlib STRIP=$TARGET-strip NM=$TARGET-nm OBJDUMP=$TARGET-objdump READELF=$TARGET-readelf CFLAGS=-O2 CXXFLAGS=-O2"

CONFIG_SITE=$BUILD/config.site
cat > "$CONFIG_SITE" <<'EOF'
# la64: the stack grows down (gnulib's c-stack and sigsegv want to know;
# grep doesn't build when they don't)
sv_cv_stack_direction_msg='grows down'
sv_cv_stack_direction=-1
EOF
export CONFIG_SITE
SITE_SUM=$(cksum < "$CONFIG_SITE" | cut -d' ' -f1)

configured() {
    mkdir -p "$BUILD/$1"
    [ -f "$BUILD/$1/.emex64-configured" ] || return 1
    stamp=$(cat "$BUILD/$1/.emex64-configured")
    [ -z "$stamp" ] || [ "$stamp" = "$2" ] || [ "$stamp" = "$SITE_SUM" ]
}

autotools() {
    name=$1
    shift
    envs=
    qenvs=
    while [ $# -gt 0 ] && [ "$1" != -- ]; do
        envs="$envs $1"
        qenvs="$qenvs '$(printf '%s' "$1" | sed "s/'/'\\\\''/g")'"
        shift
    done
    [ $# -gt 0 ] && shift
    case $name in
    bash) pkg_v=$GNU_BASH_VERSION ;;
    *) eval "pkg_v=\${$(printf '%s' "$name" | tr 'a-z-' 'A-Z_')_VERSION:-0}" ;;
    esac
    pkg "$name" "${PKG_VERSION:-$pkg_v}"
    sum=$(echo "$SITE_SUM $XENV $envs $XCONF $*" | cksum | cut -d' ' -f1)
    if ! configured "$name" "$sum"; then
        (cd "$BUILD/$name" &&
            eval "env \$XENV $qenvs \"\$SRC/\$name/configure\" \$XCONF \"\$@\"") >/dev/null
        echo "$sum" > "$BUILD/$name/.emex64-configured"
    fi
    $MAKE -C "$BUILD/$name" -j "$JOBS" >/dev/null
    if once "$name" || [ ! -f "$MANIFESTS/lists/$name" ] ||
       [ -n "$(find "$BUILD/$name" -type f -newer "$BUILD/$name/.emex64-installed" -print -quit)" ]; then
        stage "$name"
        $MAKE -C "$BUILD/$name" ${AUTOTOOLS_INSTALL:-install} DESTDIR="$STAGE" \
            INSTALL="$(command -v install) -c -p" >/dev/null
        unstage "$name"
        installed "$name"
    fi
    find "$SYSROOT/usr/lib" -name '*.la' -delete
}

echo "== ncurses $NCURSES_VERSION"
autotools ncurses -- --with-shared --without-normal --without-debug --without-cxx-binding \
    --without-ada --without-manpages --without-tests --enable-widec --disable-stripping \
    --enable-pc-files --with-pkg-config-libdir=/usr/lib/pkgconfig \
    --with-default-terminfo-dir=/usr/share/terminfo --with-build-cc="$HOSTCC" \
    --disable-mixed-case
for d in "$SYSROOT/usr/share/terminfo"/?; do
    [ -d "$d" ] && [ ! -L "$d" ] || continue
    h=$(printf '%02x' "'$(basename "$d")")
    mkdir -p "$SYSROOT/usr/share/terminfo/$h"
    for e in "$d"/*; do
        if [ -e "$e" ]; then mv -f "$e" "$SYSROOT/usr/share/terminfo/$h/"; fi
    done
    rmdir "$d"
done
for l in ncurses form panel menu tinfo; do
    [ -e "$SYSROOT/usr/lib/lib${l}w.so" ] || continue
    ln -sf "lib${l}w.so" "$SYSROOT/usr/lib/lib$l.so"
    [ -e "$SYSROOT/usr/lib/pkgconfig/${l}w.pc" ] &&
        ln -sf "${l}w.pc" "$SYSROOT/usr/lib/pkgconfig/$l.pc"
done
ln -sf libncursesw.so "$SYSROOT/usr/lib/libcurses.so"


