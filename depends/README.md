# Depends build

The dependency build of fdcx-core (Bitcoin Core's `depends`), with the miner's packages: Boost,
jsoncpp, OpenSSL, and on Linux and Windows the OpenCL headers and loader. It downloads each source, checks it
against the sha256 in `packages/<name>.mk`, builds it as a static library and writes
`<host>/toolchain.cmake` for the miner. See [description.md](description.md) for how it works and
[packages.md](packages.md) for how to add packages; [COMPILE.md](../COMPILE.md) has the build lines.

    make                              # Linux, the build system itself
    make HOST=aarch64-linux-gnu       # Linux arm64
    make HOST=x86_64-w64-mingw32      # Windows
    make HOST=arm64-apple-darwin      # macOS on Apple Silicon (macOS SDK in SDKs/)

Then pass `--toolchain depends/<host>/toolchain.cmake` to the first CMake call of the miner.

## Options

Set when running make: `make FOO=bar`

- `SOURCES_PATH`: Downloaded sources will be placed here
- `BASE_CACHE`: Built packages will be placed here
- `SDK_PATH`: Path where SDKs can be found (used by macOS)
- `FALLBACK_DOWNLOAD_PATH`: If a source file can't be fetched, try here before giving up
- `DEBUG`: Disable some optimizations and enable more runtime checking
- `LOG`: Use file-based logging for individual packages
- `LTO`: Enable options needed for LTO. Does not add `-flto` related options to *FLAGS.

Other targets: `make download` fetches all sources without building (`download-linux`,
`download-linux-arm64`, `download-win`, `download-osx` for one system), `make clean` removes built packages and work
folders, `make clean-all` also the sources.
