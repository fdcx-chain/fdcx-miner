# Building fdcxminer

The miner runs where the GPU is. It builds on **Linux** and **Windows**; both use CMake.
Requires a GPU with **≥ 6 GB VRAM** to run (the FDCXHash dataset is ~4.83 GB).
GPU mining is **OpenCL** (NVIDIA + AMD). CUDA was dropped (nvcc requires MSVC on Windows,
not the MSYS2/GCC toolchain the miner is built with).

## Toolchain

| | Linux | Windows (MSYS2 MinGW-w64) |
| --- | --- | --- |
| Compiler | GCC ≥ 11 or Clang ≥ 14 | MSYS2 mingw-w64 GCC |
| Build tool | CMake ≥ 3.16 + Ninja/Make | CMake + Ninja |
| Runtime OpenCL | GPU driver's ICD | GPU driver (`System32\OpenCL.dll`) |

The GPU driver provides the OpenCL **runtime**; the packages below supply the build-time
libraries + headers.

## Dependencies

All build dependencies come from the **system** — there is no bundled package manager. They are
Boost (system, filesystem, thread + header-only Asio), jsoncpp, and OpenCL. **CLI11** is vendored
as a single header (`CLI/CLI.hpp`), so there is nothing to install for it. FDCXHash (the PoW)
is the `fdcx-hash` submodule, built from the tree: clone with
`git clone --recursive https://github.com/fdcx-chain/fdcx-miner.git`, or run `git submodule update --init`
in an existing clone.

The networking uses the current Boost.Asio API (`io_context`, `make_address`,
`resolve(host, service)`, strand `bind_executor`), so any **Boost ≥ 1.66** works — including
the latest (1.9x).

**Linux (Debian/Ubuntu):**
```bash
sudo apt install build-essential cmake ninja-build pkg-config \
                 libboost-dev libboost-system-dev libboost-filesystem-dev libboost-thread-dev \
                 libjsoncpp-dev ocl-icd-opencl-dev opencl-headers
```

**Windows — MSYS2 MINGW64 shell** (https://www.msys2.org):
```bash
pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja \
                   mingw-w64-x86_64-pkgconf mingw-w64-x86_64-boost mingw-w64-x86_64-jsoncpp \
                   mingw-w64-x86_64-opencl-icd mingw-w64-x86_64-opencl-headers
```

## Build

Same commands on both platforms (run in the MINGW64 shell on Windows):

```bash
cd fdcx-miner
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The binary is `build/fdcxminer/fdcxminer` (`.exe` on Windows).

### Portable Windows build (no missing-DLL errors)

A default MinGW build links the runtime dynamically, so the `.exe` needs
`libgcc_s_seh-1.dll`, `libstdc++-6.dll`, `libwinpthread-1.dll` (and any dynamic
Boost/jsoncpp) present on the target — a machine without MSYS2 fails with
"libgcc_s_seh-1.dll was not found". Statically link the runtime so the `.exe` is
self-contained and shippable:

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_EXE_LINKER_FLAGS="-static -static-libgcc -static-libstdc++"
cmake --build build
```

Then only `OpenCL.dll` is needed at runtime, and that ships with the GPU driver
(`System32\OpenCL.dll`). Copy the `.exe` alongside its `.cl` kernel.

### Build options (CMake `-D…`)

| Option | Default | Meaning |
| --- | --- | --- |
| `APICORE` | `ON` | Build the API / monitoring server. `OFF` for a lean miner. |
| `DEVBUILD` | `OFF` | Extra developer-metric logging. |
| `LOWCPU` | `OFF` | GPU pacing. `OFF` = launches run back-to-back (GPU never idles → max/steady hashrate, ~1 full CPU core). `ON` = sleep between launches to the true profiled kernel time (~6% CPU) — lower CPU, but leaves tiny idle gaps that *may* cost a little hashrate or downclock on some setups (esp. headless). |
| `MINER_LIBRARY` | `OFF` | `ON` builds `libfdcxminer` (`.dll`, `.so` or `.dylib`) instead of the program: the same miner for programs that mine themselves, through the C interface in `fdcxminer/libfdcxminer.h`. Pacing is chosen at each start there. |

Lean build: `-DAPICORE=OFF`. Low-CPU build: `-DLOWCPU=ON` (experiment on your GPU — compare hashrate vs the default).

### FDCX builds (Windows, MINGW64 shell, from the repo root)

Release build for users (portable, lean, default pacing so headless and RTX 50-series keep full hashrate):

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DAPICORE=OFF -DCMAKE_EXE_LINKER_FLAGS="-static -static-libgcc -static-libstdc++"
cmake --build build
```

Desktop build with a monitor attached, e.g. RTX 4060 Ti (same, plus low-CPU pacing):

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DAPICORE=OFF -DLOWCPU=ON -DCMAKE_EXE_LINKER_FLAGS="-static -static-libgcc -static-libstdc++"
cmake --build build
```

Switching between them on an existing `build/` needs only the `cmake -B build ...` line again; a fresh start is
`rm -rf build` first.

### FDCX build (Linux, from the repo root)

Release build for users (lean, default pacing; `libstdc++` is linked statically by `CMakeLists.txt`):

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DAPICORE=OFF
cmake --build build
```

### Library build (libfdcxminer, from the repo root)

The same miner as a shared library for programs that mine themselves, through the C interface in
`fdcxminer/libfdcxminer.h`. It goes to its own folder under `build/`, so it never mixes with the program build.

Windows (MINGW64 shell; the MinGW runtime is linked into the DLL by `fdcxminer/CMakeLists.txt`):

```bash
cmake -B build/lib -G Ninja -DCMAKE_BUILD_TYPE=Release -DAPICORE=OFF -DMINER_LIBRARY=ON
cmake --build build/lib
```

Result: `build/lib/fdcxminer/libfdcxminer.dll`, it needs only Windows DLLs and the driver's `OpenCL.dll`.

Linux (`libstdc++` and `libgcc` are linked statically by `CMakeLists.txt`):

```bash
cmake -B build/lib -G Ninja -DCMAKE_BUILD_TYPE=Release -DAPICORE=OFF -DMINER_LIBRARY=ON
cmake --build build/lib
```

Result: `build/lib/fdcxminer/libfdcxminer.so`.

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
