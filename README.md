# Log-Delta-FPSI

Log-Delta-FPSI: An efficient C++ implementation of Fuzzy PSI protocols, as detailed in our PKC 2027 paper. It provides 16 specialized two-party test drivers for $L_{\infty}$ and $L_p$ metrics.

## Installations

### Required libraries

Our code has been tested on Ubuntu 24.04, with g++ 13.3.0.

To install the required libraries and tools, run the following shell commands:

```bash
# Update the package list
sudo apt-get update

# Install essential development tools and libraries
sudo apt-get install build-essential libomp-dev libtool pkg-config libabsl-dev
sudo apt install gcc g++ git make cmake
```

### Building Vole-PSI

1. Clone the repository:

```bash
git clone https://github.com/kafei-cy/volepsi.git
mkdir -p thirdparty
mv volepsi thirdparty/volepsi
cd thirdparty/volepsi
```

2. Compile and install Vole-PSI:

```bash
python3 build.py -DVOLE_PSI_ENABLE_BOOST=ON -DVOLE_PSI_ENABLE_GMW=ON -DVOLE_PSI_ENABLE_CPSI=OFF -DVOLE_PSI_ENABLE_OPPRF=ON
python3 build.py --install=../libvolepsi
cp out/build/linux/volePSI/config.h ../libvolepsi/include/volePSI/
```

### Building Log-Delta-FPSI

```bash
#in Log-Delta-FPSI
mkdir build
cd build
cmake ..
make -j$(nproc)
```

### Executables

|            Executable             |         Family          |                Meaning                 |
| :-------------------------------: | :---------------------: | :------------------------------------: |
|  `li_apart`       |  $L_{\infty}$ / apart   | Runs all five apart $L_{\infty}$ protocols |
|  `lp_apart`       |      $L_p$ / apart      | Runs all three apart $L_p$ protocols |
|  `li_sep`         | $L_{\infty}$ / separate | Runs all five separate $L_{\infty}$ protocols |
|  `lp_sep`         |    $L_p$ / separate     | Runs all three separate $L_p$ protocols |

## Running The Code

### Test for Log-Delta-FPSI

The test executables use real two-process TCP mode by default. Start role `0` in
the background and then start role `1` with the same parameters. Two-process
mode requires one explicit protocol selector.

For apart $L_{\infty}$ protocols:

```bash
# in Log-Delta-FPSI/build
./li_apart -mm 8 -s 32 -d 2 -delta 256 -proto 1 -r 0 &
./li_apart -mm 8 -s 32 -d 2 -delta 256 -proto 1 -r 1
wait
```

For apart $L_p$ protocols:

```bash
# in Log-Delta-FPSI/build
./lp_apart -mm 8 -s 32 -d 2 -delta 256 -p 2 -proto 1 -r 0 &
./lp_apart -mm 8 -s 32 -d 2 -delta 256 -p 2 -proto 1 -r 1
wait
```

For separate $L_{\infty}$ protocols:

```bash
./li_sep -mm 8 -s 32 -d 2 -delta 256 -proto 1 -r 0 &
./li_sep -mm 8 -s 32 -d 2 -delta 256 -proto 1 -r 1
wait
```

For separate $L_p$ protocols:

```bash
./lp_sep -mm 8 -s 32 -d 2 -delta 256 -p 2 -proto 1 -r 0 &
./lp_sep -mm 8 -s 32 -d 2 -delta 256 -p 2 -proto 1 -r 1
wait
```

Use in-process `makePair` mode only when it is explicitly requested. In this
mode, `-proto 0` can run every protocol in the selected executable:

```bash
./li_apart -mm 8 -s 32 -d 2 -delta 256 -proto 0 -makePair
./lp_apart -mm 8 -s 32 -d 2 -delta 256 -p 2 -proto 0 -makePair
./li_sep -mm 8 -s 32 -d 2 -delta 256 -proto 0 -makePair
./lp_sep -mm 8 -s 32 -d 2 -delta 256 -p 2 -proto 0 -makePair
```

#### Flags

Common flags:

- `-mm`: logarithm of set size, default `8`
- `-m`: explicit set size
- `-s`: planted intersection size, default `32`
- `-d`: dimension, default `2`
- `-delta`: fuzzy threshold, default `256`
- `-proto`: protocol selector; two-process mode requires one protocol, while
  `0` runs all protocols in explicit `-makePair` mode
- `-input`: input mode, `exact`, `fuzzy`, `boundary`, or `mixed`
- `-r`: role `0` or `1` for the default two-process mode
- `-makePair`: explicitly use in-process paired sockets instead of TCP processes

$L_{p}$-only flag:

- `-p`: `p` in the $L_{p}$ metric, default `2`

#### Protocol selectors

Use `-proto 0` with `-makePair` to run all protocols in the selected executable.

For `li_apart` and `li_sep`:

| `-proto` | Protocol |
| :------: | :------- |
| `1` | `opprf+ecs+sspeqt+ps` |
| `2` | `opprf+ecs+ps+peqt` |
| `3` | `opprf+and` |
| `4` | `soprf+ecss` |
| `5` | `soprf+and` |

For `lp_apart` and `lp_sep`:

| `-proto` | Protocol |
| :------: | :------- |
| `1` | `opprf+ecips+ssifmat+ps` |
| `2` | `opprf+ecips+ps+ifmat` |
| `3` | `soprf+ecips` |

### Automated Test Scripts

Make the shell executable once:

```bash
#in Log-Delta-FPSI
chmod +x autoTestShell/run_separate_suite.sh autoTestShell/run_apart_suite.sh
```


#### Run the full separate test

Both automated scripts use two-process mode for every protocol by default.

Default parameter:

- `mm = 8,12,16`
- `d = 2,3,4,6,8,10`
- `delta = 16,32,64,128,256`
- `s = 32`
- `p = 1,2` for $L_p$
- `input = fuzzy`
- `build-dir = ./build`

```bash
#in Log-Delta-FPSI
./autoTestShell/run_separate_suite.sh
```

#### Run the full apart test

```bash
#in Log-Delta-FPSI
./autoTestShell/run_apart_suite.sh --d-list 2,3,4
```

To explicitly run either suite with in-process paired sockets, add
`--make-pair`:

```bash
./autoTestShell/run_separate_suite.sh --make-pair
./autoTestShell/run_apart_suite.sh --d-list 2,3,4 --make-pair
```

#### Run a smaller test

```bash
./autoTestShell/run_separate_suite.sh \
  --nn 8 \
  --d 2 \
  --delta 256 \
  --p-list 1,2 \
  --summary-file build/logs/separate_smoke.tsv
```

The scripts write a combined `.log` and a TSV summary with columns:

```text
family metric executable protocol mm d delta p time_ms comm_MB matches status
```

#### Run multiple values manually

```bash
./autoTestShell/run_apart_suite.sh \
  --mm-list 8,12,16 \
  --d-list 2,3,4 \
  --delta-list 16,32,64,128,256 \
  --p-list 1,2 \
  --log-file build/logs/apart_full.log \
  --summary-file build/logs/apart_full.tsv
```

### WAN Emulation

The benchmarks use local sockets, so Linux `lo` network emulation also affects
the reported running time. To emulate a WAN setting:

```bash
sudo tc qdisc add dev lo root netem delay 40ms rate 400Mbit
```

To restore the default local network:

```bash
sudo tc qdisc del dev lo root
```
