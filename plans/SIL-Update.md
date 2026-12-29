# SIL-Update: run qemu-eabivle-sil on Linux and Windows

What the Rust SIL tool (`qemu-eabivle-sil`, with `qemu-harness`) has to change
so that one source tree builds and runs on both hosts. Paths and line numbers
are those of `github.com/dapperfu/qemu-eabivle-sil` at `c334c6c`.

## Summary

- **The problem.** The tool reaches QEMU through Unix sockets only. On Windows
  `qsi-client` does not compile (7 errors, all from `tokio::net::UnixStream`
  and `tokio::net::unix`), and everything that talks to QEMU depends on it.
- **The change.** Give every socket an *address* instead of a path:
  `tcp:HOST:PORT` on any host, `unix:PATH` or a bare path where Unix sockets
  exist. QEMU takes the same string, so one value configures both ends.
- **What stays.** The SIL protocol, the YAML scenarios, the captures and every
  Linux command line that is used today.
- **Also needed.** `qemu-harness up` cannot start a controller on *any* host
  today, and its CAN buses are never connected. Neither has to do with sockets
  (section 5). A port that leaves this alone will compile and still not work.

The new address layer in section 3 is not a sketch. It was built into a copy of
`qsi-client` and run on Windows; section 9 says what was and was not checked.

## 1. What QEMU offers

QEMU is ready on branch `e200-vle-v3` of `qemu-powerpc-e200-eabi`:

| Need | Use | Since |
|---|---|---|
| SIL on either host | `-M devkit-mpc5744p,sil=tcp:127.0.0.1:5744` | `0ff19a9bb9` |
| SIL on a Unix socket | `sil=unix:/tmp/sil.sock` | `0ff19a9bb9` |
| Any other chardev | `sil=ID` with `-chardev ...,id=ID`, as before | always |
| QMP on either host | `-qmp tcp:127.0.0.1:5746,server=on,wait=off` | always |
| CAN by interface name | `canbus0=vcan0`: SocketCAN on Linux, vcan-rs on Windows | `70b21becf6` |

`sil=ADDRESS` sets `server=on,wait=off` and, for TCP, `nodelay=on`. An older
QEMU needs the long form:
`-chardev socket,id=sil,host=127.0.0.1,port=5744,server=on,wait=off,nodelay=on`.

QEMU opens the QMP chardev before it creates the machine, so once the SIL
address accepts a connection, QMP does too.

## 2. Where the tool depends on Unix sockets

| File | Lines | What | Change |
|---|---|---|---|
| `crates/qsi-client/src/client.rs` | 13, 21, 143-144, 151, 159-203 | `UnixStream`, `OwnedReadHalf`, `OwnedWriteHalf`, `path()` | Section 3 |
| `crates/qsi-client/src/qmp.rs` | 6, 10, 15-16, 22-24 | The same for QMP | Section 3 |
| `crates/qsi-backend-sil/src/backend.rs` | 41, 60, 75, 285 | `SilConfig.socket: PathBuf` | `Address` |
| `crates/qemu-sil/src/cli.rs` | 15-17, 19-21, 30-32 | `--socket`, `--qmp`, `--via`; default `/tmp/sil.sock` | Section 4 |
| `crates/qemu-sil/src/*.rs` | every `socket: &Path` | Passes the path on | `&Address` |
| `crates/qemu-sil/src/serve.rs` | 15, 21-23, 34-35, 49, 163-164 | `UnixListener`, `/tmp/sil-serve.sock`, `call()` | Section 4 |
| `crates/qsi-harness/src/schema.rs` | 98, 100 | `socket:` and `qmp:` in the harness YAML | `Address` |
| `crates/qsi-orchestrator/src/spawn.rs` | 36, 43-49, 62-83, 133-134, 230-272, 403 | `/tmp/qemu-harness`, `path=`, `unix:` | Section 5 |
| `crates/qsi-orchestrator/src/status.rs` | 19-20 | `sil_socket`, `qmp_socket` | `Address` |
| `crates/qsi-orchestrator/src/can_iface.rs` | all | `ip link`, `/sys/class/net` | Section 6 |
| `crates/qsi-can/src/socket.rs` | all | Raw SocketCAN, already Linux only | Section 6 |
| `python/qemu_sil/client.py` | 43-46, 123-128 | `socket.AF_UNIX`, which Python lacks on Windows | Section 7 |
| `test/lib/silrun.py` | 127-131, 376-379, 395, 529-531, 553-564 | The same, plus `fcntl` and `/sys` | Section 7 |
| `Makefile` | 244-275 | `check-sil`: `mktemp /tmp`, `[ -S ]`, `path=` | Section 7 |

