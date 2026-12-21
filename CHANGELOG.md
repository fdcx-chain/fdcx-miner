# Changelog

fdcxminer is ethminer reworked from Ethash to **FDCXHash** (the node's
ASIC-resistant PoW) and pointed at a Bitcoin-style chain, then trimmed to a single-purpose
OpenCL miner. Development is tracked in git until the first tagged release.

Notable changes in **fdcxminer** relative to upstream **ethminer** (© the ethminer authors,
GPL-3.0). This file records what the FDCX fork adds, changes, and removes; upstream ethminer's
own version history is preserved verbatim at the bottom (FDCX forked at v0.19.0).


## [0.21.3] - 2026-12-21

### Changed
- Solo mining (`gbt://`) puts the waiting transactions of the node into its blocks and gets their fees, as the pool does


## [0.21.2] - 2026-12-17

### Changed
- Pool messages are printed as one line without control characters


## [0.21.1] - 2026-12-15

### Added
- TLS: `stratum+tls://` (also `stratum+ssl://`) connects with TLS 1.2 or newer and checks the pool certificate and its name against the root certificates of the system; FearDC Pool takes TLS 1.3 on port 3331
- `--tls-noverify`: takes any certificate of a TLS pool, for a pool with its own certificate
- The start lines and `-V` show the OpenSSL version the miner is built with

### Fixed
- A pool name with IPv6 and IPv4 addresses connects over IPv4 when IPv6 fails
- A GPU done with all nonces of its share of a job gets the job with the next extranonce, instead of searching nonces of another GPU or its own again (duplicate shares on fast GPUs)


## [0.21.0] - 2026-12-12

### Added
- `--cl-usage <percent>`: the card works that share of the time and rests between its runs, for less heat and fan noise
- Library: `fdcxminer_set_usage` does the same, also while mining

### Fixed
- `--cl-low-cpu` on Windows with several GPUs: every GPU sleeps on a timer of its own
- `--cl-low-cpu` hands each run to the card before it sleeps, some drivers started it only after the sleep (RTX 50 without a monitor)


## [0.20.2] - 2026-12-09

### Added
- Windows `libfdcxminer.dll` carries version info (name, version, copyright) like `fdcxminer.exe`

### Fixed
- A single `-P` is retried until the pool answers again instead of quitting after 3 tries, so a pool restart no longer stops miners
- When every pool had its `--farm-retries` without a connection, the wait between attempts grows 1, 2, 4 ... up to 30 seconds
- Solo mining: the warning about template transaction fees comes once per block or fee change, not on every poll
- Several GPUs in one miner search different nonces instead of all the same ones
- Solo mining: two miners paying one address build different blocks (random first extranonce)


## [0.20.1] - 2026-12-08

### Added
- `USAGE.md`: every option with what it does, in the release zips and named by `--help`
- `--help` and `USAGE.md` start with the FDCX pool command
- Linux arm64 release build (`depends` host `aarch64-linux-gnu`)

### Fixed
- `--cl-global-work` sets the work size multiplier again (1 to 1048576)
- `-U` stops with a message that fdcxminer mines with OpenCL only
- `-P` followed by an option or a word that is no URL stops with a message instead of taking it as a pool
- `--cl-devices` with a number that has no card stops with a message; when only built-in graphics were found, the message says so and names `--cl-devices`
- Help texts: `--tstop` pauses and `--tstart` resumes, `--HWMON` default 1, `--wallet` in `--help`, no CUDA, TLS or hash rate report options


## [0.20.0] - 2026-11-25

### Added
- Library form of the miner: `-DMINER_LIBRARY=ON` builds `libfdcxminer` with a C interface (`fdcxminer/libfdcxminer.h`) for programs that mine themselves
- `depends/` as in fdcx-core: release builds for Linux, Windows and macOS on Apple Silicon link only its own static Boost and jsoncpp, built from checked sources
- macOS on Apple Silicon and Apple's OpenCL platform
- `--cl-low-cpu`: low-CPU pacing chosen at start
- **Bitcoin solo client** `FdcxSoloClient` (`libpoolprotocols/getblocktemplate/`):
  `getblocktemplate`/`submitblock` over async JSON-RPC, `gbt://` scheme, `--wallet <FDCX addr>`
  decoded in `FdcxAddress.h` (base58check P2PKH/P2SH + bech32/bech32m, main/test/regtest).
