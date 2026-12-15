# fdcxminer

GPU miner for **FDCX** (FearDC) — implements the **FDCXHash** proof-of-work. **OpenCL** only
(NVIDIA, AMD, Apple).

Based on [ethminer](https://github.com/ethereum-mining/ethminer) (the Ethash GPU miner),
reworked from Ethash to FDCXHash and pointed at a Bitcoin-style chain. See
[Credits](#credits--based-on).

> Status: mainnet since 2026-12-06 — mines FDCX blocks solo (`gbt://`) and via pool (`stratum+tls://` or `stratum+tcp://`).
> Under active development.

## Features

* OpenCL mining (NVIDIA, AMD, Apple Silicon)
* On-GPU DAG generation, no DAG files on disk — FDCXHash's seed is fixed, so the dataset is
  built **once at startup** (no epochs)
* Solo mining via Bitcoin `getblocktemplate` (`gbt://`)
* Pool mining via Bitcoin Stratum V1, plain (`stratum+tcp://`) or TLS (`stratum+tls://`)
* OpenCL device selection; multi-pool failover (repeat `-P`)
* Slower and quieter mining with `--cl-usage <percent>`, e.g. on a laptop

## Requirements

* A GPU with **≥ 6 GB VRAM** — the FDCXHash dataset is ~4.83 GB.
* An up-to-date GPU driver, which provides the OpenCL **runtime**.
* Linux (x86_64 or arm64): the release program needs **glibc 2.38** or newer (Ubuntu 24.04, Linux Mint 22, Debian 13
  and later). On an older Linux, build it yourself with the system libraries, see
  [COMPILE.md](COMPILE.md) "Build for your own machine".
* macOS: Apple Silicon with macOS 14 or newer.

## Usage

fdcxminer is a command-line program. For the full option list:

```sh
fdcxminer --help
```

`fdcxminer -H con` lists the connection-URL forms; `-H cl` lists the OpenCL device options.
[USAGE.md](USAGE.md) lists every option with what it does.

```sh
# Pool: mine via FearDC Pool (your fdcx1 address is your pool username)
fdcxminer -G -P stratum+tls://<fdcx1 address>@pool.feardc.net:3331

# Pool without TLS
fdcxminer -G -P stratum+tcp://<fdcx1 address>@pool.feardc.net:3330

# Pool with a worker name (optional .worker suffix labels the rig; payout still
# goes to the address). Use the same address on every rig to pool earnings:
fdcxminer -G -P stratum+tls://<fdcx1 address>.<worker>@pool.feardc.net:3331

# Quieter: the card works half of the time, about half the hashrate
fdcxminer -G --cl-usage 50 -P stratum+tls://<fdcx1 address>@pool.feardc.net:3331

# Solo: mine directly against your own fdcxd node (getblocktemplate)
fdcxminer -G -P gbt://user:pass@127.0.0.1:3328 --wallet <fdcx1 address>

# Testnet: pool and solo
fdcxminer -G -P stratum+tls://<tfdcx1 address>@testnet-pool.feardc.net:13331
fdcxminer -G -P gbt://user:pass@127.0.0.1:13328 --wallet <tfdcx1 address>

# stratum+tls:// checks the pool certificate against the root certificates of the system,
# --tls-noverify takes any certificate (a pool with its own certificate).
```

## Build

See [COMPILE.md](COMPILE.md): release builds for Linux (x86_64, arm64), Windows and macOS with `depends/` on Linux,
and builds for your own machine with system libraries.

## License

Licensed under the [GNU General Public License, Version 3](LICENSE). fdcxminer inherits
ethminer's GPL-3.0 license; every upstream file's copyright and per-file GPL header are retained
unchanged. The fork's copyright and change notice are in [NOTICE.md](NOTICE.md), and
[CHANGELOG.md](CHANGELOG.md) records the fork's changes with upstream ethminer's version history
preserved at the bottom.

## Credits — based on

fdcxminer is a fork of [ethminer](https://github.com/ethereum-mining/ethminer), the actively
maintained Ethash GPU miner, which itself originated from [cpp-ethereum] and built on
[Genoil's fork]. All upstream copyright and the GPL-3.0 license are retained.

Original ethminer maintainers, authors and contributors (alphabetical):

| Name                  | Contact                                                      |
| --------------------- | ----------------------------------------------------------- |
| Andrea Lanfranchi     | [@AndreaLanfranchi](https://github.com/AndreaLanfranchi)    |
| EoD                   | [@EoD](https://github.com/EoD)                              |
| Genoil                | [@Genoil](https://github.com/Genoil)                        |
| goobur                | [@goobur](https://github.com/goobur)                        |
| Marius van der Wijden | [@MariusVanDerWijden](https://github.com/MariusVanDerWijden) |
| Paweł Bylica          | [@chfast](https://github.com/chfast)                        |
| Philipp Andreas       | [@smurfy](https://github.com/smurfy)                        |
| Stefan Oberhumer      | [@StefanOberhumer](https://github.com/StefanOberhumer)      |

[cpp-ethereum]: https://github.com/ethereum/cpp-ethereum
[Genoil's fork]: https://github.com/Genoil/cpp-ethereum
