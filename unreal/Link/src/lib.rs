// SPDX-License-Identifier: GPL-3.0-or-later
//! Carries the game's UDP packets between a host and friends anywhere on the
//! internet. iroh finds a direct way through both routers or falls back to a
//! relay; either way it's encrypted from end to end. The game only ever talks
//! to a port on its own PC:
//!
//!   friend's game <-UDP-> link <== internet ==> link <-UDP-> host's game
//!
//! After native/link in Jim Smith's Demolition Hill
//! (github.com/benzmac16v/demolition-hill, GPL-3.0-or-later).

mod code;
mod pieces;
mod thinning;

use std::ffi::{c_char, CStr};
use std::net::{Ipv4Addr, SocketAddr};
use std::sync::atomic::{AtomicI32, AtomicU16, AtomicUsize, Ordering};
use std::sync::Arc;
use std::time::Duration;

use iroh::endpoint::{presets, Connection, QuicTransportConfig};
use iroh::{Endpoint, SecretKey};
use pieces::{Joiner, Splitter};
use thinning::Thinner;
use tokio::net::UdpSocket;
use tokio::runtime::Runtime;
use tokio::sync::Mutex;
use tokio::time::{sleep, timeout};

/// Not that of the Godot game: the two don't understand each other.
const ALPN: &[u8] = b"demo-hill/unreal/1";

// The states of a link, as DHLink.cpp has them.
#[cfg(test)]
const STARTING: i32 = 0; // what a new Status holds
const READY: i32 = 1;
const OFFLINE: i32 = 2; // can't reach the internet
const NOBODY: i32 = 3; // no game with that code
const LOST: i32 = 4; // it was ready, and isn't any more

const ROUTE_UNKNOWN: i32 = 0;
const ROUTE_DIRECT: i32 = 1;
const ROUTE_RELAY: i32 = 2;

/// More than the game lets in, so that it can tell the next it's full.
const MAX_FRIENDS: usize = 24;
const ONLINE_WAIT: Duration = Duration::from_secs(20);
/// A new game takes a few seconds to be found, so keep trying.
const JOIN_WAIT: Duration = Duration::from_secs(25);
const CLOSE_WAIT: Duration = Duration::from_millis(600);
/// Old positions are worthless: drop them rather than queue them.
const SEND_BUFFER: usize = 48 * 1024;

type Slot = Arc<Mutex<Option<Endpoint>>>;

#[derive(Default)]
struct Status {
    state: AtomicI32,
    port: AtomicU16,
    route: AtomicI32,
}

pub struct Link {
    runtime: Option<Runtime>,
    endpoint: Slot,
    status: Arc<Status>,
}

impl Link {
    fn start<F, Fut>(run: F) -> Option<Self>
    where
        F: FnOnce(Slot, Arc<Status>) -> Fut,
        Fut: std::future::Future<Output = i32> + Send + 'static,
    {
        let runtime = tokio::runtime::Builder::new_multi_thread()
            .worker_threads(2)
            .thread_name("internet-link")
            .enable_all()
            .build()
            .ok()?;
        let endpoint = Slot::default();
        let status = Arc::new(Status::default());
        let work = run(endpoint.clone(), status.clone());
        let ending = status.clone();
        runtime.spawn(async move {
            // Only comes back once the link is no use any more, with the reason.
            let why = work.await;
            ending.state.store(why, Ordering::Release);
        });
        Some(Self { runtime: Some(runtime), endpoint, status })
    }

    pub fn host(code: String, game_port: u16) -> Option<Self> {
        Self::start(|slot, status| serve(code, game_port, slot, status))
    }

    pub fn join(code: String) -> Option<Self> {
        Self::start(|slot, status| visit(code, slot, status))
    }
}

