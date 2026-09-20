# fdcxminer

GPU miner for **FDCX** (FearDC) — implements the **FDCXHash** proof-of-work. **OpenCL** (NVIDIA + AMD); CUDA was dropped (nvcc needs MSVC on Windows, not our MSYS2/GCC toolchain).

Forked from [ethminer](https://github.com/ethereum-mining/ethminer) and adapted from Ethash to FDCXHash.

> Status: testnet — mines FDCX blocks solo (`gbt://`) and via pool (`stratum+tcp://`). Under active development.

## Run

```bash
fdcxminer -P gbt://user:pass@127.0.0.1:13328 --wallet <FDCX address>   # solo
fdcxminer -P stratum+tcp://<FDCX address>@<pool host>:13330            # pool
```

## Build

See [COMPILE.md](COMPILE.md) for the Linux and Windows toolchains and steps.

## License

GPL-3.0, inherited from ethminer — see [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md) for the fork's copyright and change notice. The upstream project's docs are preserved as [README-ETHMINER.md](README-ETHMINER.md) and [CHANGELOG-ETHMINER.md](CHANGELOG-ETHMINER.md).
