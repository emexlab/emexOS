#!/bin/sh

set -eu

HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../libirecovery"
OUT="$HERE/../../Build/irecovery"

mkdir -p "$OUT/lib"

USB_CFLAGS=$(pkg-config --cflags libusb-1.0)
USB_LIBS=$(pkg-config --libs libusb-1.0)

echo "== building EMEX64 USB socket backend"

case "$(uname -s)" in
    Darwin)
        cc -O2 -dynamiclib \
            $USB_CFLAGS \
            "$HERE/libusb_udc_shim.c" \
            $USB_LIBS \
            -install_name "$OUT/lib/libusb_udc.dylib" \
            -o "$OUT/lib/libusb_udc.dylib"
        ;;
    Linux)
        cc -O2 -shared -fPIC \
            $USB_CFLAGS \
            "$HERE/libusb_udc_shim.c" \
            $USB_LIBS \
            -Wl,-soname,libusb_udc.so \
            -o "$OUT/lib/libusb_udc.so"
        ;;
esac

echo "== building libirecovery"

cd "$SRC"

if [ ! -f configure ]; then
    autoreconf -fiv
fi

if [ -f Makefile ]; then
    make clean
fi

./configure \
    --without-iokit \
    --prefix="$OUT" \
    libusb_CFLAGS="$USB_CFLAGS" \
    libusb_LIBS="-L$OUT/lib -lusb_udc $USB_LIBS"

make -j"$(getconf _NPROCESSORS_ONLN)"
make install udevrulesdir="$OUT/lib/udev/rules.d"

echo "== irecovery installed"
