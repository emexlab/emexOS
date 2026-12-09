# Checklist

Before anything gets released to the server, please make sure these conditions are met:

- All values in `linux/VERSIONS` are correct.
- All NVRAM flags are the ones that shall be used for release (i.e the default `boot-args`).
- A new build was done with `linux/build.sh` (not with `--new-build`, only do `--new-build` when all conditions are met).
- Make sure to test before you release please.
- You must not leak your private keys in a build.
- The release type can only be either `Internal`, `Release` or `Debug`.
- It must pass local TSS, before upload to the server.
- Make sure to bump `SHIRA_STAGE` to the next number when uploading a build to the server.
- When it is not a debug or internal build make sure to bump `SHIRA_VERSION` to the next number.
- Debug builds use reverse numbers, such as `g`, `f`, `e`, etc. So when you made a change to a debug build and you push to the server then you must not forget to decrement the reverse letter such as `12C1843g`, `12C1852f`, `12C1860g`, etc.

If one property was missing, don't release yet, please first rebuild! (I know I saved ur ass by saying this)