- **Bitcoin stratum client** `FdcxStratumClient` (`libpoolprotocols/stratum/`): Stratum V1 over
  plain TCP (subscribe/authorize/set_difficulty/notify/submit), assembles coinbase + merkle +
  the serialized 80-byte header; connect with `stratum+tcp://<FDCX addr>@<pool>:port`.
- **Cooperative OpenCL kernel** (`search_coop`, 4 threads/hash) — ~22 MH/s on an RTX 4060 Ti.
  Shared solo/stratum helpers in `FdcxUtil.h`.
- **Vendored CLI11** single header (`CLI/CLI.hpp`, MIT) — the command-line parser, no longer a
  fetched dependency.
- **Displays pool `client.show_message` notices** in the console (`FdcxStratumClient` previously
  ignored them) — block-solve broadcasts and the pool's opt-in live earnings estimate ("you: … est ~X
  FDCX/block | paid after 101 confs") now print in light yellow as `<pool> <text>`.

### Changed
- AMD GPUs are listed with their board name
- **PoW: Ethash → FDCXHash.** Host hashing/verify now links FDCXHash from the `fdcx-hash`
  submodule, the same code as the node (single source of truth, no vendored copy); `EpochContext` holds our light cache. The OpenCL kernel
  (`libfdcxhash-cl/kernels/cl/fdcxhash.cl`) was rewritten to FDCXHash with on-GPU DAG generation
  and is GPU-vs-CPU **bit-exact** (KAT). The ~4.83 GB DAG never changes, so it is built **once at
  startup** (no Ethash epochs).
- **Work model widened** from a 32-byte Ethash work-hash to the **80-byte Bitcoin header**;
  boundary = 256-bit target. The GPU filters on the top 64 bits and the host re-hashes with
  `FDCXHash::hash` for the full 256-bit target check before submitting.
- **Rebrand ethminer → fdcxminer** throughout (binary + internals): dirs/targets
  `libethcore`→`libcore`, `libethash-cl`→`libfdcxhash-cl`; class/file `EthashAux`→`MinerAux`;
  kernel `ethash.cl`→`fdcxhash.cl` (generated header `fdcxhash_cl.h`); namespace
  `dev::eth`→`dev::fdcx`; `Eth*` colour macros→`Fdcx*`; `"ethash"` algo strings→`"fdcxhash"`.
- **OpenCL is the only backend, unconditionally** — removed the `FDCX_OPENCL` build option and
  its 18 source guards; the miner always builds the OpenCL path.
- **GPU pacing = back-to-back launches (default).** The OpenCL search loop enqueues each kernel
  immediately after a blocking read of the previous results (the in-order queue is the sync
  point), so the GPU is never idle. This is required on Blackwell / headless (RTX 50-series):
  idle gaps between launches make the driver downclock and expose an OpenCL event-status spin
  that never signals `CL_COMPLETE` on sm_120. The previous adaptive inter-launch sleep also
  ratcheted itself upward (it measured wall-clock time that included its own sleep). Back-to-back
  costs ~1 CPU core. The run flag **`--cl-low-cpu`** gives low-CPU pacing by sleeping ~90% of each
  kernel's *true* GPU time (from `CL_QUEUE_PROFILING` timestamps, not wall-clock, so no ratchet):
  measured ~0.6% CPU at full hashrate on an RTX 4060 Ti, but ~46% hashrate loss on a headless
  RTX 5060 Ti — so Blackwell/headless stays on the default. Removed the old `cl::Event`
  status-spin and the Win32 high-resolution-timer sleep helper from the default path.
- **Build: plain CMake** (C++14). Boost (system/filesystem/thread + Asio), jsoncpp and OpenCL are
  found with `find_package`, from `depends/` for release builds or from the system;
  the `fdcx-hash` submodule builds from the tree.
- **Boost.Asio modernized** to the current API — `io_service`→`io_context`, legacy
  `io_service::strand`/`.wrap()`→`strand<>` + `bind_executor`/`post`, resolver `query`/`iterator`
  →`resolve(host, service)`/`results_type`, `address::from_string`→`make_address`, dropped
  `buffer_cast`, and `deadline_timer`→`steady_timer` (std::chrono). Builds on any **Boost ≥ 1.66**,
  including 1.9x (no upper bound).

### Removed
- **CUDA backend** (`libethash-cuda`) — `nvcc` requires MSVC on Windows, incompatible with the
  MSYS2/GCC toolchain the miner is built with. **CPU backend** (`libethash-cpu`) — never
  FDCXHash-adapted.