Tests that start a fake bridge on a `UnixListener`:
`qsi-client/tests/fake_bridge.rs`, `qsi-backend-sil/tests/common/mod.rs`,
`qsi-can/tests/bridge.rs` and `qsi-test/tests/support/mod.rs`.

Nothing else in the workspace names a Unix API. `tokio::signal::ctrl_c`,
`Child::kill` and `std::env::temp_dir` work on both hosts.

## 3. The address layer (`qsi-client`)

Add `crates/qsi-client/src/address.rs`. No new dependency is needed. The type
is `Address` because `qsi_client::Endpoint` already means something else (a pin
in the READY inventory), and `qsi-harness` has endpoints of its own.

```rust
// SPDX-License-Identifier: GPL-2.0-or-later
// e200 fork only. Not an upstream QEMU file.

//! Where a socket is: `tcp:HOST:PORT` on every host, or a Unix socket
//! (`unix:PATH` or a bare path) where the host has them.
//!
//! The text form is the one QEMU takes in `sil=` and `-qmp`, so one string
//! configures both ends.

use std::fmt;
use std::io;
use std::path::PathBuf;
use std::str::FromStr;
use std::time::Duration;
use tokio::io::{AsyncRead, AsyncWrite};
use tokio::net::{TcpListener, TcpStream};

/// The two directions of a connection, whatever carries it.
pub type ReadHalf = Box<dyn AsyncRead + Send + Unpin>;
pub type WriteHalf = Box<dyn AsyncWrite + Send + Unpin>;

/// Windows takes 2 s to report that nothing listens on a local port.
const ATTEMPT: Duration = Duration::from_millis(500);

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Address {
    /// `HOST:PORT`
    Tcp(String),
    Unix(PathBuf),
}

impl FromStr for Address {
    type Err = String;

    fn from_str(text: &str) -> Result<Self, String> {
        if let Some(addr) = text.strip_prefix("tcp:") {
            let port = addr.rsplit_once(':').map(|(_, port)| port.parse::<u16>());
            return match port {
                Some(Ok(_)) => Ok(Self::Tcp(addr.to_string())),
                _ => Err(format!("{text}: expected tcp:HOST:PORT")),
            };
        }
        let path = text.strip_prefix("unix:").unwrap_or(text);
        if path.is_empty() {
            return Err("expected tcp:HOST:PORT or the path of a Unix socket".into());
        }
        if cfg!(not(unix)) {
            return Err(format!(
                "{path}: Unix sockets are not supported on this host; use tcp:HOST:PORT"
            ));
        }
        Ok(Self::Unix(path.into()))
    }
}

impl TryFrom<String> for Address {
    type Error = String;

    fn try_from(text: String) -> Result<Self, String> {
        text.parse()
    }
}

impl fmt::Display for Address {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::Tcp(addr) => write!(f, "tcp:{addr}"),
            Self::Unix(path) => write!(f, "unix:{}", path.display()),
        }
    }
}

fn split_tcp(stream: TcpStream) -> io::Result<(ReadHalf, WriteHalf)> {
    // Lockstep sends one short line and waits for the answer.
    stream.set_nodelay(true)?;
    let (read, write) = stream.into_split();
    Ok((Box::new(read), Box::new(write)))
}

#[cfg(unix)]
fn split_unix(stream: tokio::net::UnixStream) -> (ReadHalf, WriteHalf) {
    let (read, write) = stream.into_split();
    (Box::new(read), Box::new(write))
}

impl Address {
    /// One attempt; the caller decides how long to go on trying.
    pub async fn connect(&self) -> io::Result<(ReadHalf, WriteHalf)> {
        match self {
            Self::Tcp(addr) => {
                let stream = tokio::time::timeout(ATTEMPT, TcpStream::connect(addr))
                    .await
                    .map_err(|_| io::Error::from(io::ErrorKind::ConnectionRefused))??;
                split_tcp(stream)
            }
            #[cfg(unix)]
            Self::Unix(path) => Ok(split_unix(tokio::net::UnixStream::connect(path).await?)),
            #[cfg(not(unix))]
            Self::Unix(_) => Err(io::ErrorKind::Unsupported.into()),
        }
    }

    /// `N` different local TCP addresses for a QEMU about to be started.
    /// All are held until all are known, so they differ.
    pub fn free_tcp<const N: usize>() -> io::Result<[Self; N]> {
        let held = (0..N)
            .map(|_| std::net::TcpListener::bind(("127.0.0.1", 0)))
            .collect::<io::Result<Vec<_>>>()?;
        let mut out = Vec::with_capacity(N);
        for listener in &held {
            out.push(Self::Tcp(listener.local_addr()?.to_string()));
        }
        Ok(out.try_into().expect("N addresses"))
    }

    /// The value of a QEMU option that listens here, such as `sil=` or the
    /// start of `-qmp`. QEMU reads a doubled comma as one.
    pub fn qemu_value(&self) -> String {
        self.to_string().replace(',', ",,")
    }
}

/// A server that accepts either kind.
pub enum Listener {
    Tcp(TcpListener),
    #[cfg(unix)]
    Unix(tokio::net::UnixListener, PathBuf),
}

impl Listener {
    pub async fn bind(at: &Address) -> io::Result<Self> {
        match at {
            Address::Tcp(addr) => {
                let listener = TcpListener::bind(addr).await?;
                // There is no password: whoever connects drives the board.
                if !listener.local_addr()?.ip().is_loopback() {
                    return Err(io::Error::new(
                        io::ErrorKind::PermissionDenied,
                        format!("{at} is not a loopback address"),
                    ));
                }
                Ok(Self::Tcp(listener))
            }
            #[cfg(unix)]
            Address::Unix(path) => {
                use std::os::unix::fs::FileTypeExt;
                // Only a socket left by an earlier run, never another file.
                if std::fs::symlink_metadata(path).is_ok_and(|m| m.file_type().is_socket()) {
                    std::fs::remove_file(path)?;
                }
                let listener = tokio::net::UnixListener::bind(path)?;
                Ok(Self::Unix(listener, path.clone()))
            }
            #[cfg(not(unix))]
            Address::Unix(_) => Err(io::ErrorKind::Unsupported.into()),
        }
    }

    /// Where it listens, with the port the host chose for port 0.
    pub fn address(&self) -> io::Result<Address> {
        Ok(match self {
            Self::Tcp(listener) => Address::Tcp(listener.local_addr()?.to_string()),
            #[cfg(unix)]
            Self::Unix(_, path) => Address::Unix(path.clone()),
        })
    }

    pub async fn accept(&self) -> io::Result<(ReadHalf, WriteHalf)> {
        match self {
            Self::Tcp(listener) => split_tcp(listener.accept().await?.0),
            #[cfg(unix)]
            Self::Unix(listener, _) => Ok(split_unix(listener.accept().await?.0)),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn tcp_text_round_trips() {
        let e: Address = "tcp:127.0.0.1:5744".parse().unwrap();
        assert_eq!(e, Address::Tcp("127.0.0.1:5744".into()));
        assert_eq!(e.to_string(), "tcp:127.0.0.1:5744");
        for bad in [
            "tcp:",
            "tcp:127.0.0.1",
            "tcp:127.0.0.1:x",
            "tcp:h:70000",
            "",
        ] {
            assert!(bad.parse::<Address>().is_err(), "{bad}");
        }
    }

    #[cfg(unix)]
    #[test]
    fn a_path_is_a_unix_socket() {
        for text in ["unix:/tmp/a,b.sock", "/tmp/a,b.sock"] {
            let e: Address = text.parse().unwrap();
            assert_eq!(e, Address::Unix("/tmp/a,b.sock".into()));
            assert_eq!(e.qemu_value(), "unix:/tmp/a,,b.sock");
        }
    }

    #[cfg(not(unix))]
    #[test]
    fn a_path_is_refused_with_the_way_out() {
        let e = "/tmp/sil.sock".parse::<Address>().unwrap_err();
        assert!(e.contains("use tcp:HOST:PORT"), "{e}");
    }

    #[test]
    fn free_addresses_differ() {
        let [a, b] = Address::free_tcp().unwrap();
        assert_ne!(a, b);
    }

    #[tokio::test]
    async fn only_loopback_is_served() {
        let any: Address = "tcp:0.0.0.0:0".parse().unwrap();
        let e = Listener::bind(&any).await.err().unwrap();
        assert_eq!(e.kind(), io::ErrorKind::PermissionDenied);
    }
}
```

