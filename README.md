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
|  `li_apart_opprf_ecs_sspeqt_ps`   |  $L_{\infty}$ / apart   |  $\Pi_{apart}^{opprf+ecs+sspeqt+ps}$   |
|   `li_apart_opprf_ecs_ps_peqt`    |  $L_{\infty}$ / apart   |   $\Pi_{apart}^{opprf+ecs+ps+peqt}$    |
|       `li_apart_opprf_and`        |  $L_{\infty}$ / apart   |       $\Pi_{apart}^{opprf+and}$        |
|       `li_apart_soprf_ecss`       |  $L_{\infty}$ / apart   |       $\Pi_{apart}^{soprf+ecss}$       |
|       `li_apart_soprf_and`        |  $L_{\infty}$ / apart   |       $\Pi_{apart}^{soprf+and}$        |
| `lp_apart_opprf_ecips_ssifmat_ps` |      $L_p$ / apart      | $\Pi_{apart}^{opprf+ecips+ssifmat+ps}$ |
|  `lp_apart_opprf_ecips_ps_ifmat`  |      $L_p$ / apart      |  $\Pi_{apart}^{opprf+ecips+ps+ifmat}$  |
|      `lp_apart_soprf_ecips`       |      $L_p$ / apart      |      $\Pi_{apart}^{soprf+ecips}$       |
|   `li_sep_opprf_ecs_sspeqt_ps`    | $L_{\infty}$ / separate |   $\Pi_{sep}^{opprf+ecs+sspeqt+ps}$    |
|    `li_sep_opprf_ecs_ps_peqt`     | $L_{\infty}$ / separate |    $\Pi_{sep}^{opprf+ecs+ps+peqt}$     |
|        `li_sep_opprf_and`         | $L_{\infty}$ / separate |        $\Pi_{sep}^{opprf+and}$         |
|        `li_sep_soprf_ecss`        | $L_{\infty}$ / separate |        $\Pi_{sep}^{soprf+ecss}$        |
|        `li_sep_soprf_and`         | $L_{\infty}$ / separate |        $\Pi_{sep}^{soprf+and}$         |
|  `lp_sep_opprf_ecips_ssifmat_ps`  |    $L_p$ / separate     |  $\Pi_{sep}^{opprf+ecips+ssifmat+ps}$  |
|   `lp_sep_opprf_ecips_ps_ifmat`   |    $L_p$ / separate     |   $\Pi_{sep}^{opprf+ecips+ps+ifmat}$   |
|       `lp_sep_soprf_ecips`        |    $L_p$ / separate     |       $\Pi_{sep}^{soprf+ecips}$        |

## Running The Code

### Test for Log-Delta-FPSI

For $L_{\infty}$ protocols:

```bash
#in Log-Delta-FPSI/build
./<executable> -r 0 -mm 8 -s 32 -d 2 -delta 256 & ./<executable> -r 1 -mm 8 -s 32 -d 2 -delta 256
```

For $L_{p}$ protocols:

```bash
#in Log-Delta-FPSI/build
./<executable> -r 0 -mm 8 -s 32 -d 2 -delta 256 -p 2 & ./<executable> -r 1 -mm 8 -s 32 -d 2 -delta 256 -p 2
```

#### Per-executable examples

