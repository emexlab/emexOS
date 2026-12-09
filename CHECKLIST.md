# Checklist

Before anything gets released to the server, please make sure these conditions are met:

- All values in `linux/VERSIONS` are correct.
- All NVRAM flags are the ones that shall be used for release (i.e the default `boot-args`)
- A new build was done with `linux/build.sh` (not with `--new-build`, only do `--new-build` when all conditions are met)
- Make sure to test before you release please.
- You must not leak your private keys in a build.
- The release type can only be either `Internal` or `Release`.
- It must pass local TSS, before upload to the server.

If one property was missing, don't release yet, please first rebuild! (I know I saved ur ass by saying this)