Why it is built this way:

- **Boxed halves.** `Client` and `Qmp` hold `ReadHalf` and `WriteHalf`, so they
  have no type parameter and no `cfg`. Only this file knows about hosts.
- **`TCP_NODELAY` on every TCP stream.** Lockstep is one short line each way.
  Without it, Nagle's algorithm may hold a line back.
- **A limit of 500 ms per attempt.** Windows took 2.05 s to refuse a connection
  to a closed local port. Without the limit, waiting for QEMU goes in 2 s steps.
- **A doubled comma.** A comma ends a value in QEMU's options.
- **Loopback only for `serve`.** See section 8.
- **`serve` removes only a socket.** Today `serve.rs:34` deletes whatever file
  `--listen` names.

### Changes to `client.rs` and `qmp.rs`

```diff
--- a/crates/qsi-client/src/client.rs
+++ b/crates/qsi-client/src/client.rs
@@ -7,6 +7,7 @@
 //! only how long the client waits for the socket (a watchdog); they never
 //! decide when anything happens on the board.
 
+use crate::address::{Address, ReadHalf, WriteHalf};
 use crate::inventory::{Inventory, Ready, ReadyError, ResolveError, Resolved};
 use qsi_protocol::{
     hello_line, reset_line, sample_line, wire_line, Continue, Drive, FaultKind, Frame, Hello,
@@ -14,11 +15,9 @@
 };
 use serde_json::Value;
 use std::collections::VecDeque;
-use std::path::{Path, PathBuf};
 use std::time::Duration;
 use thiserror::Error;
 use tokio::io::{AsyncReadExt, AsyncWriteExt};
-use tokio::net::UnixStream;
 use tracing::debug;
 
 /// `E200_SIL_MAX_DEFERRED` (`include/hw/misc/e200_sil.h:32` in QEMU at
@@ -140,15 +139,15 @@
 }
 
 pub struct Client {
-    write: tokio::net::unix::OwnedWriteHalf,
-    read: tokio::net::unix::OwnedReadHalf,
+    write: WriteHalf,
+    read: ReadHalf,
     decoder: LineDecoder,
     decoded: VecDeque<Result<Frame, ProtocolError>>,
     seqs: SeqTracker,
     seq: i64,
     latest_t: Option<i64>,
     pending: VecDeque<Event>,
-    path: PathBuf,
+    address: Address,
     timeout: Duration,
     inventory: Option<Inventory>,
     sync: Option<Event>,
@@ -156,22 +155,21 @@
 }
 
 impl Client {
-    pub async fn connect(path: impl AsRef<Path>) -> Result<Self, Error> {
-        Self::connect_timeout(path, Duration::from_secs(5), Duration::from_secs(30)).await
+    pub async fn connect(address: &Address) -> Result<Self, Error> {
+        Self::connect_timeout(address, Duration::from_secs(5), Duration::from_secs(30)).await
     }
 
     /// `connect` bounds the wait for the socket to appear; `timeout` is
     /// the watchdog on a silent harness. Both are host time and neither
     /// times a stimulus.
     pub async fn connect_timeout(
-        path: impl AsRef<Path>,
+        address: &Address,
         connect: Duration,
         timeout: Duration,
     ) -> Result<Self, Error> {
-        let path = path.as_ref().to_path_buf();
         let deadline = tokio::time::Instant::now() + connect;
-        let stream = loop {
-            match UnixStream::connect(&path).await {
+        let (read, write) = loop {
+            match address.connect().await {
                 Ok(s) => break s,
                 Err(e) if tokio::time::Instant::now() < deadline => {
                     debug!(error = %e, "waiting for harness socket");
@@ -180,7 +178,6 @@
                 Err(e) => return Err(e.into()),
             }
         };
-        let (read, write) = stream.into_split();
         Ok(Self {
             write,
             read,
@@ -190,7 +187,7 @@
             seq: 0,
             latest_t: None,
             pending: VecDeque::new(),
-            path,
+            address: address.clone(),
             timeout,
             inventory: None,
             sync: None,
@@ -198,8 +195,8 @@
         })
     }
 
-    pub fn path(&self) -> &Path {
-        &self.path
+    pub fn address(&self) -> &Address {
+        &self.address
     }
 
     pub fn inventory(&self) -> Option<&Inventory> {
--- a/crates/qsi-client/src/qmp.rs
+++ b/crates/qsi-client/src/qmp.rs
@@ -4,24 +4,22 @@
 //! A small QMP client for machine lifecycle. Pin traffic does not use it.
 
 use serde_json::{json, Value};
-use std::path::Path;
 use std::time::Duration;
 use tokio::io::{AsyncBufReadExt, AsyncWriteExt, BufReader};
-use tokio::net::UnixStream;
 
+use crate::address::{Address, ReadHalf, WriteHalf};
 use crate::Error;
 
 pub struct Qmp {
-    write: tokio::net::unix::OwnedWriteHalf,
-    read: BufReader<tokio::net::unix::OwnedReadHalf>,
+    write: WriteHalf,
+    read: BufReader<ReadHalf>,
     id: u64,
     timeout: Duration,
 }
 
 impl Qmp {
-    pub async fn connect(path: &Path) -> Result<Self, Error> {
-        let stream = UnixStream::connect(path).await?;
-        let (read, write) = stream.into_split();
+    pub async fn connect(address: &Address) -> Result<Self, Error> {
+        let (read, write) = address.connect().await?;
         let mut qmp = Self {
             write,
             read: BufReader::new(read),
```