```bash
# Li / apart
./li_apart_opprf_ecs_sspeqt_ps -r 0 -mm 8 -s 32 -d 2 -delta 256 & ./li_apart_opprf_ecs_sspeqt_ps -r 1 -mm 8 -s 32 -d 2 -delta 256
./li_apart_opprf_ecs_ps_peqt   -r 0 -mm 8 -s 32 -d 2 -delta 256 & ./li_apart_opprf_ecs_ps_peqt   -r 1 -mm 8 -s 32 -d 2 -delta 256
./li_apart_opprf_and           -r 0 -mm 8 -s 32 -d 2 -delta 256 & ./li_apart_opprf_and           -r 1 -mm 8 -s 32 -d 2 -delta 256
./li_apart_soprf_ecss          -r 0 -mm 8 -s 32 -d 2 -delta 256 & ./li_apart_soprf_ecss          -r 1 -mm 8 -s 32 -d 2 -delta 256
./li_apart_soprf_and           -r 0 -mm 8 -s 32 -d 2 -delta 256 & ./li_apart_soprf_and           -r 1 -mm 8 -s 32 -d 2 -delta 256

# Lp / apart
./lp_apart_opprf_ecips_ssifmat_ps -r 0 -mm 8 -s 32 -d 2 -delta 256 -p 2 & ./lp_apart_opprf_ecips_ssifmat_ps -r 1 -mm 8 -s 32 -d 2 -delta 256 -p 2
./lp_apart_opprf_ecips_ps_ifmat   -r 0 -mm 8 -s 32 -d 2 -delta 256 -p 2 & ./lp_apart_opprf_ecips_ps_ifmat   -r 1 -mm 8 -s 32 -d 2 -delta 256 -p 2
./lp_apart_soprf_ecips            -r 0 -mm 8 -s 32 -d 2 -delta 256 -p 2 & ./lp_apart_soprf_ecips            -r 1 -mm 8 -s 32 -d 2 -delta 256 -p 2

# Li / separate
./li_sep_opprf_ecs_sspeqt_ps -r 0 -mm 8 -s 32 -d 2 -delta 256 & ./li_sep_opprf_ecs_sspeqt_ps -r 1 -mm 8 -s 32 -d 2 -delta 256
./li_sep_opprf_ecs_ps_peqt   -r 0 -mm 8 -s 32 -d 2 -delta 256 & ./li_sep_opprf_ecs_ps_peqt   -r 1 -mm 8 -s 32 -d 2 -delta 256
./li_sep_opprf_and           -r 0 -mm 8 -s 32 -d 2 -delta 256 & ./li_sep_opprf_and           -r 1 -mm 8 -s 32 -d 2 -delta 256
./li_sep_soprf_ecss          -r 0 -mm 8 -s 32 -d 2 -delta 256 & ./li_sep_soprf_ecss          -r 1 -mm 8 -s 32 -d 2 -delta 256
./li_sep_soprf_and           -r 0 -mm 8 -s 32 -d 2 -delta 256 & ./li_sep_soprf_and           -r 1 -mm 8 -s 32 -d 2 -delta 256

# Lp / separate
./lp_sep_opprf_ecips_ssifmat_ps -r 0 -mm 8 -s 32 -d 2 -delta 256 -p 2 & ./lp_sep_opprf_ecips_ssifmat_ps -r 1 -mm 8 -s 32 -d 2 -delta 256 -p 2
./lp_sep_opprf_ecips_ps_ifmat   -r 0 -mm 8 -s 32 -d 2 -delta 256 -p 2 & ./lp_sep_opprf_ecips_ps_ifmat   -r 1 -mm 8 -s 32 -d 2 -delta 256 -p 2
./lp_sep_soprf_ecips            -r 0 -mm 8 -s 32 -d 2 -delta 256 -p 2 & ./lp_sep_soprf_ecips            -r 1 -mm 8 -s 32 -d 2 -delta 256 -p 2
```

#### Flags

Common flags:

- `-r`: party index, `0` or `1`
- `-mm`: logarithm of set size, default `8`
- `-m`: explicit set size
- `-s`: planted intersection size, default `32`
- `-d`: dimension, default `2`
- `-delta`: fuzzy threshold, default `256`

$L_{p}$-only flag:

- `-p`: `p` in the $L_{p}$ metric, default `2`

### Automated Test Script

Make the shell executable once:

```bash
#in Log-Delta-FPSI
chmod +x autoTestShell/run_protocol_suite.sh
```

#### List supported groups and executables

```bash
#in Log-Delta-FPSI
./autoTestShell/run_protocol_suite.sh --list
```

#### Run all 16 executables

Default parameter:

- `mm = 8,12,16`
- `d = 2`
- `delta = 256`
- `s = 32`
- `p = 2`
- `build-dir = ./build`

```bash
#in Log-Delta-FPSI
./autoTestShell/run_protocol_suite.sh --group all
```

#### Run only one group

```bash
#in Log-Delta-FPSI
./autoTestShell/run_protocol_suite.sh --group li-apart
./autoTestShell/run_protocol_suite.sh --group li-sep
./autoTestShell/run_protocol_suite.sh --group lp-apart
./autoTestShell/run_protocol_suite.sh --group lp-sep
```

#### Run a single executable

```bash
./autoTestShell/run_protocol_suite.sh \
  --protocol lp_apart_soprf_ecips \
  --mm 12 \
  --d 2 \
  --delta 256 \
  --p 2 \
  --log-file build/logs/lp_apart_soprf_ecips.log
```

#### Run multiple values for `mm`, `d`, `delta`, and `p`

```bash
./autoTestShell/run_protocol_suite.sh \
  --group lp-apart \
  --mm-list 8,12,16 \
  --d-list 2,3,4 \
  --delta-list 16,32,64,128,256 \
  --p-list 1,2 \
  --log-file build/logs/lp-apart.log
```

#### Combined log output

The script writes all progress and receiver-side output into one combined log file, and you can specify the log file name yourself.

```bash
./autoTestShell/run_protocol_suite.sh --group all --log-file build/logs/all_tests.log
```
