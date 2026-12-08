# Building fdcxminer

The miner runs where the GPU is. Release builds for **Linux**, **Windows** and **macOS (Apple Silicon)**
are made on Linux with `depends/`, the way fdcx-core builds: `depends` downloads Boost, jsoncpp and the
OpenCL headers and loader, checks each file against its sha256, builds them as static libraries and writes
a CMake toolchain file. The miner links only those, so the program and the library need nothing of them
on the user's system.

Requires a GPU with **≥ 6 GB VRAM** to run (the FDCXHash dataset is ~4.83 GB), or a Mac with Apple Silicon.
GPU mining is **OpenCL** (NVIDIA, AMD, Apple). **CLI11** is vendored as a single header (`CLI/CLI.hpp`),
the OpenCL C++ bindings as `libfdcxhash-cl/CL/cl2.hpp`. FDCXHash (the PoW) is the `fdcx-hash`
submodule, built from the tree: clone with `git clone --recursive https://github.com/fdcx-chain/fdcx-miner.git`,
or run `git submodule update --init` in an existing clone.

## Hosts

| Runs on | `HOST` | Compiler | OpenCL at run time |
| --- | --- | --- | --- |
| Linux x86_64 | (none, the build system) | GCC | GPU driver's `libOpenCL.so.1` |
| Linux ARM64 | `aarch64-linux-gnu` for cross-builds | GCC | GPU driver's ARM64 `libOpenCL.so.1` |
| Windows x86_64 | `x86_64-w64-mingw32` | mingw-w64 GCC (posix) | GPU driver's `System32\OpenCL.dll` |
| macOS arm64 | `arm64-apple-darwin` | Clang + lld, Xcode SDK | system OpenCL framework |

The OpenCL loader in `depends` is used only for linking; the miner loads the driver's at run time.
The OpenCL kernel is built into the program and the library, no other file goes along.

## Build system (Debian/Ubuntu)

```bash
sudo apt install build-essential cmake curl make patch ninja-build
```

To cross-compile for Linux ARM64 from Debian or Ubuntu on x86_64, install the cross-compiler:

```bash
sudo apt install g++-aarch64-linux-gnu
```

Windows:

```bash
sudo apt install g++-mingw-w64-x86-64-posix
```

macOS: Clang 18 or later, plus the macOS SDK. Extract the SDK as fdcx-core's
`contrib/macdeploy/README.md` "SDK Extraction" shows and put the extracted folder into `depends/SDKs/`
(the folder name `depends/hosts/darwin.mk` expects). Apple Silicon runs only signed programs, the
build is signed afterwards with `rcodesign sign <file>` (ad-hoc without a certificate).

```bash
sudo apt install clang lld llvm zip
```

For compatibility with older Linux distributions, build against their glibc. Native builds use
the build system's glibc. Cross-builds use the glibc from the target toolchain.

## Build

From the repo root. `depends` once per host (again after a package changes), then CMake with its
toolchain file. Native Linux (x86_64 or ARM64):

```bash
linux_host=$(cd depends && ./config.guess)
make -C depends -j$(nproc)
cmake -B build --toolchain "depends/$linux_host/toolchain.cmake" -G Ninja -DCMAKE_BUILD_TYPE=Release -DAPICORE=OFF
cmake --build build
```

Cross-compile for Linux ARM64:

```bash
make -C depends HOST=aarch64-linux-gnu -j$(nproc)
cmake -B build/linux-arm64 --toolchain depends/aarch64-linux-gnu/toolchain.cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DAPICORE=OFF
cmake --build build/linux-arm64
```

Windows:

```bash
make -C depends HOST=x86_64-w64-mingw32 -j$(nproc)
cmake -B build/win --toolchain depends/x86_64-w64-mingw32/toolchain.cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DAPICORE=OFF
cmake --build build/win
```

macOS:

```bash
make -C depends HOST=arm64-apple-darwin -j$(nproc)
cmake -B build/mac --toolchain depends/arm64-apple-darwin/toolchain.cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DAPICORE=OFF
cmake --build build/mac
rcodesign sign build/mac/fdcxminer/fdcxminer
```