In `lib.rs`:

```rust
mod address;
pub use address::{Address, Listener, ReadHalf, WriteHalf};
```

This changes the public API: `Client::connect`, `Client::connect_timeout` and
`Qmp::connect` take `&Address`, and `Client::path()` becomes
`Client::address()`. The crates are not published, so no compatibility layer is
needed.

`Qmp::quit()` accepts end of file as success. Let it accept
`ErrorKind::ConnectionReset` as well: Windows can report a peer that exits that
way. The live run returned `Ok(())`, so this is a precaution.

## 4. The command line and `serve` (`qemu-sil`)

```rust
#[cfg(unix)]
const DEFAULT_SOCKET: &str = "/tmp/sil.sock";
#[cfg(not(unix))]
const DEFAULT_SOCKET: &str = "tcp:127.0.0.1:5744";

/// Where QEMU listens, its sil= property: tcp:HOST:PORT or unix:PATH.
#[arg(long, global = true, default_value = DEFAULT_SOCKET)]
pub socket: Address,

/// QMP address for machine lifecycle: tcp:HOST:PORT or unix:PATH.
#[arg(long, global = true)]
pub qmp: Option<Address>,

/// Talk to `serve` at this address instead of opening QEMU.
#[arg(long, global = true)]
pub via: Option<Address>,
```

