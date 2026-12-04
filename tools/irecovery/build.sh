#!/bin/sh

set -eu

HERE=$(cd "$(dirname "$0")" && pwd)
SRC="$HERE/../libirecovery"
OUT="$HERE/../../Build/irecovery"

mkdir -p "$OUT/lib"

USB_CFLAGS=$(pkg-config --cflags libusb-1.0)
USB_LIBS=$(pkg-config --libs libusb-1.0)

echo "== building EMEX64 USB socket backend"

cc -O2 -dynamiclib \
    $USB_CFLAGS \
    "$HERE/libusb_udc_shim.c" \
    $USB_LIBS \
    -install_name "$OUT/lib/libusb_udc.dylib" \
    -o "$OUT/lib/libusb_udc.dylib"

echo "== building libirecovery"

cd "$SRC"

make clean

./configure \
    --without-iokit \
    --prefix="$OUT" \
    libusb_CFLAGS="$USB_CFLAGS" \
    libusb_LIBS="-L$OUT/lib -lusb_udc $USB_LIBS"

make -j"$(sysctl -n hw.ncpu)"
make install

echo "== irecovery installed"
