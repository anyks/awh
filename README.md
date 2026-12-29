[![ANYKS - Web Hub](https://raw.githubusercontent.com/anyks/awh/main/img/banner.jpg)](https://anyks.com)

# ANYKS - Web Hub (AWH) C++

[![LicenseRef-AWH-1.0](https://img.shields.io/badge/license-AWH%201.0-blue.svg)](LICENSE)

## Project goals and features

### Implemented proxy
| PROXY       | RFC  |
|-------------|------|
| **HTTP(S)** | 7230 |
| **Socks5**  | 1928 |

### Supported compressors
| Compressor  | Block  | Stream |
|-------------|--------|--------|
| **LZ4**     |  ✅    |  ✅    |
| **LZMA**    |  ✅    |  ✅    |
| **ZSTD**    |  ✅    |  ✅    |
| **GZIP**    |  ✅    |  ✅    |
| **ZLIB**    |  ✅    |  ✅    |
| **BZIP2**   |  ✅    |  ✅    |
| **BROTLI**  |  ✅    |  ✅    |
| **LIZARD**  |  ✅    |  ✅    |
| **SNAPPY**  |  ✅    |  ❌    |
| **DEFLATE** |  ✅    |  ✅    |
| **DENSITY** |  ✅    |  ❌    |

### Implemented protocols
| PROTOCOL                   | RFC  |
|----------------------------|------|
| **HTTP/1.1**               | 9112 |
| **HTTP/2**                 | 9113 |
| **HTTP/3**                 | 9114 |
| **QUIC**                   | 9000 |
| **Websocket**              | 6455 |
| **WebSockets with HTTP/2** | 8441 |
| **WebSockets with HTTP/3** | 9220 |
| **DNS**                    | 1035 |
| **DNS over TLS (DoT)**     | 7858 |
| **DNS over HTTPS (DoH)**   | 8484 |

### Implemented HTTP authentications
| Name       | Description |
|------------|-------------|
| **HMAC**   | A cryptographic mechanism for verifying the integrity and authenticity of data that uses a combination of a cryptographic hash function and a secret key. It verifies that a message has not been altered during transmission or storage, and that it was sent by a trusted source. |
| **BASIC**  | A simple method for verifying user authentication when accessing web resources using the HTTP protocol. When using this method, the client (e.g., a browser) transmits the username and password to the server in the header of each HTTP request. |
| **DIGEST** | An authentication method used in the HTTP protocol to verify user identity. Its key advantage over the simpler Basic Authentication is that the password is not transmitted over the network in cleartext, but is replaced with a cryptographic hash (digest). |
| **BEARER** | A common method of securing APIs involves the client passing a special token to the server, which then verifies its validity to decide whether to grant access to the resource. The name reflects the concept: access is granted to the person who "bears" the token. |

### Implemented codecs
| Name       | Description                     |
|------------|---------------------------------|
| **INI**    | Initialization Container        |
| **CEF**    | Common Event Format             |
| **CSV**    | Comma-Separated Values          |
| **ABC**    | ANYKS Binary Container          |
| **XML**    | eXtensible Markup Language      |
| **JSON**   | JavaScript Object Notation      |
| **YAML**   | YAML Ain't Markup Language      |
| **TOML**   | Tom’s Obvious, Minimal Language |
| **Syslog** | System Log Container            |

### Supported operating systems
| OS                | Engine      | CPU            |
|-------------------|-------------|----------------|
| **iOS**           | kqueue      | ARM64          |
| **macOS**         | kqueue      | x86_64 / ARM64 |
| **FreeBSD 12.0+** | kqueue      | AMD64 / ARM64  |
| **OpenBSD**       | kqueue      | AMD64 / ARM64  |
| **NetBSD**        | kqueue      | AMD64 / ARM64  |
| **DragonFly BSD** | kqueue      | x86_64         |
| **Android**       | epoll       | ARM64          |
| **Linux**         | epoll       | AMD64 / ARM64  |
| **Linux**         | io_uring    | AMD64 / ARM64  |
| **Solaris 11.4**  | event ports | x86_64         |
| **OpenIndiana**   | event ports | x86_64         |
| **Windows**       | IOCP        | AMD64 / ARM64  |

> **FreeBSD 12.0 is the minimum.** On FreeBSD the kqueue engine always compiles its SCTP
> support, which relies on the association-change flag `SCTP_ASSOC_SUPPORTS_INTERLEAVING`
> and the modern notification API; those definitions appear in FreeBSD 12.0. Older
> releases are not targeted.

### Supported tunnel devices

Which kind of tunnel device is created on which operating system, and how.

| OS                        | TUN (raw IP, L3)                       | TAP (Ethernet frames, L2)         | GIF  | GRE  |
|---------------------------|----------------------------------------|-----------------------------------|------|------|
| **macOS / iOS**           | `utun` via `PF_SYSTEM` control socket  | `/dev/tapN` — third party driver  |  ✅  |  ✅  |
| **FreeBSD / DragonFly**   | `/dev/tun` cloning device              | `/dev/tap` cloning device         |  ✅  |  ✅  |
| **NetBSD / OpenBSD**      | `/dev/tunN` probed one by one          | `/dev/tapN` probed one by one     |  ✅  |  ✅  |
| **Linux / Android**       | `/dev/net/tun`, `IFF_TUN`              | `/dev/net/tun`, `IFF_TAP`         |  ❌  |  ✅  |
| **Solaris / OpenIndiana** | `/dev/net/<name>`, created beforehand  | same device, same call            |  ❌  |  ❌  |
| **Windows**               | Wintun, falls back to tap-windows6     | tap-windows6 only                 |  ❌  |  ❌  |

**Notes worth knowing before you use them:**

* **macOS has no TAP device in the stock system.** `/dev/tapN` appears only when a third party driver
  (`tuntaposx` and the like) is installed, so TAP there is an option, not a given.
* **FreeBSD and DragonFly clone**: opening `/dev/tun` hands out a free unit on its own. NetBSD and
  OpenBSD have no cloning device at all, so a free unit is found by opening `/dev/tun0`, `/dev/tun1`
  and so on until one of them gives in.
* **Solaris and illumos have no tunnel devices of their own.** A data link is created beforehand by the
  machine administrator (see *Prepare a tunnel device* below) and the module only opens it. The link
  carries **L2 frames in both cases** — these systems do not split L3 from L2 the way BSD does — so
  building and stripping the frame header, and answering address resolution, is on the engine. The same
  holds on top of `tap-windows6` on MS Windows.
* **Windows carries no driver of its own.** Neither `wintun.dll` nor the OpenVPN driver ships with the
  framework; the user installs one. A missing Wintun is an ordinary state, not a failure — the module
  moves on to `tap-windows6`, and only when neither is present does it refuse. L2 frames are carried by
  `tap-windows6` alone; L3 packets are carried by both, and Wintun is preferred, its exchange going
  through a ring in memory shared with the driver, without entering the kernel per packet.
* **`GIF` on Linux is refused by the kernel**: the device is created by `RTM_NEWLINK` with the driver
  name as its kind, and Linux knows no kind called `gif` — it uses `sit` and `ip6tnl` for the same
  encapsulations. The same holds for `WLAN`: a wireless device is not created that way on Linux at all.
  Asking for either gets `Unknown device type` from the kernel and no device is made — measured on
  kernels 6.1 and 6.12. `GRE` is a valid kind there and works.
* **Solaris and illumos refuse `GIF` and `GRE`** outright, and MS Windows creates TUN and TAP only.

## Requirements

| Name | Description |
|------|-------------|
| [LZ4](https://lz4.org) | A lossless data compression algorithm whose primary goal is to ensure the highest possible speed for both compression and decompression. It belongs to the LZ77 (Lempel-Ziv) family of methods and operates on byte streams. It was developed by French programmer Yann Collet in 2011. |
| [Zlib](http://www.zlib.net) | A free, cross-platform library for data compression and decompression. It implements the DEFLATE algorithm, which combines two methods: run-length encoding (LZ77) and Huffman coding. The library is widely used in various software products, operating systems, and embedded systems. |
| [BZip2](http://www.bzip.org) | A free, open-source command-line data compression utility. It implements an algorithm that combines the Burrows-Wheeler block-sorting transform with Huffman coding. |
| [Brotli](https://brotli.org) | An open-source lossless data compression algorithm developed by Google. It is designed specifically to speed up web page loading by reducing the size of text resources such as HTML, CSS, JavaScript, JSON, and others. |
| [Snappy](https://github.com/google/snappy) | A library for fast data compression and decompression developed by Google. Its key feature is its focus on high speed (compression and decompression) rather than achieving the highest possible compression ratio. |
| [Lizard](https://github.com/inikep/lizard/tree/lizard) | Lizard library is based on frequently used LZ4 library by Yann Collet but the Lizard compression format is not compatible with LZ4. Lizard library is provided as open-source software using BSD 2-Clause license. The high compression/decompression speed is achieved without any SSE and AVX extensions. |
| [Density](https://github.com/k0dai/density) | Superfast compression library. DENSITY is a free C99, open-source, BSD licensed compression library. It is focused on high-speed compression, at the best ratio possible. All three of DENSITY’s algorithms are currently at the pareto frontier of compression speed vs ratio (cf. here for an independent benchmark). |
| [ZStandart](https://github.com/facebook/zstd) | A lossless data compression algorithm developed since 2015 by Yann Collet with support from Facebook. The goal is to achieve compression ratios comparable to or superior to the classic deflate algorithm (implemented in Zip, gzip, and others), while achieving higher compression and decompression speeds. |
| [Lempel–Ziv–Markov](https://github.com/hunter-packages/lzma) | A lossless data compression algorithm developed by Igor Pavlov between 1996 and 1998 as part of the 7-Zip archiver project. |
| [BoringSSL](https://boringssl.googlesource.com/boringssl) | An open-source cryptographic library, a fork of the OpenSSL project maintained by Google. It was created specifically for Google's internal needs: to ensure strong security, simplify the codebase, and speed up development by removing deprecated and unsupported features. |

## Build tools

The build needs CMake, Git, a C++17 compiler and **GNU Make** — the build scripts call
`gmake` on the BSD systems, where the system `make` is a different program. Unit tests
additionally need **GoogleTest**; without it CMake stops with an explicit error instead of
silently producing no tests.

### NetBSD

```bash
$ sudo pkgin install git cmake gmake googletest
```

> On NetBSD the packages live under `/usr/pkg`, which is not among the paths CMake searches
> by default — the build adds it on its own, no configuration needed.

> On aarch64 the vendored BoringSSL has no runtime CPU feature detection for NetBSD, so the
> build turns it off (`OPENSSL_STATIC_ARMCAP`) and takes the features from the compiler
> instead: NEON is always present on ARMv8, the crypto extensions follow `-march`.

### FreeBSD

```bash
$ sudo pkg install git cmake gmake googletest
```

### OpenBSD

```bash
$ doas pkg_add git cmake gmake googletest
```

> On OpenBSD the C runtime calls its allocator directly, by an internal name, so symbol
> substitution never reaches those calls. Defining the internal names hands them over to
> us as well, but only under static linking — in a shared `libc` they are already bound
> inside it. Build with `-DCMAKE_BUILD_ALLOCATOR_OPENBSD_FULL=YES` and link your program
> with `-static`. Details are in `include/alloc/README.md`.

### Linux

```bash
$ sudo dnf install git cmake gcc-c++ gtest-devel gmock-devel      # Fedora, RHEL
$ sudo apt install git cmake g++ libgtest-dev libgmock-dev        # Debian, Ubuntu
```

> Here the system `make` already is GNU Make, so `gmake` is not needed.

> The command above was verified on Fedora 42 aarch64; the Debian one lists the packages
> that carry the same libraries and has not been run on a stand.

### OpenWRT

For OpenWRT we ship a **prebuilt library**, and that is the way we recommend. The steps
below are for those who want to build AWH from the sources on the device itself. They were
run on OpenWRT 25.12.5, x86-64, kernel 6.12, GCC 14.3.0, musl.

OpenWRT is a Linux, but it is not an ordinary one, and three of its traits change the
preparation. None of them is a fault of the distribution: all three follow from its aim of
fitting into a router.

**First: the shared libraries from `apk` cannot be linked against.** To save space OpenWRT
strips the section header table off them entirely (`readelf -h` shows
`Number of section headers: 0`). At run time they load fine — the program headers are
enough for that — but the linker answers `error adding symbols: file in wrong format`.
There are no `-dev` packages carrying headers either. So `apk` serves for ready-made
programs, while **every library you build against has to be taken as sources**.

**Second: several tools taken for granted are absent.** Install what is missing:

```bash
$ apk add bash make git-http coreutils-install coreutils-realpath patch perl python3 pkgconf
$ ln -sf /usr/bin/pkgconf /usr/bin/pkg-config
$ printf '#!/bin/sh\ngrep -c ^processor /proc/cpuinfo\n' > /usr/bin/nproc && chmod +x /usr/bin/nproc
```

BusyBox stands in for the GNU tools, and for most of them it is enough — but not for all.
`bash` is needed because `sh/build_third_party.sh` runs under it, `git-http` adds the HTTPS
support that the base `git` package leaves out, `install` and `realpath` are called by the
dependency scripts to lay out what they have built, and `pkg-config` is named `pkgconf`
there. Install them in one go rather than meeting them one at a time: each of them stops
the dependency build where it is missing.

> `nproc` is absent as well, and its absence does not break anything: the build has a guard
> that falls back to a single job. It does finish that way, only slowly — the shim above
> lets an eight-core device use all eight.

> Absent as well, and harmless: `nohup` (a backgrounded job silently fails to start — use a
> plain `&` with a redirect), `whereis` (only the clang lookup uses it, and the fallback to
> `gcc` is the right answer here anyway), `libtool` (only the macOS framework build needs
> it), `od` and `sftp-server` — without the last one `scp` does not work at all, so copy
> files by a stream instead: `ssh device 'cat > /path' < file`.

**Third: CMake and GoogleTest are not in the repositories.** Build CMake from its own
sources first, in the usual way:

```bash
$ ./bootstrap --parallel=8 -- -DCMAKE_USE_OPENSSL=OFF && make -j8 && make install
```

GoogleTest comes after it, and it is worth building **with** that fresh CMake rather than
by hand: the unit tests ask for the `GTest::gmock` target, and a hand-made `libgtest.a`
carries neither GoogleMock nor the package files that define those targets.

```bash
$ cmake -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_GMOCK=ON ..
$ make -j8 && make install
```

> The CMake `bootstrap` stops with `-lrt: No such file`. This is a trait of musl rather
> than of CMake: `librt`, `libpthread`, `libdl` and `libm` are built into `libc` there and
> no separate archives exist, while the build recipes ask for them anyway. Empty stubs
> settle it: `ar rcs /usr/lib/librt.a` and the same for the other three names.

**SCTP.** AWH links `libsctp` on Linux unconditionally, and `include/net/net.hpp` includes
`netinet/sctp.h` directly, so the library has to be present. The kernel carries SCTP, and
the packages exist:

```bash
$ apk add kmod-sctp libsctp sctp-tools
```

The shared `libsctp` that comes with them cannot be linked against, by the first trait
above, so build a static one from the sources of the same version. There are no autotools
on the device, but they are not needed — the header needs no substitutions and the eight
library sources compile directly:

```bash
$ wget https://github.com/sctp/lksctp-tools/archive/refs/tags/v1.0.21.tar.gz
$ tar xzf v1.0.21.tar.gz && cd lksctp-tools-1.0.21
$ cp src/include/netinet/sctp.h.in /usr/include/netinet/sctp.h
$ cd src/lib && echo "#define HAVE_ATTRIBUTE_SYMVER 0" > config.h
$ gcc -c -O2 -fPIC -I../include -I. *.c && ar rcs /usr/lib/libsctp.a *.o
```

> Remove the shared `/usr/lib/libsctp.so` afterwards, or the linker picks it instead of the
> static archive and fails on the wrong format again.

## To build and launch the project

### To clone the project

```bash
$ git clone --recursive https://gitflic.ru/project/anyks/awh.git
```

### Activate SCTP only (FreeBSD / Linux)

#### FreeBSD

```bash
$ sudo kldload sctp
```

#### Linux (ALT)

```bash
$ sudo apt-get install liblksctp-devel
$ sudo modprobe sctp
$ sudo sysctl -w net.sctp.auth_enable=1
```

#### Linux (Ubuntu)

```bash
$ sudo apt install libsctp-dev
$ sudo modprobe sctp
$ sudo sysctl -w net.sctp.auth_enable=1
```

#### Linux (Fedora)

```bash
$ sudo yum install lksctp-tools-devel
$ sudo modprobe sctp
$ sudo sysctl -w net.sctp.auth_enable=1
```

#### Linux (openSUSE)

```bash
$ sudo zypper install lksctp-tools-devel
$ sudo modprobe sctp
$ sudo sysctl -w net.sctp.auth_enable=1
```

#### Linux (Arch/Omarchy)

```bash
$ sudo pacman -S lksctp-tools
$ sudo modprobe sctp
$ sudo sysctl -w net.sctp.auth_enable=1
```

### Prepare a tunnel device (Sun Solaris / illumos)

These systems have no `/dev/tun` or `/dev/tap` device: a tunnel is an ordinary
data link, and creating one is an administrative step performed once, outside the
application. Prepare the device beforehand and pass its name to the interface.

```bash
$ sudo dladm create-etherstub awhstub0
$ sudo dladm create-vnic -l awhstub0 awhtun0
$ sudo dladm create-vnic -l awhstub0 awhtun1
```

Two links are needed, not one. The framework opens the first of them and reads the
raw frames off it, so no IP address may live there — the address belongs on the
second link, and the kernel routes through that one. The etherstub carries the
frames between the two.

On illumos a VNIC also filters by its own address by default, and the frames of its
neighbour never reach the reader; the filtering has to be switched off on the link
the framework opens.

```bash
$ sudo dladm set-linkprop -p promisc-filtered=off awhtun0
```

The framework then opens the prepared device by name and exchanges frames over a
plain descriptor. Removing the device is administrative as well, because the system
ships no declarations for it.

```bash
$ sudo dladm delete-vnic awhtun0
$ sudo dladm delete-vnic awhtun1
$ sudo dladm delete-etherstub awhstub0
```

### Prepare a tunnel driver (MS Windows)

Neither tunnel driver ships with the framework: both are installed by the user.
Two are supported, and they are different devices, not two names for one.

* **tap-windows6** — the driver of OpenVPN. It carries **link-layer frames** and is
  installed together with OpenVPN, or on its own from the OpenVPN distribution.
* **Wintun** — a ring in shared memory. It carries **network-layer packets** and
  creates its own device when the application asks for one. It ships as a single
  `wintun.dll`, downloaded from the WireGuard site.

By default the driver is chosen automatically: Wintun when `wintun.dll` can be
loaded, tap-windows6 otherwise. The choice can be made explicit — the tunnel samples
take `--driver auto|wintun|tap`, and the engine takes `setDriver()`.

**`wintun.dll` must sit next to the executable that loads it**, or in `System32`,
and nowhere else: the framework loads it with `LOAD_LIBRARY_SEARCH_APPLICATION_DIR |
LOAD_LIBRARY_SEARCH_SYSTEM32`, so neither the current directory nor `PATH` is
searched. That holds for unit tests as much as for applications: a test exercising
Wintun needs the library beside the **test** binary, not beside the samples.

Creating a tunnel device requires administrator rights on this system.

Incoming ICMP is dropped by the Windows firewall by default, which makes a tunnel
look one-way — the packets arrive and are written to the device, yet nothing answers.
Allow it once:

```
netsh advfirewall firewall add rule name="AWH ICMP" protocol=icmpv4:8,any dir=in action=allow
```

```bash
$ cd ./sh/certificates
$ ./generate.sh example.com
```

### Bring up a tunnel pair

Two properties of a working pair look exactly like a broken one. Both were measured on
a Windows (Wintun) to FreeBSD pair, 5140 octets each way.

**The MTU of the tunnel must be smaller than the MTU of the network underneath it.**
Left equal — 1500 over 1500 — a packet above the limit is fragmented twice: once by the
host onto the device, and again by the network under the UDP wrapper. The first fragment
is lost and only the tail arrives: a 2000-octet ping reached the far side as 548 octets,
with no head at all. Anything up to 1472 (+28 = 1500) passed, anything above it did not.
Give the tunnel 1400 on both ends and 5140 octets pass in both directions.

**The mediator cannot speak first.** A ping *from the server* to the client is answered
by nothing, and the log says what is wrong:

```
Прочитано из посредника: ID=0
Ошибка отправки в сервер: ID=0
```

The zero in place of an identifier means the client has no session yet: the mediator
matches a packet to a session by its source, so until the client has spoken once there
is nobody to send to. Let a single exchange go *from the client* and the reverse
direction works immediately. This is by design, not a fault — a server behind a mediator
answers, it does not initiate.

### Build third party

```bash
$ ./sh/build_third_party.sh
```

> On MS Windows this serves the MinGW build. For Microsoft Visual Studio there is a
> standalone counterpart that needs no MSYS2 — `bat\build_third_party.bat`, see
> [Build on Windows [Visual Studio]](#build-on-windows-visual-studio).

### Build documentation

```bash
$ mkdir ./build
$ cd ./build

$ cmake ..

# Build documentation for Russian and English language
$ cmake --build . --target doc

# Build documentation for Russian language
$ cmake --build . --target doc-ru

# Build documentation for English language
$ cmake --build . --target doc-en

# Or

$ make doc
```
> Result in ./docs/html/index.html

### Build macOS framework

```bash
$ cmake -B build -DCMAKE_BUILD_TYPE=Release

$ cd build && cmake --build . --target framework

# Or

$ cd build && make framework
```
> Result in ./build/dist/awh.framework

### Build on macOS, Linux, FreeBSD or Solaris without Unit-tests

```bash
$ mkdir ./build
$ cd ./build

$ cmake \
 -DCMAKE_BUILD_TYPE=Release \
 -DCMAKE_SHARED_BUILD_LIB=YES \
 ..

$ make
```

### Build on macOS, Linux, FreeBSD or Solaris with Unit-tests

```bash
$ mkdir ./build
$ cd ./build

$ cmake \
 -G Ninja \
 -DCMAKE_BUILD_TESTS=YES \
 -DCMAKE_BUILD_TYPE=Release \
 ..

$ make
```

### Build unit tests with sanitizers

```bash
$ mkdir ./build-sanitize
$ cd ./build-sanitize

$ cmake \
 -DCMAKE_BUILD_TESTS=YES \
 -DCMAKE_BUILD_SANITIZE=YES \
 -DCMAKE_BUILD_COVERAGE=NO \
 -DCMAKE_BUILD_NET_TESTS=NO \
 -DCMAKE_BUILD_TYPE=Debug \
 ..

$ make
```

Sanitizers are enabled for the test library and every unit test binary at once.
Use a separate build directory: object files built with and without sanitizers
are not interchangeable. On macOS the built-in allocator drops its symbol
interposition automatically under a sanitizer — AddressSanitizer replaces the
allocator itself, and a second replacement makes it blind. The set of sanitizers is chosen by `CMAKE_BUILD_SANITIZE_LIST`
(`address,undefined` by default; `thread` is incompatible with `address` and is
enabled separately).

### Unit tests can be disabled in groups

```bash
# Disabling unit test building for SYS modules
$ cmake \
 -DCMAKE_BUILD_TESTS=YES \
 -DCMAKE_BUILD_SYS_TESTS=NO \
 ..

# Disabling unit test building for NET modules
$ cmake \
 -DCMAKE_BUILD_TESTS=YES \
 -DCMAKE_BUILD_NET_TESTS=NO \
 ..
```

### You can disable the compilation of specific unit tests.

#### Disabling specific unit tests for the SYS group

```bash
# We indicate that there is no need to compile tests for working with the OS module.
$ cmake \
 -DCMAKE_BUILD_TESTS=YES \
 -DCMAKE_BUILD_SYS_OS_TEST=NO \
 ..

# We indicate that there is no need to compile tests for working with the NET module.
$ cmake \
 -DCMAKE_BUILD_TESTS=YES \
 -DCMAKE_BUILD_SYS_FMK_TEST=NO \
 ..

# We indicate that there is no need to compile tests for working with the LOG module.
$ cmake \
 -DCMAKE_BUILD_TESTS=YES \
 -DCMAKE_BUILD_SYS_LOG_TEST=NO \
 ..

# We indicate that there is no need to compile tests for working with the REG module.
$ cmake \
 -DCMAKE_BUILD_TESTS=YES \
 -DCMAKE_BUILD_SYS_REG_TEST=NO \
 ..

# We indicate that there is no need to compile tests for working with the QUEUE module.
$ cmake \
 -DCMAKE_BUILD_TESTS=YES \
 -DCMAKE_BUILD_SYS_QUEUE_TEST=NO \
 ..

# We indicate that there is no need to compile tests for working with the BUFFER module.
$ cmake \
 -DCMAKE_BUILD_TESTS=YES \
 -DCMAKE_BUILD_SYS_BUFFER_TEST=NO \
 ..

# We indicate that there is no need to compile tests for working with the CHRONO module.
$ cmake \
 -DCMAKE_BUILD_TESTS=YES \
 -DCMAKE_BUILD_SYS_CHRONO_TEST=NO \
 ..

# We indicate that there is no need to compile tests for working with the THREADPOOL module.
$ cmake \
 -DCMAKE_BUILD_TESTS=YES \
 -DCMAKE_BUILD_SYS_THREADPOOL_TEST=NO \
 ..
```

#### Disabling specific unit tests for the NET group

```bash
# We indicate that there is no need to compile tests for working with the ADDR module.
$ cmake \
 -DCMAKE_BUILD_TESTS=YES \
 -DCMAKE_BUILD_NET_ADDR_TEST=NO \
 ..

# We indicate that there is no need to compile tests for working with the NWT module.
$ cmake \
 -DCMAKE_BUILD_TESTS=YES \
 -DCMAKE_BUILD_NET_NWT_TEST=NO \
 ..

# We indicate that there is no need to compile tests for working with the FDS module.
$ cmake \
 -DCMAKE_BUILD_TESTS=YES \
 -DCMAKE_BUILD_NET_FDS_TEST=NO \
 ..

# We indicate that there is no need to compile tests for working with the ETH module.
$ cmake \
 -DCMAKE_BUILD_TESTS=YES \
 -DCMAKE_BUILD_NET_ETH_TEST=NO \
 ..

# We indicate that there is no need to compile tests for working with the IO module.
$ cmake \
 -DCMAKE_BUILD_TESTS=YES \
 -DCMAKE_BUILD_NET_IO_TEST=NO \
 ..
```

#### Running unittest, benchmark and coverage statistic on Linux

> **Unit tests must be started from the `build` directory.** Several network
> tests open certificates, keys and payload samples by paths relative to the
> current directory: there is no way to pass those paths into the tests so that
> they resolve from any working directory. Started from anywhere else, such a
> test hangs waiting for a file it will never open — this is the launch
> directory, not a defect in the test.

> The `${DEPEND_LIBRARY}` dependency is linked **only in the debug build**. The
> release build repacks `libawh.a` so that it statically contains the whole
> content of that library, and nothing but `libawh.a` is needed to link against
> a release build. The repacker is single-threaded and slow by design: it has to
> unpack and repack a large number of object files without letting them
> overwrite each other.

```bash
# Assume we in build folder
$ lcov --capture --initial --directory . --output-file awh_base.info

# Running unit tests
$ unit-tests/sys
$ unit-tests/net

# Running benchmark
#$ benchmark/awh_BENCHMARK

# Collect coverage statistic, should be executed after UNITTEST
$ gcovr -r ../ -e ../unit-tests/ -e ../contrib/ -e ../sample/ -e ../submodules/ -e ../third_party/ -e ../benchmark/ -e ../experience/ -e /usr/include/

# Create html report with lcov 
$ lcov --capture --directory . --output-file awh_test.info
$ lcov --add-tracefile awh_base.info --add-tracefile awh_test.info -o awh.info
$ lcov --remove awh.info '*/unit-tests/*' '/usr/include/*' '*/contrib/*' '*/benchmark/*' '*/sample/*' '*/submodules/*' '*/third_party/*' '*/experience/*' -o awh_filtered.info
$ genhtml -o report awh_filtered.info
```

### Build on Windows [MSYS2 MinGW]

#### Development environment configuration
- [GIT](https://git-scm.com)
- [Perl](https://strawberryperl.com)
- [Python](https://www.python.org/downloads/windows)
- [MSYS2](https://www.msys2.org)
- [CMAKE](https://cmake.org/download)

> **Ninja instead of Make.** Where `ninja` is installed it builds the same tree
> noticeably faster — it hands out jobs as they become ready rather than layer by layer.
> It is not required: install it with `pacman -S mingw-w64-x86_64-ninja`
> (`mingw-w64-clang-aarch64-ninja` in the CLANGARM64 terminal) and pass `-G Ninja` in
> place of `-G "MSYS Makefiles"` in the commands below. `sh/build_third_party.sh` and
> `sh/dist/windows_make_installer.sh` need no flag at all — they look for `ninja`
> themselves and say which build tool they took.

#### Assembly is done in MSYS2 - MINGW64 terminal (x86_64)

```bash
$ pacman -Syuu
$ pacman -S make
$ pacman -S cmake
$ pacman -S curl
$ pacman -S wget
$ pacman -S mc
$ pacman -S gdb
$ pacman -S bash
$ pacman -S unzip
$ pacman -S clang
$ pacman -S git
$ pacman -S autoconf
$ pacman -S --needed base-devel mingw-w64-x86_64-toolchain
$ pacman -S mingw-w64-x86_64-dlfcn
```

#### Project build

**Pin the toolchain on `PATH` first — before the dependencies and before CMake.**
This step is **not optional** on any Windows stand (x86_64 and ARM64 alike):
a fresh MSYS2 terminal, and especially a non-interactive ssh shell, puts
`/usr/bin` first or leaves the flavour directory off `PATH` entirely, so
`c++` resolves to the MSYS (Cygwin) compiler — or `grep`/`awk` are missing
altogether. That compiler's binaries cannot compile a Windows target at all:
CMake dies in its compiler check (code=127, mangled `C:msys64...` path in
the Ninja rule), or, if it gets past that, in the Windows headers
(`WSACMSGHDR` and friends stay undeclared because that compiler defines no
`_WIN32`). Without the pin nothing on Windows builds — this is the single
most common cause of a failed first build. `sh/build_third_party.sh` pins
the toolchain itself for its own run, but a plain interactive shell does
not, and the pin must already be in effect for the `cmake` configure below:

```bash
$ export PATH=/mingw64/bin:$PATH
$ hash -r
$ which cmake c++ ninja        # all three must resolve under /mingw64/bin
$ c++ -dumpmachine             # must print x86_64-w64-mingw32, not *-pc-cygwin
```

Then build the dependencies (once, from the tree root):

```bash
$ git submodule update --init --recursive --jobs 1
$ ./sh/build_third_party.sh
```

Build with an explicit generator. Without `-G`, CMake picks Ninja here, so
`make` finds no Makefile — build with `cmake --build .`, not `make`.
Clean the build directory itself (`rm -rf build`), never `rm -rf *` inside
it: the glob skips dotfiles, so `.ninja_deps`/`.ninja_log` survive from the
previous configure and Ninja fails the generate step with
`failed recompaction: Permission denied`.

```bash
$ mkdir ./build
$ cd ./build

$ cmake \
 -G "Ninja" \
 -DCMAKE_BUILD_TYPE=Release \
 -DCMAKE_SYSTEM_NAME=Windows \
 -DCMAKE_SHARED_BUILD_LIB=YES \
 ..

$ cmake --build .
```

#### Assembly is done in MSYS2 - CLANGARM64 terminal (ARM64)

```bash
$ pacman -Syu
$ pacman -S make
$ pacman -S cmake
$ pacman -S curl
$ pacman -S wget
$ pacman -S mc
$ pacman -S gdbm
$ pacman -S bash
$ pacman -S unzip
$ pacman -S clang
$ pacman -S git
$ pacman -S autoconf
```

#### Project build

**Pin the toolchain on `PATH` first — before the dependencies and before CMake.**
This step is **not optional** on any Windows stand (x86_64 and ARM64 alike):
a fresh MSYS2 terminal, and especially a non-interactive ssh shell, puts
`/usr/bin` first or leaves the flavour directory off `PATH` entirely, so
`c++` resolves to the MSYS (Cygwin) compiler — or `grep`/`awk` are missing
altogether. That compiler's binaries cannot compile a Windows target at all:
CMake dies in its compiler check (code=127, mangled `C:msys64...` path in
the Ninja rule), or, if it gets past that, in the Windows headers
(`WSACMSGHDR` and friends stay undeclared because that compiler defines no
`_WIN32`). Without the pin nothing on Windows builds — this is the single
most common cause of a failed first build. `sh/build_third_party.sh` pins
the toolchain itself for its own run, but a plain interactive shell does
not, and the pin must already be in effect for the `cmake` configure below.
On the Windows 11 ARM64 stand CLANGARM64 is the only working flavour —
`/mingw64` does not exist there at all:

```bash
$ export PATH=/clangarm64/bin:$PATH
$ hash -r
$ which cmake c++ ninja        # all three must resolve under /clangarm64/bin
$ c++ -dumpmachine             # must print aarch64-w64-windows-gnu, not *-pc-cygwin
```

On that stand the build tree lives on **drive E:** (`E:\` = `/e` in MSYS2):
drive C: has no room for a build and must not be used for one. Work from a
checkout on E: (or point the build directory there) — e.g. clone under
`/e/`, then `mkdir ./build` there as below.

Then build the dependencies (once, from the tree root):

```bash
$ git submodule update --init --recursive --jobs 1
$ ./sh/build_third_party.sh
```

Build with an explicit generator. Without `-G`, CMake picks Ninja here, so
`make` finds no Makefile — build with `cmake --build .`, not `make`.
Clean the build directory itself (`rm -rf build`), never `rm -rf *` inside
it: the glob skips dotfiles, so `.ninja_deps`/`.ninja_log` survive from the
previous configure and Ninja fails the generate step with
`failed recompaction: Permission denied`.

```bash
$ mkdir ./build
$ cd ./build

$ cmake \
 -G "Ninja" \
 -DCMAKE_BUILD_TYPE=Release \
 -DCMAKE_SYSTEM_NAME=Windows \
 -DCMAKE_SHARED_BUILD_LIB=YES \
 ..

$ cmake --build .
```

### Build on Windows [Visual Studio]

MSYS2 takes no part in this path. Visual Studio is located through `vswhere`, CMake and
Ninja are taken from its own installation, and the dependency archives are merged by
`lib.exe`. The two toolchains are **not interchangeable** — MinGW and MSVC produce
incompatible binaries, and some dependencies decide the fate of their own headers at build
time (`zlib` settles `unistd.h` that way). The builds are therefore kept apart: the MinGW
one goes to `third_party`, the Visual Studio one to `third_party-msvc`, and neither
disturbs the other.

Verified on Windows 11 ARM64, Visual Studio 2022 Community, toolset 14.43.

#### Development environment configuration

| Means | Necessarily | For what |
|---|---|---|
| [Visual Studio](https://visualstudio.microsoft.com) 2019 or newer | required | the "Desktop development with C++" workload |
| [GIT](https://git-scm.com) | optional | needed only to move the dependency sources onto the versions named in `Requirements.txt` — a tree taken as an archive builds without it |
| CMake, Ninja | optional | taken from the Visual Studio installation when none are in `PATH` |
| "C++ Clang tools for Windows" | optional | the accelerated parts of BoringSSL, see below |

#### Build third party

```bat
> git submodule update --init --recursive
> bat\build_third_party.bat
```

That single command finds the toolset, brings up its environment and builds all ten
dependencies. Their versions, the order and the very composition of the build come from
`Requirements.txt` in the root of the tree — **the same file that governs the MinGW
build**; there is no need to edit the scripts to change a version.

```bat
> bat\build_third_party.bat --rebuild  build afresh, disregarding the marks
> bat\build_third_party.bat --clean    remove what has been built
> bat\build_third_party.bat zlib       build a single dependency
```

> The instruction set is asked of the system itself rather than of the environment
> variables: under x86-64 emulation those answer about the emulation and not about the
> machine, and the build would silently go to x64 on an ARM64 machine. To name it by hand:
> `set AWH_ARCH=x64`.

#### Project build

One command, from any shell — plain PowerShell included. The script locates
Visual Studio through `vswhere`, brings its environment up inside its own
process and puts the Visual Studio Ninja first on `PATH`, so the compiler
CMake picks is `cl.exe` and the dependencies it looks for are the MSVC ones
in `third_party-msvc`:

```bat
> bat\build_msvc.bat                    Release + static (default)
> bat\build_msvc.bat --debug            Debug + static
> bat\build_msvc.bat --release --shared Release + DLL
> bat\build_msvc.bat --debug --shared   Debug + DLL
> bat\build_msvc.bat --clean            remove the build directory
> bat\build_msvc.bat --tests            + unit tests (googletest required)
> bat\build_msvc.bat --samples          + samples
```

The build-type flag (`--debug`/`--release`), the linkage flag
(`--static`/`--shared`) and the `--tests`/`--samples` flags are independent
and may appear in any order. Unit tests need googletest: without it the
configure stops with a hint where to get it (MSYS2:
`pacman -S mingw-w64-x86_64-gtest`); samples need nothing external. It
recreates `build\` from scratch every run, so a cache written by another
compiler can never poison the configure.

Dependencies of the matching kind are built for you if they are missing:
Release goes to `third_party-msvc`, Debug to `third_party-msvc-debug` — the two
kinds carry different runtime libraries (`/MD` against `/MDd`), and the linker
refuses an archive of one kind inside a project of the other (LNK2038). To build
them by hand: `bat\build_third_party.bat` for Release,
`bat\build_third_party.bat --debug` for Debug.

Why the script exists: without the developer environment in the same
process, `cmake` finds whatever compiler happens to be first on `PATH`
(on this machine that was Strawberry GCC), and the configure then goes
looking for MinGW dependencies in `third_party` instead of the MSVC ones
in `third_party-msvc` — it fails at `DEPEND_LIBRARY` having never seen
MSVC at all. And the MSYS2 `ninja.exe` on `PATH` breaks CMake's compiler
check with mangled paths (`C:msys64...: command not found`, code=127).

#### Build as a shared library (DLL)

```bat
> bat\build_msvc.bat --shared
```

This yields `awh.dll` together with the import library beside it, which is what a consuming
program links against — nothing else has to be defined on its side, and the DLL has to sit
where the program can find it at run time.

> The list of exported symbols is collected from the object files, not marked up in the
> code. Marking a **class** for export makes MSVC instantiate every implicit member of it at
> once, the copy assignment included — and a class holding a non-copyable field (a vector of
> unique pointers, say) cannot have one. The build then fails on a deleted function inside
> the toolset headers, pointing at a class that no line of code ever copies.

> A static build proves less than it looks: there is no linking in it at all, so a missing
> dependency shows up only when something is actually linked — a shared library or a
> consuming program.

#### What you should know

**Without `clang-cl` the accelerated parts of BoringSSL are turned off.** They are written
in the GNU assembly dialect, which the MSVC assembler does not read, while `armasm64` from
the same installation accepts only its own. The library still works, it merely encrypts
more slowly. The build says so every time it happens; install the "C++ Clang tools for
Windows" component and they turn themselves back on.

**The unit-test suite is built and run under MinGW.** The Visual Studio path builds the
library itself; GoogleTest is not part of it.

### Make installation packages

#### Build PKG package for macOS

```bash
# Build installation package
$ ./sh/dist/macos_make_installer.sh
```

#### Build EXE installator for MS Windows

```bash
# Build installation package
$ ./sh/dist/windows_make_installer.sh
```

#### Build P5P package for Solaris

```bash
# Build installation package
$ ./sh/dist/solaris_make_installer.sh

# Install AWH library
$ sudo pkg install -g awh_X.X.X-1_i86pc.p5p awh

# Registering installed components
$ sudo postinstall-awh
```

#### Build TAR.GZ package for FreeBSD

```bash
# Build installation package
$ ./sh/dist/freebsd_make_tar.sh

# Install AWH library
$ sudo tar -xzvf awh_X.X.X_FreeBSD_amd64.tar.gz -C /
```

#### Build DEB package for Linux (Astra, Ubuntu, Debian, Deepin)

```bash
# Build installation package
$ ./sh/dist/linux_make_deb.sh

# Install AWH library
sudo dpkg -i awh_X.X.X-X~X_amd64.deb
```

#### Build RPM package for Linux (ALT, RedOS, Fedora, openSUSE, CentOS, RedHat)

```bash
# Build installation package
$ ./sh/dist/linux_make_rpm.sh

# Install AWH library
sudo rpm -i glb-X.X.X-X.X_amd64.rpm
```

### Example include AWH in your project

#### Example c++ project

```c++
// main.cpp
// cmake -DCMAKE_SHARED_LIB_AWH=YES ..
#include <iostream>
#include <awh/sys/macro/lib.hpp>

int main(){
    std::cout << "AWH Version: " << AWH_VERSION << std::endl;
    return 0;
}
```

#### Example cmake project

```cmake
cmake_minimum_required(VERSION 3.16)

project(my_app LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)

find_package(AWH REQUIRED)

if (AWH_FOUND)
    message(STATUS "AWH found: " ${AWH_LIBRARY} " " ${AWH_LIBRARY_DLL} " " ${AWH_INCLUDE_DIR})
else (AWH_FOUND)
    message(FATAL_ERROR "AWH not found")
endif (AWH_FOUND)

add_executable(my_app main.cpp)

target_link_libraries(my_app PRIVATE ${AWH_LIBRARY})
```

#### Example project build for macOS, Linux, FreeBSD or Solaris

```bash
$ mkdir ./build
$ cd ./build

$ cmake \
 -DCMAKE_BUILD_TYPE=Release \
 -DCMAKE_SHARED_LIB_AWH=YES \
 ..

$ cmake --build .
```

#### Example project build for MS Windows

```bash
$ mkdir ./build
$ cd ./build

$ cmake \
 -G "Ninja" \
 -DCMAKE_BUILD_TYPE=Release \
 -DCMAKE_SYSTEM_NAME=Windows \
 -DCMAKE_SHARED_LIB_AWH=YES \
 ..

$ cmake --build .
```

---

### Example client

The complete catalog of samples with every command-line option and usage
examples is in [sample/README.md](sample/README.md).

`awh::client::HttpProxy` supports HTTP/1.1, HTTP/2 and HTTP/3 in CONNECT
and FORWARD modes. The client samples in `sample/client/http/proxy` run against
the corresponding server samples:

```bash
$ ./client-http-connect proxy-host proxy-port target-host target-port user password [ca-file]
$ ./client-http-forward proxy-host proxy-port target-host target-port user password [ca-file]
$ ./client-http2-connect proxy-host proxy-port target-host target-port user password [ca-file]
$ ./client-http2-forward proxy-host proxy-port target-host target-port user password [ca-file]
$ ./client-http3-connect proxy-host proxy-port target-host target-port user password [ca-file]
$ ./client-http3-forward proxy-host proxy-port target-host target-port user password [ca-file]
```

HTTP/2 and HTTP/3 use TLS and ALPN `h2` and `h3`; the optional CA file defaults
to `../sh/certificates/ca.pem`. Pass credentials as command-line arguments and
do not store them in files.

The CONNECT samples also raise TLS to the target host on top of the established
tunnel, so the application request travels encrypted end to end:

```bash
$ ./client-http-connect-tls proxy-host proxy-port target-host target-port user password [ca-file]
$ ./client-http2-connect-tls proxy-host proxy-port target-host target-port user password [ca-file]
$ ./client-http3-connect-tls proxy-host proxy-port target-host target-port user password [ca-file]
```

These three use ALPN `http/1.1` and the host name verification against the
target host; the CA file is the same optional argument and defaults to
`../sh/certificates/ca.pem`.

---

### DNS resolver (UDP, DoT, DoH)

`awh::unit::dns_t` resolves `A`, `AAAA`, `CNAME`, `MX`, `TXT`, `NS`, `SOA`,
`PTR` and `ANY` records. UDP is the default transport, so existing code keeps
its behaviour unchanged. `setProtocol()` switches the same resolver, cache,
queue, round-robin pool and retry logic to DNS over TLS (RFC 7858) or DNS over
HTTPS over HTTP/2 (RFC 8484):

```c++
awh::unit::dns_t dns(awh::event::family_t::IPV4);
dns.setTargetPort(853);
dns.setServers(awh::event::family_t::IPV4, {"77.88.8.8"});
dns.setServerName("common.dot.dns.yandex.net");
dns.init(awh::event::family_t::IPV4, 1);
dns.setProtocol(awh::unit::dns_t::protocol_t::DOT);
```

The connection address is always taken from `setServers()` (IPv4 or IPv6
literal, no bootstrap resolution of the server name). `setServerName()` sets
SNI and the certificate verification name for DoT and the `:authority`/SNI
for DoH. `setPath()` sets the DoH HTTP resource path (default `/dns-query`).
Certificate verification is always enabled against the system trust store or
a file passed to `setCAFile()`; there is no silent fallback to UDP on errors —
failures are reported through `error`/`failure` callbacks.

DoH uses `protocol_t::DOH`, port 443, `POST /dns-query` with
`content-type`/`accept: application/dns-message` and HTTP/2; the connection is
reused for sequential questions. DoT uses `protocol_t::DOT`, port 853 and
RFC 7858 two-byte length framing.

TLS handshake masking is optional and off by default for both DoT and DoH:

```c++
dns.setGrease(true);
dns.setCertificateCompression({
	awh::compressor::method_t::ZLIB,
	awh::compressor::method_t::BROTLI,
	awh::compressor::method_t::ZSTD
});
dns.setOCSPStapling(true);
dns.setECH(echConfigList);
```

- `setGrease(true)` adds GREASE values (RFC 8701) to ClientHello.
- `setCertificateCompression()` announces RFC 8879 certificate compression
  algorithms; an empty list disables compression.
- `setOCSPStapling(true)` requests `status_request` and verifies the stapled
  OCSP response.
- `setECH()` takes the serialized ECHConfigList wire bytes from the DNS HTTPS
  record (TYPE65, `ech` SvcParam) published for the resolver host name. The
  resolver does not fetch the HTTPS record itself: the caller obtains the
  `ech` value from DNS and passes it; an empty vector disables ECH, and an
  invalid list is reported through `error`/`failure`. Yandex DoT/DoH
  endpoints (`common.dot.dns.yandex.net`) publish no HTTPS record with an
  `ech` parameter, so ECH needs a provider that publishes one; GREASE,
  certificate compression and OCSP work with Yandex.

Yandex checkpoints (`77.88.8.8:853` for DoT, `77.88.8.8:443` for DoH, SNI
`common.dot.dns.yandex.net`) and IPv6 `2a02:6b8::feed:0ff`,
`2a02:6b8:0:1::feed:0ff` are demonstrated by the dedicated samples:

```bash
$ ./unit-dot --server 77.88.8.8 --server-name common.dot.dns.yandex.net --domain ya.ru --record A --grease --compress --ocsp
$ ./unit-doh --server 77.88.8.8 --server-name common.dot.dns.yandex.net --path /dns-query --domain ya.ru --record A --grease --compress --ocsp
$ ./unit-dot --server 2a02:6b8::feed:0ff --record AAAA
$ ./unit-doh --server 2a02:6b8::feed:0ff --record AAAA
```

Both samples accept `--server`, `--port`, `--server-name`, `--ca`, `--domain`,
`--record`, `--grease`, `--compress [zlib,brotli,zstd]`, `--ocsp` and
`--ech-file FILE` (serialized ECHConfigList); `unit-doh` also accepts `--path`.

The existing client samples gained the same resolver settings without changing
their UDP defaults: `client-awh` accepts `--dns-server` (single address),
`client-web-curl` and `client-websocket-binance` accept `--dns` (comma-separated
list); all three accept `--dns-protocol udp|dot|doh`, `--dns-port`,
`--dns-server-name`, `--dns-path`, `--dns-ca`, `--dns-grease`, `--dns-compress`,
`--dns-ocsp` and `--dns-ech-file`. For `dot` and `doh` the server name defaults
to `common.dot.dns.yandex.net`, matching the default Yandex DNS servers, so
`--dns-protocol doh --dns-grease` works without extra options:

```bash
$ ./client-awh https://anyks.com --sync --dns-protocol dot --dns-server 77.88.8.8 --dns-port 853 --dns-server-name common.dot.dns.yandex.net --dns-grease --dns-compress=zlib --dns-ocsp
$ ./client-web-curl --dns-protocol doh --dns 77.88.8.8 --dns-port 443 --dns-server-name common.dot.dns.yandex.net --dns-grease --dns-compress=zlib --dns-ocsp https://anyks.com
$ ./client-websocket-binance --dns-protocol doh --dns 77.88.8.8 --dns-server-name common.dot.dns.yandex.net --limit 1
```

---

### Transport selection (TCP and SCTP)

The proxy facades run over a stream transport. TCP is the default; SCTP in the
`SOCK_STREAM` one-to-one style is available as an additional transport and is
selected when the facade is initialised:

```c++
proxy.init(awh::event::family_t::IPV4, awh::event::type_t::STREAM, awh::event::protocol_t::SCTP);
```

The server facades `awh::server::HttpProxy` and `awh::server::Socks5` open their
outgoing connections to the target nodes over a TCP stream by default;
`targetTransport()` sets the socket type and the protocol of those connections
exactly as the application passes them:

```c++
proxy.targetTransport(awh::event::type_t::STREAM, awh::event::protocol_t::SCTP);
```

SCTP runs only where the operating system carries it natively: Linux, FreeBSD,
Solaris and illumos, and one-to-one associations on NetBSD, OpenBSD and
DragonFly. macOS and MS Windows have no native SCTP and refuse such a transport.

Ready-made samples over SCTP are built on Linux, FreeBSD, Solaris and illumos:

- `client-http-connect-sctp` and `client-http-forward-sctp` — the proxy client reaches the proxy over SCTP;
- `server-http-connect-sctp` and `server-http-forward-sctp` — the proxy accepts clients over SCTP and opens target connections over TCP;
- `server-http-target-sctp` — the proxy accepts clients over TCP and opens target connections over SCTP;
- `client-http2-connect-sctp` and `client-http2-forward-sctp` — the HTTP/2 proxy client over SCTP;
- `server-http2-connect-sctp` and `server-http2-forward-sctp` — the HTTP/2 proxy server accepting clients over SCTP;
- `client-socks5-sctp` and `server-socks5-sctp` — the SOCKS5 client and server over SCTP.

The client samples take the same arguments as their TCP counterparts:
`proxy-host proxy-port target-host target-port user password [ca-file]`.

---

### SCTP SOCK_SEQPACKET (the QUIC analogue)

An association of SCTP in the `SOCK_SEQPACKET` style multiplexes streams in the
kernel and keeps message boundaries, so it carries the same multiplexed traffic
as QUIC. Both proxy sides accept it:

```c++
proxy.init(awh::event::family_t::IPV4, awh::event::type_t::SEQPACKET, awh::event::protocol_t::SCTP);
```

- **HTTP proxy** — an association carries HTTP/3 streams: the stream number of
  the association is the HTTP/3 stream identifier, one record of a stream is one
  chunk of that stream. A record boundary does not end an HTTP/3 stream, since
  the transport has no stream FIN: the end of a stream is carried by a trailer
  section (an empty one when the message has no trailers), and a tunnel stream
  ends with the association. Records without octets are never sent.
- **SOCKS5 proxy** — one association carries one SOCKS5 session on a single
  stream; the handshake, the command and the tunnel octets travel as records of
  that stream.

Samples over `SOCK_SEQPACKET` (built on Linux, FreeBSD, Solaris and illumos):

- `client-http3-connect-sctp` and `client-http3-forward-sctp` — the HTTP/3 proxy client over an SCTP association;
- `server-http3-connect-sctp` and `server-http3-forward-sctp` — the HTTP/3 proxy server accepting clients over an SCTP association;
- `client-socks5-seqpacket` and `server-socks5-seqpacket` — the SOCKS5 client and server over an SCTP association.

---

### Example server
```c++

```

---

## License

AWH is distributed under the **AWH License 1.0** — see [LICENSE](LICENSE) for the full text.

### In short

- **Free for any use**, including commercial, proprietary and closed-source products, on any operating system and any number of machines. No fee, no registration, no separate permission.
- **Link it any way you like** — statically (`libawh.a`, `awh.lib`) or dynamically (`libawh.so`, `libawh.dylib`, `libawh.dll`, `awh.dll`).
- **Your code stays yours.** Linking AWH does not oblige you to publish, disclose or open source anything of your own.
- **You must credit the author** — see below. This is the one thing asked in return.
- **You may not take AWH apart.** Copying its individual files, classes or algorithms into another project, or publishing any part of it as a separate library, is not permitted. AWH is used as a whole.

Note that this is a source-available license, not an OSI-approved open source one: the requirement to use the library as a whole is incompatible with the Open Source Definition. Everything else about it is permissive.

### Required attribution

A product that uses AWH must reproduce the following notice somewhere its users can reasonably find it — the documentation, an "About" or "Credits" screen, a third-party notices page, a `--version` output, or a README:

```
This product uses AWH (ANYKS Web Hub) by Yuriy Lobarev (ANYKS).
https://github.com/anyks/awh
```

The repository address must be reproduced verbatim, and presented as a working link wherever links are supported.

### Third-party components

AWH builds on a number of external libraries which are **not** covered by the AWH License and keep their own terms — you are free to use any of them separately. They are listed, with their licenses, in [THIRD-PARTY-LICENSES.md](THIRD-PARTY-LICENSES.md).

### Commercial and extended terms

Need rights beyond this license — for example the right to use individual components separately, or a waiver of the attribution requirement? Write to <forman@anyks.com>.