clap uses `FromStr`, so a Unix path given on Windows fails while the arguments
are parsed, with the message that names `tcp:HOST:PORT`.

- Replace `socket: &Path` with `socket: &Address` in `main.rs`, `capture.rs`,
  `fault.rs`, `generate.rs`, `i2c.rs`, `replay.rs`, `spi.rs`, `test_cmd.rs`,
  `timing.rs` and `uart.rs`. `socket.display()` becomes `socket`.
- `serve`: `listen: Address`, by default `/tmp/sil-serve.sock` on Unix and
  `tcp:127.0.0.1:5745` elsewhere. `UnixListener::bind` becomes
  `Listener::bind(&cmd.listen)`, `handle()` takes the two halves, and the
  `remove_file` on line 34 goes, because `Listener::bind` does it safely.
- Print `listener.address()?` when it starts, so that
  `--listen tcp:127.0.0.1:0` tells the caller which port it got.
- `serve::call` uses `address.connect()`.

## 5. Starting QEMU (`qsi-orchestrator`)

### The port

```rust
let [sil, qmp] = Address::free_tcp()?;
let args = vec![
    "-M".into(), format!("{machine},sil={}", sil.qemu_value()),
    "-qmp".into(), format!("{},server=on,wait=off", qmp.qemu_value()),
    // -icount, -display, -kernel as today
];
```