impl Drop for Link {
    fn drop(&mut self) {
        let Some(runtime) = self.runtime.take() else { return };
        let slot = self.endpoint.clone();
        runtime.block_on(async {
            let _ = timeout(CLOSE_WAIT, async {
                if let Some(endpoint) = slot.lock().await.take() {
                    endpoint.close().await;
                }
            })
            .await;
        });
        runtime.shutdown_timeout(CLOSE_WAIT);
    }
}

async fn secret(code: String) -> Option<SecretKey> {
    let key = tokio::task::spawn_blocking(move || code::key(&code)).await.ok()??;
    Some(SecretKey::from_bytes(&key))
}

fn builder() -> iroh::endpoint::Builder {
    let transport = QuicTransportConfig::builder()
        .keep_alive_interval(Duration::from_secs(4))
        .datagram_send_buffer_size(SEND_BUFFER)
        .build();
    let builder = Endpoint::builder(presets::N0).transport_config(transport);
    // To see how the game plays when there's no direct way.
    if std::env::var_os("DEMOHILL_RELAY_ONLY").is_some() {
        builder.clear_ip_transports()
    } else {
        builder
    }
}

async fn serve(code: String, game_port: u16, slot: Slot, status: Arc<Status>) -> i32 {
    let Some(secret) = secret(code).await else { return OFFLINE };
    let Ok(endpoint) = builder().secret_key(secret).alpns(vec![ALPN.to_vec()]).bind().await else { return OFFLINE };
    *slot.lock().await = Some(endpoint.clone());
    if timeout(ONLINE_WAIT, endpoint.online()).await.is_err() {
        return OFFLINE;
    }
    status.state.store(READY, Ordering::Release);

    let friends = Arc::new(AtomicUsize::new(0));
    while let Some(incoming) = endpoint.accept().await {
        if friends.load(Ordering::Relaxed) >= MAX_FRIENDS {
            incoming.refuse();
            continue;
        }
        friends.fetch_add(1, Ordering::Relaxed);
        let friends = friends.clone();
        tokio::spawn(async move {
            if let Ok(Ok(connection)) = timeout(Duration::from_secs(10), incoming).await {
                let _ = to_game(connection, game_port).await;
            }
            friends.fetch_sub(1, Ordering::Relaxed);
        });
    }
    LOST
}

/// Host: every friend gets a socket of their own, so that the game tells them apart.
async fn to_game(connection: Connection, game_port: u16) -> std::io::Result<()> {
    let socket = UdpSocket::bind((Ipv4Addr::LOCALHOST, 0)).await?;
    socket.connect((Ipv4Addr::LOCALHOST, game_port)).await?;
    carry(&connection, &socket, None).await;
    Ok(())
}

async fn visit(code: String, slot: Slot, status: Arc<Status>) -> i32 {
    let Some(secret) = secret(code).await else { return NOBODY };
    let host = secret.public();
    let Ok(endpoint) = builder().bind().await else { return OFFLINE };
    *slot.lock().await = Some(endpoint.clone());
    let found = timeout(JOIN_WAIT, async {
        loop {
            match endpoint.connect(host, ALPN).await {
                Ok(connection) => return connection,
                Err(_) => sleep(Duration::from_secs(1)).await,
            }
        }
    })
    .await;
    let Ok(connection) = found else {
        let online = timeout(Duration::from_secs(1), endpoint.online()).await.is_ok();
        return if online { NOBODY } else { OFFLINE };
    };
    let Ok(socket) = UdpSocket::bind((Ipv4Addr::LOCALHOST, 0)).await else { return LOST };
    let Ok(at) = socket.local_addr() else { return LOST };
    status.port.store(at.port(), Ordering::Release);
    status.state.store(READY, Ordering::Release);
    carry(&connection, &socket, Some(&status)).await;
    LOST
}