The program is `fdcxminer/fdcxminer` (`.exe` on Windows) in the build folder. A fresh start is
`rm -rf build` first; `make -C depends clean` removes the built packages, the downloaded sources stay.

On Windows the MinGW runtime is linked into the `.exe` and the DLL by `fdcxminer/CMakeLists.txt`, on
Linux `libstdc++` and `libgcc` by `CMakeLists.txt`.

### Library build (libfdcxminer)

The same miner as a shared library for programs that mine themselves, through the C interface in
`fdcxminer/libfdcxminer.h`. After building dependencies, use `-DMINER_LIBRARY=ON` and a separate build
folder. For native Linux:

```bash
linux_host=$(cd depends && ./config.guess)
cmake -B build/lib --toolchain "depends/$linux_host/toolchain.cmake" -G Ninja -DCMAKE_BUILD_TYPE=Release -DAPICORE=OFF -DMINER_LIBRARY=ON
cmake --build build/lib
```

For the Linux ARM64 cross-build of the library, use the `aarch64-linux-gnu` toolchain from above
and a separate folder such as `build/linux-arm64-lib`.

Results: `libfdcxminer.so`, `libfdcxminer.dll` (folders `build/win-lib`, toolchain of
`x86_64-w64-mingw32`) and `libfdcxminer.dylib` (`build/mac-lib`, `arm64-apple-darwin`, signed with
`rcodesign sign`), each in `fdcxminer/` of its build folder.

### Build options (CMake `-D…`)

| Option | Default | Meaning |
| --- | --- | --- |
| `APICORE` | `ON` | Build the API / monitoring server. `OFF` for a lean miner. |
| `DEVBUILD` | `OFF` | Extra developer-metric logging. |
| `MINER_LIBRARY` | `OFF` | `ON` builds `libfdcxminer` (`.dll`, `.so` or `.dylib`) instead of the program: the same miner for programs that mine themselves, through the C interface in `fdcxminer/libfdcxminer.h`. Pacing is chosen at each start there. |

Lean build: `-DAPICORE=OFF`.

GPU pacing is chosen at every start, not at build time. By default launches run back-to-back (GPU never idles →
max/steady hashrate, ~1 full CPU core). `--cl-low-cpu` sleeps between launches to the true profiled kernel time
(~6% CPU) — lower CPU, but it leaves tiny idle gaps that *may* cost a little hashrate or downclock on some setups
(esp. headless). Try both on your GPU and compare hashrate; a desktop with a monitor attached, e.g. RTX 4060 Ti,
is the usual case for `--cl-low-cpu`.

### Build for your own machine (system libraries)

Without the toolchain file CMake takes Boost, jsoncpp and OpenCL from the system, for a miner that
runs where it was built. Linux (Debian/Ubuntu):

```bash
sudo apt install build-essential cmake ninja-build \
                 libboost-dev libboost-system-dev libboost-filesystem-dev libboost-thread-dev \
                 libjsoncpp-dev ocl-icd-opencl-dev opencl-headers
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Windows, MSYS2 MINGW64 shell (https://www.msys2.org), the program then runs from that shell:

```bash
pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja \
                   mingw-w64-x86_64-boost mingw-w64-x86_64-jsoncpp \
                   mingw-w64-x86_64-opencl-icd mingw-w64-x86_64-opencl-headers
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The networking uses the current Boost.Asio API (`io_context`, `make_address`,
`resolve(host, service)`, strand `bind_executor`), so any **Boost ≥ 1.66** works.

## Run

Solo (against your own `fdcxd` node) or pooled:

```bash
# pool (stratum, plain tcp)
fdcxminer -G -P stratum+tcp://<fdcx1 address>@pool.feardc.net:3330

# solo — needs your fdcxd RPC creds + payout address
fdcxminer -G -P gbt://user:pass@127.0.0.1:3328 --wallet <fdcx1 address>

# testnet: testnet-pool.feardc.net:13330, solo RPC 13328, tfdcx1 addresses
```

`fdcxminer -H con` lists connection URL forms; `-H cl` lists OpenCL device options.