- Use TCP on both hosts for controllers the tool starts itself, so that Linux
  tests the path Windows uses.
- Another program can take a port between `free_tcp()` and QEMU's start. QEMU
  then exits with "address in use"; pick new ports and try again, a few times.
- `RuntimePaths`: use `std::env::temp_dir().join("qemu-harness")`. The folder
  no longer holds sockets, only logs. `sil_socket()` and `qmp_socket()` go.
- `ControllerConfig.socket` and `.qmp` become `Option<Address>` with
  `#[serde(try_from = "String")]` on `Address`. For an attached controller
  without `qmp:`, leave QMP out; today a path is made up that nobody listens on.
- `wait_connect_sil` retries for 15 s even when QEMU has already exited. Check
  `child.try_wait()` in the loop. This matters more with TCP, where another
  program could answer on the port.
- Write QEMU's stderr to `<controller dir>/qemu.log` instead of `Stdio::null()`
  and put its last line in the error. QEMU explains a bad CAN name or a busy
  port there.

### Faults in `up` on every host

These were found by reading the code and confirmed against QEMU `e48c4f0756`:

| Code | What happens | Fix |
|---|---|---|
| `spawn.rs` `build_qemu_argv`: always `sil-strict=on` | HELLO without `map_hash` is refused: `map_mismatch ... strict mode needs map_hash`. Free mode, the default, is refused as well: `strict mode runs in lockstep only` | Add `map_hash:` to the controller YAML. Pass `sil-strict=on` only for `fixed_step` with a hash |
| `on_disconnect_wire`: `halt` (the default) and `ignore` | `bad_request: on_disconnect is release or hold` | Send `release` for `halt` and `release`, `hold` for `ignore`. See below |
| `-global mpc57xx-flexcan.canbusN=...` | QEMU has no such class: it warns `invalid class name` and leaves CAN unconnected | Machine property `canbusN=INTERFACE` (section 6) |
| `qemu_bin()`: `qemu-system-ppc` | The DEVKIT boards are only in `qemu-system-e200` | Make that the default |

`halt` has no exact equivalent. In lockstep the machine stops by itself when
the harness leaves, so `release` gives what `halt` promises. In free mode the
machine runs on. Refuse `halt` with `mode: free`, and change the default there.

## 6. CAN

**Harness buses.** Replace the three arguments (`can-bus`,
`can-host-socketcan`, `-global`) with one machine property per controller:

```rust
machine.push_str(&format!(",canbus{index}={}", bus.interface));
```

QEMU picks SocketCAN on Linux and vcan-rs on Windows. This keeps the YAML the
same on both hosts, `type: socketcan` included.

**Checking the interface.** Keep `require_socketcan_up` under
`cfg(target_os = "linux")`. On Windows it finds neither `ip` nor
`/sys/class/net`, and tells the user to run `ip link add`. There, let QEMU
check: it exits and names the interface if the channel does not exist or
`vcan-gateway` is not running. Neither QEMU nor this tool notices a channel
that exists but is stopped; its frames are lost.

**`can bridge` (CAN on the pads).** It already refuses to run anywhere but
Linux, with a clear message. Leave that for the first version. To add Windows
later, implement `FramePort` over `vcan-gateway` (socketcand protocol,
`127.0.0.1:29537`); `src/hostcan.rs` in `DEVKIT-MPC5744P-SIL` is an example.

## 7. Python, tests and build

- **`python/qemu_sil/client.py`.** Accept `tcp:HOST:PORT`, `unix:PATH` and a
  path, as `scripts/e200_sil.py` in the QEMU tree does. Keep the address as
  text: `Path("tcp:127.0.0.1:5744")` is not safe to turn back into a string on
  every host. Pick `DEFAULT_SERVE` by host.
- **`test/lib/silrun.py`.** Use `sil=tcp:127.0.0.1:PORT` and `canbus0=NAME`,
  and TCP for the `uart1` chardev. Import `fcntl` only on Linux. `open_can()`
  needs `AF_CAN`; skip those tests on Windows.