/// Passes packets both ways until the connection ends. With a `status` this
/// is the friend's end: the game there is whoever speaks first on `socket`.
async fn carry(connection: &Connection, socket: &UdpSocket, status: Option<&Status>) {
    let game = tokio::sync::OnceCell::<SocketAddr>::new();
    let outward = async {
        let mut splitter = Splitter::default();
        let mut thinner = Thinner::default();
        let mut buffer = vec![0u8; 65536];
        loop {
            // Windows and Linux both report a closed port on the next read.
            let Ok((length, from)) = socket.recv_from(&mut buffer).await else {
                sleep(Duration::from_millis(5)).await;
                continue;
            };
            if status.is_some() && *game.get_or_init(|| async { from }).await != from {
                continue;
            }
            let (route, delay) = path(connection);
            if route == ROUTE_RELAY && !thinner.passes(length, delay) {
                continue;
            }
            let room = connection.max_datagram_size().unwrap_or(0);
            for piece in splitter.split(&buffer[..length], room) {
                let _ = connection.send_datagram(piece); // lost, like any UDP packet
            }
        }
    };
    let inward = async {
        let mut joiner = Joiner::default();
        while let Ok(datagram) = connection.read_datagram().await {
            let Some(packet) = joiner.join(datagram) else { continue };
            let _ = match (status, game.get()) {
                (None, _) => socket.send(&packet).await,
                (Some(_), Some(game)) => socket.send_to(&packet, game).await,
                (Some(_), None) => continue,
            };
        }
    };
    let watch = async {
        loop {
            if let Some(status) = status {
                status.route.store(path(connection).0, Ordering::Release);
            }
            sleep(Duration::from_millis(500)).await;
        }
    };
    tokio::select! {
        () = outward => {}
        () = inward => {}
        () = watch => {}
    }
}

/// The way packets go just now, and how long there and back takes.
fn path(connection: &Connection) -> (i32, Duration) {
    for path in connection.paths().iter() {
        if path.is_selected() {
            return (if path.is_relay() { ROUTE_RELAY } else { ROUTE_DIRECT }, path.rtt());
        }
    }
    (ROUTE_UNKNOWN, Duration::ZERO)
}

// --- What the game calls (DHLink.cpp) -----------------------------------------

/// Reads a C string that is a valid code.
///
/// # Safety
/// `typed` is null or a zero-terminated string.
unsafe fn read_code(typed: *const c_char) -> Option<String> {
    if typed.is_null() {
        return None;
    }
    code::clean(unsafe { CStr::from_ptr(typed) }.to_str().ok()?)
}

fn hand_over(link: Option<Link>) -> *mut Link {
    link.map_or(std::ptr::null_mut(), |link| Box::into_raw(Box::new(link)))
}

/// Writes a new random code: ten letters and a zero.
///
/// # Safety
/// `out` has room for 11 bytes.
#[no_mangle]
pub unsafe extern "C" fn dh_link_new_code(out: *mut c_char) -> bool {
    let Some(code) = code::generate() else { return false };
    unsafe {
        std::ptr::copy_nonoverlapping(code.as_ptr().cast(), out, code::LENGTH);
        *out.add(code::LENGTH) = 0;
    }
    true
}

/// Null if that's no code or the link can't start.
///
/// # Safety
/// `typed` is null or a zero-terminated string.
#[no_mangle]
pub unsafe extern "C" fn dh_link_host(typed: *const c_char, game_port: u16) -> *mut Link {
    hand_over(unsafe { read_code(typed) }.and_then(|code| Link::host(code, game_port)))
}

/// Null if that's no code or the link can't start.
///
/// # Safety
/// `typed` is null or a zero-terminated string.
#[no_mangle]
pub unsafe extern "C" fn dh_link_join(typed: *const c_char) -> *mut Link {
    hand_over(unsafe { read_code(typed) }.and_then(Link::join))
}

/// # Safety
/// `link` came from dh_link_host or dh_link_join and hasn't been closed.
#[no_mangle]
pub unsafe extern "C" fn dh_link_state(link: *const Link) -> i32 {
    unsafe { &*link }.status.state.load(Ordering::Acquire)
}