- **Ethereum pool clients** `EthStratumClient` + `EthGetworkClient`, replaced by the Bitcoin
  solo/stratum clients above.
- **Reference/scaffolding:** the KawPow fallback base `src/fdcx-miner-kawpow/` and the
  `fdcxhash-cl-test/` KAT harness + standalone `solo_miner.cpp` (their kernel/logic graduated
  into the miner).
- **Prebuilt AMD binary kernels** (`kernels/bin/*.bin`, `kernels/isa/`, its `Makefile`/`README`/
  `LICENSE`) + the CLMiner binary-kernel load path + the `BINKERN` option/`-DBIN_KERN` define +
  the now-dead `noBinary`/`noExit` settings and `--cl-nobin`/`--cl-noexit` flags — all stale
  Ethash that could shadow our `.cl`.
- **D-Bus support** (`ETHDBUS`/`fdcxminer/DBusInt.h` + guards) — unused Linux telemetry.
- **Rig auto-reboot** — the `reboot.bat`/`reboot.sh` spawn hook (`Farm::reboot` / `spawn_file_in_bin_dir`)
  and its `miner_reboot` API method; farm-management cruft we don't use. Dropped the **Boost.Process**
  and **Boost.DLL** dependencies it pulled in.
- **OpenSSL/TLS** dependency, and the Hunter **`ethash`** package (replaced by `fdcx-hash`). Encrypted
  stratum schemes (`stratums://`, `stratum+tls://`, `stratum+ssl://`) are refused with a message instead of
  connecting in plain text; help and README examples use the FDCX pool and ports (`pool.feardc.net:3330`,
  solo 3328, testnet `testnet-pool.feardc.net:13330`).
- **`Eth`/`ETH_`-named identifiers de-branded:** cmake modules `EthCompilerSettings`/
  `EthCheckCXXFlags` → `CompilerSettings`/`CheckCXXFlags` (`eth_add_cxx_*`→`add_cxx_*`); the dead
  `BuildInfo.h.in` (`ETH_PROJECT_VERSION`/`ETH_BUILD_*`) dropped; `Guards.h` `__eth_l`→`__dev_l`.
- **The bundled package manager** — Hunter + the cable CMake toolkit (`cmake/cable/`,
  `cmake/Hunter/`, `HunterGate`, the from-source Boost build and its b2/GCC `project-config.jam`
  patch) and cable's git-stamped build-info. The miner builds with plain CMake; the build-info header is a simple `configure_file` (version + build environment).
- **Dev/CI cruft:** `.bumpversion.cfg` (auto-version tool; we version manually),
  `scripts/testpools.bash` (Ethereum-pool tester carrying third-party donation wallets), and the
  upstream `CODEOWNERS`.
- **Stale/upstream docs & dev config:** the Ethereum-branded `docs/API_DOCUMENTATION.md`;
  `README-ETHMINER.md` and `CHANGELOG-ETHMINER.md` (folded into `README.md` + this file); and the
  unused `.clang-format`/`.clang-tidy`.

### Fixed
- **Blackwell (RTX 50-series / sm_120) — miner was unusable.** On an RTX 5060 Ti the kernel and
  DAG built fine but the search hung after a launch or two (0 h, GPU idle, Ctrl-C spun at 100%
  CPU and never exited). Root cause was the inter-launch pacing leaving the GPU idle (see the
  pacing entry above); the back-to-back rewrite gives a steady **34.5 MH/s** and clean Ctrl-C.
- **Static Windows build.** The `.exe` and the DLL link the MinGW runtime statically
  (`fdcxminer/CMakeLists.txt`), so machines without MSYS2 need only the driver's `OpenCL.dll`.
  Fixed a static-link ordering error: `apicore` now declares its Winsock libraries (`mswsock`,
  `ws2_32`), which the Boost.Asio IOCP acceptor needs, so `APICORE=ON` links under `-static`.
- **Solo mining, blocks 1-16.** The getblocktemplate client writes the coinbase height as the node
  does (`OP_1`…`OP_16` for heights 1-16); the plain number push made those blocks `bad-cb-height`
  now that BIP34 is active from block 1.
- **Solo mining while transactions wait.** Coinbase-only blocks pay the subsidy without the fees of transactions they do not hold, the node refused them as `bad-cb-amount`.
- **Stale shares are not errors.** A share found for the job the pool just replaced shows as yellow `**Stale` and counts as `W`; real refusals stay red `**Rejected` with the pool's reason on the same line.