- **Rust fakes.** Bind with
  `Listener::bind(&"tcp:127.0.0.1:0".parse().unwrap())` and hand out
  `listener.address()`. This removes the socket files, their counters and the
  cleanup in `Drop`. `fake_bridge.rs` was ported this way and all six of its
  tests pass on Windows. Keep one Unix socket round trip under `cfg(unix)`.
- **`make check-sil`.** Replace `[ -S sil.sock ]` with "`sil info` answers",
  which holds for both kinds. Take the ports from the environment or a small
  helper. Add `.exe` to `BIN_NAME` on Windows. The recipe needs a POSIX shell
  and `timeout`: run it from MSYS2 or Git Bash.
- **CI.** Add `windows-latest` to the `rust` job for clippy and tests. On
  Windows, run `cargo` directly if `make` is not there.
- **Requirements.** These name Unix sockets and need new wording: SRS094
  ("more than one Unix client"), SRS073 ("SocketCAN backend arguments"), the
  overview, interface and security texts in `SSS001.sdoc`, and the test levels
  in `STD001.sdoc`. Add one requirement: *the client shall reach the SIL and
  QMP over TCP on every host, and over Unix sockets where the host has them.*
- **Docs.** `README.md`, `HANDOFF.md` and `docs/*.html` show only
  `/tmp/sil.sock`. Lead with the TCP form, which readers on both hosts can use.

## 8. Security

`SSS001.sdoc` says the sockets are "protected by file permissions". That stops
being true. A TCP port on `127.0.0.1` is open to every user and program on the
computer, and neither the SIL nor QMP has a password. QMP is the more serious
one: it can control QEMU and open files with the rights of whoever started it.

- Bind to `127.0.0.1` only. `Listener::bind` refuses anything else.
- Keep Unix sockets as the default for `--socket` and `serve` on Linux.
- On a shared Linux computer, prefer `unix:` for QMP too.
- Update the security text in `SSS001.sdoc` to say this.

## 9. What was checked

With a copy of `qsi-client` that has the code in section 3, on Windows 11 with
stable Rust (MSVC) and QEMU `e48c4f0756`:

| Check | Result |
|---|---|
| Original `qsi-client` compiles | No: 7 errors |
| Changed `qsi-client`: unit tests and `fake_bridge` | 16 of 16 pass |
| `cargo clippy --all-targets -- -D warnings` | Clean |
| Live: start QEMU with `sil=` and `-qmp` on TCP, strict lockstep HELLO, disconnect, reconnect, QMP status and quit | Works; QEMU exits with 0 |
| The faults in section 5 | Reproduced |

Not checked:

- **Linux.** The `cfg(unix)` parts of `address.rs` have not been compiled.
- **The other crates.** The full workspace was not built on Windows, because
  some of its dependencies (`csv`, `zip`, `vcd`, `hdf5-*`, `serde_yaml`) were
  not on the computer. They may have problems of their own there. Run
  `cargo check --workspace --all-targets` on Windows first.
- **Rust 1.83,** the oldest version the workspace supports.
- **Sections 4 to 7** are designs. Their code has not been compiled.

## 10. Order of work

Each step leaves Linux working and can be its own commit.

1. `address.rs`, then `client.rs` and `qmp.rs`, with `fake_bridge.rs`.
2. `qsi-backend-sil` and the other fake bridges.
3. The `qemu-sil` command line, then `serve`. **The laboratory CLI now works on
   Windows.**
4. The four faults in section 5, on Linux, with a test that runs `up` against a
   real QEMU. No test does that today, which is how they went unnoticed.
5. The orchestrator's addresses, temporary folder and logs, and
   `canbusN=INTERFACE`. **`qemu-harness` now works on Windows.**
6. Python, `check-sil` and the Windows CI job.
7. Requirements and docs.

## 11. Done when

- `cargo test --workspace` and clippy pass on Linux and Windows.
- `make check-sil` passes on both hosts against the same QEMU commit.
- On Windows, with QEMU started as in section 1, these work:
  `info`, `pin list`, `pin set`, `capture`, `test`, `qmp status`, and
  `serve` with `--via`.
- `qemu-harness up examples/harness/can-heartbeats/harness.yaml` starts all
  three controllers on both hosts, and their frames appear on `vcan0`.
- Every command in the README that worked on Linux before still works there.
- A Unix path given on Windows gives an error that says to use
  `tcp:HOST:PORT`.
