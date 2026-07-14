# Log-Delta-FPSI

Log-Delta-FPSI: An efficient C++ implementation of Fuzzy PSI protocols, featuring 16 specialized two-party test drivers for $L_{\infty}$ and $L_p$ metrics.

## Installations

### Required libraries

Our code has been tested on Ubuntu 22.04, with g++ 11.4.0.

To install the required libraries and tools, run the following shell commands:

```bash
# Update the package list
sudo apt-get update

# Install essential development tools and libraries
sudo apt-get install build-essential libssl-dev libomp-dev libtool
sudo apt install gcc g++ git make cmake

# Install OpenSSL for this project
# Download the latest OpenSSL from the website
git clone https://github.com/openssl/openssl.git
cd openssl/

# To support curve25519, modify crypto/ec/curve25519.c line 211: remove "static",
# then build and install:
./Configure no-shared enable-ec_nistp_64_gcc_128 no-ssl2 no-ssl3 no-comp --prefix=/usr/local/openssl
make depend
sudo make install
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
python3 build.py -DVOLE_PSI_ENABLE_BOOST=ON -DVOLE_PSI_ENABLE_GMW=ON -DVOLE_PSI_ENABLE_CPSI=OFF -DVOLE_PSI_ENABLE_OPPRF=OFF
python3 build.py --install=../libvolepsi
cp out/build/linux/volePSI/config.h ../libvolepsi/include/volePSI/
```

### Linking Vole-PSI

Vole-PSI can be linked via cmake in our CMakeLists.txt, just change the path to thirdparty/libvolepsi.

```bash
find_package(volePSI REQUIRED HINTS "/path/to/thirdparty/libvolepsi")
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
|  `soprf_test`     |          sOPRF          | Component correctness test |
|  `prefix_invariant` |        Prefix        | Checks sparse/full prefix predicates |

## Running The Code

### Test for Log-Delta-FPSI

For apart $L_{\infty}$ protocols:

```bash
#in Log-Delta-FPSI/build
./li_apart -mm 8 -s 32 -d 2 -delta 256
```

For apart $L_p$ protocols:

```bash
#in Log-Delta-FPSI/build
./lp_apart -mm 8 -s 32 -d 2 -delta 256 -p 2
```

For separate $L_{\infty}$ protocols:

```bash
./li_sep -mm 8 -s 32 -d 2 -delta 256
```

For separate $L_p$ protocols:

```bash
./lp_sep -mm 8 -s 32 -d 2 -delta 256 -p 2
```

#### Flags

Common flags:

- `-mm`: logarithm of set size, default `8`
- `-m`: explicit set size
- `-s`: planted intersection size, default `32`
- `-d`: dimension, default `2`
- `-delta`: fuzzy threshold, default `256`
- `-proto`: protocol selector, `0` runs all protocols in the selected family
- `-input`: input mode, `exact`, `fuzzy`, `boundary`, or `mixed`

$L_{p}$-only flag:

- `-p`: `p` in the $L_{p}$ metric, default `2`

### Automated Test Scripts

Make the shell executable once:

```bash
#in Log-Delta-FPSI
chmod +x autoTestShell/run_separate_suite.sh autoTestShell/run_apart_suite.sh
```

See `docs/protocol_tests.md` for protocol ids, input modes, and recommended regression commands.

#### Run the full separate sweep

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

#### Run the full apart sweep

```bash
#in Log-Delta-FPSI
./autoTestShell/run_apart_suite.sh
```

#### Run a smaller sweep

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
  --d-list 2,3,4,6,8,10 \
  --delta-list 16,32,64,128,256 \
  --p-list 1,2 \
  --log-file build/logs/apart_full.log \
  --summary-file build/logs/apart_full.tsv
```
