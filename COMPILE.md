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
| OpenCL (link + headers) | `ocl-icd-opencl-dev` + `opencl-headers` | `mingw-w64-x86_64-opencl-icd` + `-opencl-headers` |
| Runtime OpenCL | GPU driver's ICD | GPU driver (`System32\OpenCL.dll`) |

The GPU driver provides the OpenCL **runtime**; the packages above only supply the link
library + headers.

## Dependencies

Boost, jsoncpp and CLI11 are built from source by Hunter into `~/.hunter` on first configure.
OpenCL comes from the system/driver. `src/fdcx-hash` (FDCXHash, the PoW) is built from the tree.

**Linux (Debian/Ubuntu):**
```bash
sudo apt install build-essential cmake ninja-build ocl-icd-opencl-dev opencl-headers
```

**Windows — MSYS2 MINGW64 shell** (https://www.msys2.org):
```bash
pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja \
                   mingw-w64-x86_64-opencl-icd mingw-w64-x86_64-opencl-headers
```

## Build

Same commands on both platforms (run in the MINGW64 shell on Windows):

```bash
cd src/fdcx-miner
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DUSE_SYS_OPENCL=ON -DBINKERN=OFF -DAPICORE=OFF
cmake --build build
```

The binary is `build/fdcxminer/fdcxminer` (`.exe` on Windows). Add `-static` to the C++ flags
for a portable Windows `.exe` (copy the `.exe` alongside its `.cl` kernel).

### Build options (CMake `-D…`)

| Option | Default | Meaning |
| --- | --- | --- |
| `FDCX_OPENCL` | `ON` | OpenCL GPU mining — the only backend. Leave on. |
| `USE_SYS_OPENCL` | `OFF` | Link the OpenCL loader + headers from the system/driver instead of building the ICD from source. Recommended `ON`. |
| `BINKERN` | `ON` | Install the prebuilt AMD binary kernels. Recommended **`OFF`** — the stale AMD `.bin` kernels would otherwise shadow our `fdcxhash.cl`. |
| `APICORE` | `ON` | Build the API / monitoring server. `OFF` for a lean miner. |
| `ETHDBUS` | `OFF` | D-Bus support (Linux). |
| `DEVBUILD` | `OFF` | Extra developer-metric logging. |

Recommended lean build: `-DUSE_SYS_OPENCL=ON -DBINKERN=OFF -DAPICORE=OFF`
(`FDCX_OPENCL` is on by default, so it needs no flag).

### Build-env requirements (CMake 4 / GCC 16)

Hunter and its pinned deps predate CMake 4 and GCC 16, so on a current MSYS2/Linux toolchain:

- **CMake ≥ 4:** export `CMAKE_POLICY_VERSION_MINIMUM=3.5` for both the configure and build
  commands, and add `-Wno-deprecated -Wno-dev` to silence the per-subproject warning flood.
  Hunter is pinned to `v0.26.11` and Boost to `1.86.0` (top `CMakeLists.txt` +
  `cmake/Hunter/config.cmake`); do not raise Boost past 1.86 — the networking uses asio APIs
  (`io_service`, `address::from_string`, `buffer_cast`, resolver `query`) removed in Boost 1.87.

- **GCC ≥ 16 Boost `duplicate initialization of gcc`:** handled automatically. Boost's
  `bootstrap` writes a `project-config.jam` (`using gcc ;`) that clashes with Hunter's
  `boost-user.jam`; `cmake/Hunter/config.cmake` patches Hunter's Boost schemes on every
  configure to delete it after bootstrap, so it self-heals after any `~/.hunter` wipe. (If a
  wipe happens mid-build, clear the stale Boost tree once with
  `rm -rf ~/.hunter/_Base/*/*/*/Build/Boost` so it re-bootstraps.)

## Run

Solo (against your own `fdcxd` node) or pooled:

```bash
# solo — needs your fdcxd RPC creds + payout address
fdcxminer -P gbt://user:pass@127.0.0.1:13328 --wallet <FDCX address>

# pool (stratum)
fdcxminer -P stratum+tcp://<FDCX address>@<pool host>:13330
```

`fdcxminer -H con` lists connection URL forms; `-H cl` lists OpenCL device options.
