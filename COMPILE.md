# Building fdcx-miner

The miner runs where the GPU is. It builds on **Linux** and **Windows**; both use CMake.
Requires a GPU with **≥ 6 GB VRAM** to run (the FDCXHash dataset is ~4.83 GB).

## Toolchain

| | Linux | Windows (MinGW) | Windows (MSVC) |
| --- | --- | --- | --- |
| Compiler | GCC ≥ 11 or Clang ≥ 14 | MSYS2 mingw-w64 GCC | Visual Studio 2022 (Build Tools) |
| Build tool | CMake ≥ 3.16 + Ninja/Make | CMake + Ninja | CMake + MSBuild |
| OpenCL | `ocl-icd-opencl-dev` + `opencl-headers` | `mingw-w64-x86_64-opencl-icd` + `-opencl-headers` | CUDA Toolkit (ships `OpenCL.lib` + headers) |
| CUDA (optional) | CUDA Toolkit ≥ 12 | — | CUDA Toolkit ≥ 12 |
| Runtime OpenCL | GPU driver's ICD | GPU driver (`System32\OpenCL.dll`) | GPU driver (`System32\OpenCL.dll`) |

The NVIDIA/AMD GPU driver provides the OpenCL runtime; the packages above only supply the link library + headers.

## Linux (Debian/Ubuntu)

```bash
sudo apt install build-essential cmake ninja-build ocl-icd-opencl-dev opencl-headers
```

## Windows — MSYS2 MinGW-w64 (recommended)

Install MSYS2 (https://www.msys2.org), then in the **MINGW64** shell:

```bash
pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja \
                   mingw-w64-x86_64-opencl-icd mingw-w64-x86_64-opencl-headers
```

Add `-static` to the CMake C++ flags if you want a portable `.exe` that runs on a GPU box without MSYS2 installed (copy the `.exe` plus any `.cl` kernel file alongside it).

## Windows — MSVC + CUDA Toolkit (alternative)

Install Visual Studio 2022 Build Tools (C++ workload) and the CUDA Toolkit. `find_package(OpenCL)` picks up the Toolkit's `OpenCL.lib` + headers automatically.

---

## KAT harness (`fdcxhash-cl-test/`)

Standalone GPU correctness + speed check for FDCXHash. Build **on the machine with the GPU**.

**Linux / MSYS2 MinGW64:**
```bash
cd fdcxhash-cl-test
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/fdcxhash-cl-test        # .exe on Windows
```

**MSVC:**
```bash
cd fdcxhash-cl-test
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
build/Release/fdcxhash-cl-test.exe
```

It loads `fdcxhash.cl` from the working directory (CMake copies it next to the binary), builds the DAG on the GPU, checks the GPU hash against the CPU `FDCXHash` reference, and prints a hashrate.

## Full miner

The GPU miner (ethminer-based); OpenCL is required, CUDA is optional (NVIDIA-only, higher hashrate). Boost, jsoncpp, CLI11 and ethash are built from source by Hunter into `~/.hunter`; OpenCL comes from the system/driver.

**Linux (Debian/Ubuntu):**

```bash
sudo apt install build-essential cmake ninja-build ocl-icd-opencl-dev opencl-headers
cd src/fdcx-miner
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DUSE_SYS_OPENCL=ON -DETHASHCUDA=OFF -DBINKERN=OFF -DAPICORE=OFF
cmake --build build
```

**Windows (MSYS2 MINGW64 shell):**

```bash
cd src/fdcx-miner
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DUSE_SYS_OPENCL=ON -DETHASHCUDA=OFF -DBINKERN=OFF -DAPICORE=OFF
cmake --build build
```

Add `-DETHASHCUDA=ON` for CUDA. `-DUSE_SYS_OPENCL=ON` links the OpenCL loader + headers from the system/driver instead of building the ICD from source (the runtime is the GPU driver regardless). On **CMake ≥ 4**, prefix both `cmake` calls with `CMAKE_POLICY_VERSION_MINIMUM=3.5` and add `-Wno-deprecated -Wno-dev` — see below.

### Build-env requirements (CMake 4 / GCC 16)

Hunter and its pinned deps predate CMake 4 and GCC 16, so on a current MSYS2/Linux toolchain:

- **CMake ≥ 4:** export `CMAKE_POLICY_VERSION_MINIMUM=3.5` for both the configure and build commands, and add `-Wno-deprecated -Wno-dev` to silence the per-subproject warning flood. Hunter is pinned to `v0.26.11` and Boost to `1.86.0` (top `CMakeLists.txt` + `cmake/Hunter/config.cmake`); do not raise Boost past 1.86 — ethminer's networking uses asio APIs (`io_service`, `address::from_string`, `buffer_cast`, resolver `query`) removed in Boost 1.87.

- **GCC ≥ 16 Boost `duplicate initialization of gcc`:** Boost's `bootstrap` writes a `project-config.jam` that runs `using gcc ;`, colliding with Hunter's own `boost-user.jam`. Patch both Boost build schemes in the unpacked Hunter recipe to delete that file after bootstrap. In `~/.hunter/_Base/Download/Hunter/<ver>/<hash>/Unpacked/cmake/projects/Boost/schemes/`, in **`url_sha1_boost_library.cmake.in`** and **`url_sha1_boost.cmake.in`**, insert after the `${bootstrap_cmd}` line in `CONFIGURE_COMMAND`:

  ```cmake
      COMMAND
      "@CMAKE_COMMAND@" -E rm -f "@HUNTER_PACKAGE_SOURCE_DIR@/project-config.jam"
  ```

  Then clear the cached Boost build so it re-bootstraps with the patch:

  ```bash
  rm -rf ~/.hunter/_Base/*/*/*/Build/Boost build
  ```

  This patch lives in the Hunter cache, not this repo — reapply it on every build box (and if `~/.hunter` is wiped).
