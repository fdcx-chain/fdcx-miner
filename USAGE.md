# fdcxminer usage

```
fdcxminer [OPTIONS] -P <connection> [-P <connection> ...]
```

fdcxminer mines on every OpenCL graphics card it finds, except graphics built into the
processor. Give it one connection with `-P` and it runs until you stop it with Ctrl+C.

## Start

```sh
# FearDC Pool: your FDCX address is your user name, payouts go to it
fdcxminer -G -P stratum+tls://<fdcx1 address>@pool.feardc.net:3331

# pool, with a name for this rig (shown on the pool's address page)
fdcxminer -G -P stratum+tls://<fdcx1 address>.<rig name>@pool.feardc.net:3331

# solo: against your own fdcxd, each block you find pays to --wallet
fdcxminer -G -P gbt://<rpc user>:<rpc password>@127.0.0.1:3328 --wallet <fdcx1 address>

# testnet: pool and solo
fdcxminer -G -P stratum+tls://<tfdcx1 address>@testnet-pool.feardc.net:13331
fdcxminer -G -P gbt://<rpc user>:<rpc password>@127.0.0.1:13328 --wallet <tfdcx1 address>

# quieter: the card works half of the time, about half the hash rate
fdcxminer -G --cl-usage 50 -P stratum+tls://<fdcx1 address>@pool.feardc.net:3331

# speed test without any connection
fdcxminer -G -Z 0
```

Every rig can use the same address: the pool adds them up and pays the address.

## Connection

| Option | What it does |
| --- | --- |
| `-P, --pool <url>` | Where to mine, the URL right after `-P` (other options go before `-P` or after the URL). `stratum+tls://<address>[.<rig>]@<host>:<port>` for a pool with TLS (`stratum+tcp://` without), `gbt://<user>:<password>@<host>:<port>` for solo against your own node. TLS checks the pool certificate against the root certificates of the system. More `-P` are fail-over connections, tried in order; `-P exit` as the last one stops the miner instead of starting over. |
| `--wallet <address>` | Solo (`gbt://`) only: the FDCX address the block reward pays to. |
| `--failover-timeout <minutes>` | Go back to the first `-P` after this many minutes on a fail-over one. Default 0: stay. |
| `--farm-retries <n>` | Reconnects to the same connection before the next `-P`. Default 3. When every `-P` had its retries without a connection, the miner keeps trying and waits 1, 2, 4 ... up to 30 seconds between attempts; a single `-P` is never given up (pool restart, network break). |
| `--retry-delay <seconds>` | Wait before each reconnect. Default 0. |
| `--work-timeout <seconds>` | Drop the connection when no new work comes for this long, 180 to 99999. Default 180. |
| `--tls-noverify` | Take any certificate of a `stratum+tls://` pool. Only for a pool with its own certificate you trust: anyone between you and the pool can read and change the connection then. |
| `--response-timeout <seconds>` | Drop the connection when the pool does not answer a message for this long, 2 to 999. Default 2. |
| `--farm-recheck <ms>` | Solo only: how often to ask the node for new work. Default 500. |

A user, rig name or password with any of `. : @ # ?` in it must be URL-encoded (`.` is `%2e`,
`:` is `%3a`, `@` is `%40`, `#` is `%23`, `?` is `%3f`). `fdcxminer -H con` shows more.

## Graphics cards

| Option | What it does |
| --- | --- |
| `--list-devices` | List the cards with their numbers and memory, then quit. |
| `--cl-devices <n> [<n> ...]` | Mine only on these cards, numbers from `--list-devices`, e.g. `--cl-devices 0 2`. Without it built-in graphics are skipped, as they share memory with the processor; named here they mine too. A number with no card stops the miner. |
| `--cl-local-work <64\|128\|256>` | Work group size of the kernel. Default 128. |
| `--cl-global-work <n>` | Work items per kernel run are this times `--cl-local-work`, 1 to 1048576. Default 65536. |
| `--cl-low-cpu` | Sleep while the card works instead of waiting on it: about 6% of one processor core instead of a whole core, the hash rate can drop a little. |
| `--cl-usage <percent>` | Share of the time the card works, 10 to 100. Default 100. Below that the card rests after each run: `--cl-usage 50` is about half the hash rate, with less heat and fan noise, e.g. on a laptop. A card that lowers its clock while it rests gives a little less. Goes together with `--cl-low-cpu`. |
| `-L, --dag-load-mode <0\|1>` | Each card builds the 4.83 GB dataset on itself at start: 0 all cards at the same time, 1 one card after another. Default 0. |
| `-G, --opencl` | Use OpenCL cards only; it is the only kind fdcxminer has, so it changes nothing. There is no CUDA: `-U` stops with a message, NVIDIA cards mine through OpenCL. |

## Temperature

| Option | What it does |
| --- | --- |
| `--HWMON <0\|1\|2>` | Card monitoring in the status line: 0 none, 1 temperature and fan, 2 also power. Default 1. |
| `--tstop <°C>` | Pause a card when it reaches this temperature, 30 to 100. Default: never. |
| `--tstart <°C>` | Resume a paused card when it is down to this temperature; must be lower than `--tstop`. Default 40. |

## Output

| Option | What it does |
| --- | --- |
| `--display-interval <seconds>` | How often the status line is printed, 1 to 1800. Default 5. |
| `-v, --verbosity <n>` | More lines, add the numbers: 1 every message with the pool, 2 every solution of each card. Default 0. |
| `--nocolor` | No colors (or set the environment variable `NO_COLOR`). |
| `--syslog` | No time and colors at the start of lines, for system logs (or set `SYSLOG`). |
| `--stdout` | Write to standard output instead of standard error. |

## Other

| Option | What it does |
| --- | --- |
| `-Z, --simulation <block>` / `-M, --benchmark <block>` | Speed test on a made-up job, no `-P` needed. |
| `--exit` | Quit on the first mining error instead of going on. |
| `--noeval` | Send solutions without checking them on the processor first: slightly faster, but a card that computes wrong (too much overclock) is not noticed. |
| `--ergodicity <0\|1\|2>` | When a new nonce range is picked: 0 once at start, 1 on every connection, 2 on every job. Default 0. |
| `-h, --help` | Short help. |
| `-H, --help-ext <con\|test\|cl\|misc\|env>` | Longer help on one part. |
| `-V, --version` | Version, then quit. |
