//! What keeps a document that never ends, or wants all the memory, from taking the app with it.
//!
//! Typst cannot be interrupted, and a thread cannot be killed. So each engine compiles on threads of its own, and the
//! caller waits for them only as long as it wants to (`engine.rs`): an engine whose compilation does not end is
//! abandoned with its threads, which go on at the lowest priority until they end or the app does.
//!
//! Memory: Rust ends the process when an allocation fails, and Linux when the machine runs out. `#range(100000000000)`
//! is typed quickly, and must not cost the user the other documents. The library's allocator therefore counts what an
//! engine's threads take, and puts a thread to sleep for good that goes over its engine's limit, before it allocates.
//! The engine is then abandoned as above.

use std::alloc::{GlobalAlloc, Layout, System};
use std::cell::Cell;
use std::sync::atomic::{AtomicBool, AtomicIsize, AtomicUsize, Ordering};
use std::sync::Mutex;
use std::time::Duration;

/// The state of one engine that its threads and its callers share. Never freed: an abandoned thread may still look.
pub struct Control {
    /// Nobody waits for this engine any more: what it asks for is refused.
    stopped: AtomicBool,
    /// A thread of it went over the memory limit (and sleeps).
    over: AtomicBool,
    /// Bytes its threads allocated and did not free (nearly: see `FLUSH`).
    used: AtomicIsize,
    limit: AtomicUsize,
    /// (only there can a thread's own priority be lowered from outside)
    #[cfg(any(target_os = "linux", target_os = "android"))]
    threads: Mutex<Vec<libc::pid_t>>,
}

impl Control {
    pub fn new(limit: usize) -> &'static Self {
        Box::leak(Box::new(Self {
            stopped: AtomicBool::new(false),
            over: AtomicBool::new(false),
            used: AtomicIsize::new(0),
            limit: AtomicUsize::new(if limit == 0 { usize::MAX } else { limit }),
            #[cfg(any(target_os = "linux", target_os = "android"))]
            threads: Mutex::new(Vec::new()),
        }))
    }
    pub fn stopped(&self) -> bool {
        self.stopped.load(Ordering::Relaxed)
    }
    pub fn over(&self) -> bool {
        self.over.load(Ordering::Relaxed)
    }
    /// How much of what it may take is taken (0 to 1).
    pub fn fullness(&self) -> f64 {
        self.used.load(Ordering::Relaxed).max(0) as f64 / self.limit.load(Ordering::Relaxed) as f64
    }
    /// Nobody waits any more: its threads run on only when nothing else wants the processor (Linux and Android; elsewhere
    /// at their normal priority).
    pub fn stop(&self) {
        self.stopped.store(true, Ordering::Relaxed);
        #[cfg(any(target_os = "linux", target_os = "android"))]
        if let Ok(threads) = self.threads.lock() {
            for &tid in threads.iter() {
                // (it cannot fail in a way that matters)
                unsafe { libc::setpriority(libc::PRIO_PROCESS as _, tid as _, 19) };
            }
        }
    }
    /// The calling thread works for this engine from now on.
    pub fn adopt_thread(&'static self) {
        CONTROL.with(|c| c.set(Some(self)));
        #[cfg(any(target_os = "linux", target_os = "android"))]
        if let Ok(mut threads) = self.threads.lock() {
            threads.push(unsafe { libc::syscall(libc::SYS_gettid) } as libc::pid_t);
        }
    }

    fn take(&self, size: usize) {
        let mine = DELTA.with(|d| {
            let now = d.get() + size as isize;
            d.set(now);
            now
        });
        if mine > FLUSH || size as isize > FLUSH {
            DELTA.with(|d| d.set(0));
            let used = (self.used.fetch_add(mine, Ordering::Relaxed) + mine).max(0) as usize;
            let limit = self.limit.load(Ordering::Relaxed);
            if used > limit {
                self.over.store(true, Ordering::Relaxed);
                // (small ones get some more: they are often made while a lock is held that other engines need too)
                if size > SMALL || used > limit.saturating_add(limit / 4) {
                    loop {
                        std::thread::sleep(Duration::from_secs(3600));
                    }
                }
            }
        }
    }
    fn give(&self, size: usize) {
        DELTA.with(|d| {
            let now = d.get() - size as isize;
            if now < -FLUSH {
                d.set(0);
                self.used.fetch_add(now, Ordering::Relaxed);
            } else {
                d.set(now);
            }
        });
    }
}

/// A thread tells its engine what it took once it is this much (an atomic counter for each allocation would be slow).
const FLUSH: isize = 1 << 20;
const SMALL: usize = 64 << 10;

/// Free what an engine's threads made on another thread: it is counted as given back.
pub fn give_back<T>(control: &'static Control, what: T) {
    let before = CONTROL.with(|c| c.replace(Some(control)));
    let delta = DELTA.with(|d| d.replace(0));
    drop(what);
    control
        .used
        .fetch_add(DELTA.with(|d| d.replace(delta)), Ordering::Relaxed);
    CONTROL.with(|c| c.set(before));
}

thread_local! {
    static CONTROL: Cell<Option<&'static Control>> = const { Cell::new(None) };
    static DELTA: Cell<isize> = const { Cell::new(0) };
}

fn control() -> Option<&'static Control> {
    CONTROL.try_with(Cell::get).ok().flatten()
}

struct Guarded;

// (Every request goes on to the system's allocator unchanged; only the counting is ours.)
unsafe impl GlobalAlloc for Guarded {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        if let Some(c) = control() {
            c.take(layout.size());
        }
        System.alloc(layout)
    }
    unsafe fn alloc_zeroed(&self, layout: Layout) -> *mut u8 {
        if let Some(c) = control() {
            c.take(layout.size());
        }
        System.alloc_zeroed(layout)
    }
    unsafe fn realloc(&self, ptr: *mut u8, layout: Layout, new_size: usize) -> *mut u8 {
        if let Some(c) = control() {
            if new_size > layout.size() {
                c.take(new_size - layout.size());
            } else {
                c.give(layout.size() - new_size);
            }
        }
        System.realloc(ptr, layout, new_size)
    }
    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        if let Some(c) = control() {
            c.give(layout.size());
        }
        System.dealloc(ptr, layout)
    }
}

#[global_allocator]
static ALLOCATOR: Guarded = Guarded;