/// Joining: the port on this PC that leads to the host, once it's ready.
///
/// # Safety
/// As dh_link_state.
#[no_mangle]
pub unsafe extern "C" fn dh_link_port(link: *const Link) -> u16 {
    unsafe { &*link }.status.port.load(Ordering::Acquire)
}

/// # Safety
/// As dh_link_state.
#[no_mangle]
pub unsafe extern "C" fn dh_link_route(link: *const Link) -> i32 {
    unsafe { &*link }.status.route.load(Ordering::Acquire)
}

/// Takes up to about a second.
///
/// # Safety
/// As dh_link_state; `link` is gone afterwards. Null is allowed.
#[no_mangle]
pub unsafe extern "C" fn dh_link_close(link: *mut Link) {
    if !link.is_null() {
        drop(unsafe { Box::from_raw(link) });
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::net::UdpSocket as Socket;
    use std::time::Instant;

    fn wait_for(link: &Link) -> i32 {
        let start = Instant::now();
        while link.status.state.load(Ordering::Acquire) == STARTING && start.elapsed() < Duration::from_secs(40) {
            std::thread::sleep(Duration::from_millis(50));
        }
        link.status.state.load(Ordering::Acquire)
    }

    #[test]
    fn what_is_no_code_starts_nothing() {
        unsafe {
            assert!(dh_link_join(std::ptr::null()).is_null());
            assert!(dh_link_join(c"192.168.1.20".as_ptr()).is_null());
            assert!(dh_link_host(c"".as_ptr(), 1).is_null());
            dh_link_close(std::ptr::null_mut());
        }
    }

    /// Needs the internet: cargo test --release -- --ignored --nocapture
    #[test]
    #[ignore]
    fn a_friend_with_the_code_exchanges_packets_with_the_host() {
        let game = Socket::bind("127.0.0.1:0").unwrap();
        game.set_read_timeout(Some(Duration::from_secs(5))).unwrap();
        let code = code::generate().unwrap();
        let start = Instant::now();
        let host = Link::host(code.clone(), game.local_addr().unwrap().port()).unwrap();
        assert_eq!(wait_for(&host), READY);
        println!("host ready after {:?}", start.elapsed());
        let start = Instant::now();
        let friend = Link::join(code).unwrap();
        assert_eq!(wait_for(&friend), READY);
        println!("joined after {:?}", start.elapsed());

        let client = Socket::bind("127.0.0.1:0").unwrap();
        client.set_read_timeout(Some(Duration::from_secs(5))).unwrap();
        client.connect(("127.0.0.1", friend.status.port.load(Ordering::Acquire))).unwrap();
        let mut buffer = [0u8; 2000];
        for length in [10usize, 1160, 1400] {
            let packet: Vec<u8> = (0..length).map(|i| (i * 7) as u8).collect();
            client.send(&packet).unwrap();
            let (got, from) = game.recv_from(&mut buffer).unwrap();
            assert_eq!(&buffer[..got], &packet[..]);
            let start = Instant::now();
            game.send_to(&packet, from).unwrap();
            let got = client.recv(&mut buffer).unwrap();
            assert_eq!(&buffer[..got], &packet[..]);
            println!("{length} bytes back in {:?}", start.elapsed());
        }
        std::thread::sleep(Duration::from_secs(1));
        println!("route {}", friend.status.route.load(Ordering::Acquire));
        drop(host);
        let start = Instant::now();
        while friend.status.state.load(Ordering::Acquire) == READY && start.elapsed() < Duration::from_secs(20) {
            std::thread::sleep(Duration::from_millis(50));
        }
        assert_eq!(friend.status.state.load(Ordering::Acquire), LOST);
        println!("the friend knew the host had gone after {:?}", start.elapsed());
    }

    /// Needs the internet.
    #[test]
    #[ignore]
    fn a_code_nobody_hosts_is_told_from_being_offline() {
        let friend = Link::join(code::generate().unwrap()).unwrap();
        assert_eq!(wait_for(&friend), NOBODY);
    }
}