### Preserved
- **GPL-3.0** license and **every upstream file's GPL header + authorship attribution** stay
  verbatim (the fork stays GPL-3.0); fork provenance lives in `NOTICE.md`, and ethminer's
  authorship + lineage are credited in `README.md`. Generic framework names are kept (`Farm`, `Miner`, `CLMiner`,
  `EpochContext`, `WorkPackage`, `libdevcore`, `libhwmon`, `libpoolprotocols`).

---

## Upstream ethminer changelog (preserved)

The version history below is upstream **ethminer**'s own changelog, kept verbatim for provenance.

## [0.19.0] - 2020-08-03

## [0.18.0] - 2019-07-23

## [0.17.1] - 2019-02-28

- Fixed [[#1843](https://github.com/ethereum-mining/ethminer/pull/1843)]:
  Issue with using latest Nvidia drivers on Windows resolved.

## 0.16.1rc0

### Fixed

- Display interval correction [#1606](https://github.com/ethereum-mining/ethminer/pull/1606)

## 0.16.0rc0

### Fixed

- Eliminated duplicate solutions with stratum2 on difficulty changes.
- Restored proper behavior of `-P` argument to identify workernames and emails

### Added

- Basic API authentication to protect exposure of API port to the internet [#1228](https://github.com/ethereum-mining/ethminer/pull/1228).
- Add `ispaused` information into response of `miner_getstathr` API query [#1232](https://github.com/ethereum-mining/ethminer/pull/1232).
- API responses return "ethminer-" as version prefix. [#1300](https://github.com/ethereum-mining/ethminer/pull/1300).
- Stratum mode autodetection. No need to specify `stratum+tcp` or `stratum1+tcp` or `stratum2+tcp`
- Connection failed due to login errors (wrong address or worker) are marked Unrecoverable and no longer used
- Replaced OpenCL kernel with opensource jawawawa OpenCL kernel
- Added support for jawawawa AMD binary kernels
- AMD auto kernel selection. Try bin first, if not fall back to OpenCL.
- API: New method `miner_setverbosity`. [#1382](https://github.com/ethereum-mining/ethminer/pull/1382).
- Implemented fast job switch algorithm on AMD reducing switch time to 1-2 milliseconds.
- Added localization support for output number formatting.
- Changed the --verbosity option to allow individual enable/disable of logging features.
- Improved hash rate measurement accuracy.

### Removed

- Command line argument `--stratum-email`: any information needed to authenticate on the pool **MUST BE** set using the `-P` argument

## 0.15.0rc1

### Fixed

- Restore the ability to auto-config OpenCL work size [#1225](https://github.com/ethereum-mining/ethminer/pull/1225).
- The API server totally broken fixed [#1227](https://github.com/ethereum-mining/ethminer/pull/1227).


## 0.15.0rc0

### Added

- Add `--tstop` and `--tstart` option preventing GPU overheating [#1146](https://github.com/ethereum-mining/ethminer/pull/1146), [#1159](https://github.com/ethereum-mining/ethminer/pull/1159).
- Added information about ordering CUDA devices in the README.md FAQ [#1162](https://github.com/ethereum-mining/ethminer/pull/1162).

### Fixed

- Reconnecting with mining pool improved [#1135](https://github.com/ethereum-mining/ethminer/pull/1135).
- Stratum nicehash. Avoid recalculating target with every job [#1156](https://github.com/ethereum-mining/ethminer/pull/1156).
- Drop duplicate stratum jobs (pool bug workaround) [#1161](https://github.com/ethereum-mining/ethminer/pull/1161).
- CLI11 command line parsing support added [#1160](https://github.com/ethereum-mining/ethminer/pull/1160).
- Farm mode (get_work): fixed loss of valid shares and increment in stales [#1215](https://github.com/ethereum-mining/ethminer/pull/1215).
- Stratum implementation improvements [#1222](https://github.com/ethereum-mining/ethminer/pull/1222).
- Build fixes & improvements [#1214](https://github.com/ethereum-mining/ethminer/pull/1214).

### Removed

- Disabled Debug configuration for Visual Studio [#69](https://github.com/ethereum-mining/ethminer/issues/69) [#1131](https://github.com/ethereum-mining/ethminer/pull/1131).


[0.19.0]: https://github.com/ethereum-mining/ethminer/releases/tag/v0.19.0
[0.18.0]: https://github.com/ethereum-mining/ethminer/releases/tag/v0.18.0
[0.17.1]: https://github.com/ethereum-mining/ethminer/releases/tag/v0.17.1
