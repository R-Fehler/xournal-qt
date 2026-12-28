//! Typst documents compiled for the app (qt/docs/features/typst.md): the source of one file in; pages as PDF, errors
//! and warnings with their places out. Plain Rust; the C API over it is in `ffi.rs`.

use std::collections::HashMap;
use std::fs;
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU8, AtomicUsize, Ordering};
use std::sync::mpsc::{channel, RecvTimeoutError};
use std::sync::{Arc, Mutex, OnceLock};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

use rayon::{ThreadPool, ThreadPoolBuilder};
use typst::diag::{FileError, FileResult, PackageError, Severity, SourceDiagnostic};
use typst::foundations::{Bytes, Datetime, Duration as TypstDuration};
use typst::syntax::{DiagSpan, FileId, RootedPath, Source, VirtualPath, VirtualRoot};
use typst::text::{Font, FontBook};
use typst::utils::LazyHash;
use typst::{Library, LibraryExt, World, WorldExt};
use typst_kit::fonts::FontStore;
use typst_layout::PagedDocument;
use typst_pdf::PdfOptions;

use crate::guard::Control;
use crate::places::{self, Entry, Place, Spot};

/// A picture or a data file bigger than this is refused.
const MAX_FILE: u64 = 256 << 20;
/// Deeply nested documents need room; the pages of a stack are only taken when they are used.
const STACK: usize = 64 << 20;

/// What a compilation came to.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
#[repr(i32)]
pub enum Status {
    /// The document is there (perhaps with warnings).
    Ok = 0,
    /// The source has errors.
    Errors = 1,
    /// It took longer than allowed. The engine is of no use any more.
    TimedOut = 2,
    /// `cancel` was called. The engine is of no use any more.
    Cancelled = 3,
    /// It wanted more memory than allowed. The engine is of no use any more.
    OutOfMemory = 4,
    /// The compiler itself failed (a panic); the message is an error without a place.
    Failed = 5,
}

/// An error or a warning, and where.
#[derive(Clone, Debug)]
pub struct Diagnostic {
    pub error: bool,
    pub message: String,
    /// What Typst suggests, a line each.
    pub hints: String,
    /// The file it is in, from the document's folder; `None`: no place, or the document itself (`main`).
    pub file: Option<String>,
    /// The bytes of that file it is about; `None`: it has no place.
    pub range: Option<(usize, usize)>,
    /// The line and the column (characters) of its beginning, counted from 1; 0: none.
    pub line: usize,
    pub column: usize,
}

pub struct Outcome {
    pub status: Status,
    pub diagnostics: Vec<Diagnostic>,
    pub document: Option<Document>,
    pub pdf: Vec<u8>,
    /// Files of the folder the document read or looked for (absolute): a change of one changes the document.
    pub files: Vec<PathBuf>,
}

/// What is compiled.
pub struct Request {
    pub text: String,
    /// The document's file (it need not hold `text`, or exist): its folder is what may be read.
    pub path: PathBuf,
    /// The local time's distance to UTC, for `datetime.today()`.
    pub utc_offset_minutes: i32,
    /// `None`: as long as it takes.
    pub limit: Option<Duration>,
}

#[derive(Clone, Copy, Debug)]
pub struct Config {
    /// Also the fonts installed on the machine, not only those that come with the library.
    pub system_fonts: bool,
    /// Bytes the compiler may take; 0: no limit.
    pub memory_limit: usize,
    /// Threads; 0: as many as sensible.
    pub threads: usize,
}

// --- fonts ----------------------------------------------------------------------------------------------------------

/// The fonts, read once per process: the bundled ones first (they win over an installed one of the same name).
fn fonts(system: bool) -> Arc<FontStore> {
    static BUNDLED: OnceLock<Arc<FontStore>> = OnceLock::new();
    static ALL: OnceLock<Arc<FontStore>> = OnceLock::new();
    let make = |system: bool| {
        let mut store = FontStore::new();
        store.extend(typst_kit::fonts::embedded());
        if system {
            store.extend(typst_kit::fonts::system());
        }
        Arc::new(store)
    };
    if system {
        ALL.get_or_init(|| make(true)).clone()
    } else {
        BUNDLED.get_or_init(|| make(false)).clone()
    }
}

// --- what a document can see ----------------------------------------------------------------------------------------

/// A file as it was read, and what tells that it changed.
#[derive(Clone)]
struct Cached {
    modified: Option<SystemTime>,
    size: u64,
    bytes: Bytes,
    source: Option<Source>,
}

/// The files read by the last compilations, so that a picture is not read again on every key.
#[derive(Default)]
struct FileCache {
    root: PathBuf,
    files: HashMap<PathBuf, Cached>,
}

/// All that Typst can see while it compiles one text: it, the fonts, and the files of its folder. Kept with the
/// document that came of it, as its places are found through the sources.
pub struct Snapshot {
    library: Arc<LazyHash<Library>>,
    fonts: Arc<FontStore>,
    /// The document's folder without symbolic links; `None`: it does not exist
    root: Option<PathBuf>,
    main: Source,
    now: i64,
    utc_offset_minutes: i32,
    control: &'static Control,
    cache: Arc<Mutex<FileCache>>,
    sources: Mutex<HashMap<FileId, FileResult<Source>>>,
    data: Mutex<HashMap<FileId, FileResult<Bytes>>>,
    asked: Mutex<Vec<PathBuf>>,
}

impl Snapshot {
    /// The only way to a file. A document reads files of its own folder and the folders in it: a path cannot leave it
    /// (Typst itself refuses `..` above the root, and takes `/x` as `x` in the folder), a symbolic link that leads out
    /// is refused here, and so is everything that is no plain file (reading a pipe would never end). Packages come
    /// from the internet, which this library has no way to: they are refused with that reason.
    fn read(&self, id: FileId) -> FileResult<Cached> {
        if self.control.stopped() {
            return Err(FileError::AccessDenied);
        }
        let path = match id.get().root() {
            VirtualRoot::Package(spec) => {
                return Err(FileError::Package(PackageError::Other(Some(
                    format!("{spec} would come from the internet, and this app does not download packages").into(),
                ))));
            }
            VirtualRoot::Project => id.get().vpath(),
        };
        let shown = PathBuf::from(path.get_without_slash());
        let Some(root) = &self.root else {
            return Err(FileError::NotFound(shown));
        };
        let wanted = path.realize(root)?;
        self.asked.lock().unwrap().push(wanted.clone());
        let real = fs::canonicalize(&wanted).map_err(|e| FileError::from_io(e, &shown))?;
        if !real.starts_with(root) {
            return Err(FileError::Other(Some(
                "it is outside of the document's folder".into(),
            )));
        }
        let meta = fs::metadata(&real).map_err(|e| FileError::from_io(e, &shown))?;
        if meta.is_dir() {
            return Err(FileError::IsDirectory);
        }
        if !meta.is_file() {
            return Err(FileError::Other(Some("it is not a plain file".into())));
        }
        if meta.len() > MAX_FILE {
            return Err(FileError::Other(Some(
                format!("it is bigger than {} MB", MAX_FILE >> 20).into(),
            )));
        }
        let (modified, size) = (meta.modified().ok(), meta.len());
        if let Some(known) = self.cache.lock().unwrap().files.get(&real) {
            if known.modified == modified && modified.is_some() && known.size == size {
                return Ok(known.clone());
            }
        }
        let bytes = fs::read(&real).map_err(|e| FileError::from_io(e, &shown))?;
        let read = Cached {
            modified,
            size,
            bytes: Bytes::new(bytes),
            source: None,
        };
        self.cache.lock().unwrap().files.insert(real, read.clone());
        Ok(read)
    }

    fn read_source(&self, id: FileId) -> FileResult<Source> {
        let mut read = self.read(id)?;
        if let Some(source) = read.source.filter(|s| s.id() == id) {
            return Ok(source);
        }
        let text = std::str::from_utf8(&read.bytes)?;
        let source = Source::new(id, text.trim_start_matches('\u{feff}').into());
        read.source = Some(source.clone());
        if let Some(real) = self
            .root
            .as_ref()
            .and_then(|r| fs::canonicalize(id.get().vpath().realize(r).ok()?).ok())
        {
            self.cache.lock().unwrap().files.insert(real, read);
        }
        Ok(source)
    }

    /// The name of a file as a user knows it: from the document's folder. `None`: the document itself.
    pub fn name_of(&self, id: FileId) -> Option<String> {
        (id != self.main.id()).then(|| match id.get().root() {
            VirtualRoot::Project => id.get().vpath().get_without_slash().into(),
            VirtualRoot::Package(spec) => format!("{spec}{}", id.get().vpath().get_with_slash()),
        })
    }
    pub fn control(&self) -> &'static Control {
        self.control
    }
    pub fn main_source(&self) -> &Source {
        &self.main
    }
}

impl World for Snapshot {
    fn library(&self) -> &LazyHash<Library> {
        &self.library
    }
    fn book(&self) -> &LazyHash<FontBook> {
        self.fonts.book()
    }
    fn main(&self) -> FileId {
        self.main.id()
    }
    fn source(&self, id: FileId) -> FileResult<Source> {
        if id == self.main.id() {
            return Ok(self.main.clone());
        }
        if let Some(known) = self.sources.lock().unwrap().get(&id) {
            return known.clone();
        }
        let source = self.read_source(id);
        // (the first answer stays: a file must not change under a compilation)
        self.sources
            .lock()
            .unwrap()
            .entry(id)
            .or_insert(source)
            .clone()
    }
    fn file(&self, id: FileId) -> FileResult<Bytes> {
        if id == self.main.id() {
            return Ok(Bytes::from_string(self.main.clone()));
        }
        if let Some(known) = self.data.lock().unwrap().get(&id) {
            return known.clone();
        }
        let bytes = self.read(id).map(|f| f.bytes);
        self.data.lock().unwrap().entry(id).or_insert(bytes).clone()
    }
    fn font(&self, index: usize) -> Option<Font> {
        // (nobody waits any more: without fonts the rest of the layout is quickly done)
        if self.control.stopped() {
            return None;
        }
        self.fonts.font(index)
    }
    fn today(&self, offset: Option<TypstDuration>) -> Option<Datetime> {
        let offset = offset.map_or(i64::from(self.utc_offset_minutes) * 60, |d| {
            d.seconds() as i64
        });
        let (year, month, day) = civil_from_days((self.now + offset).div_euclid(86_400));
        Datetime::from_ymd(year, month, day)
    }
}

/// The date `days` after 1970-01-01 (Howard Hinnant's algorithm).
fn civil_from_days(days: i64) -> (i32, u8, u8) {
    let z = days + 719_468;
    let era = z.div_euclid(146_097);
    let doe = z.rem_euclid(146_097);
    let yoe = (doe - doe / 1460 + doe / 36_524 - doe / 146_096) / 365;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let day = (doy - (153 * mp + 2) / 5 + 1) as u8;
    let month = (if mp < 10 { mp + 3 } else { mp - 9 }) as u8;
    ((yoe + era * 400 + i64::from(month <= 2)) as i32, month, day)
}

// --- the document ---------------------------------------------------------------------------------------------------

/// A compiled document, for the places of its text. Any thread; it stays valid without its engine.
pub struct Document {
    pages: PagedDocument,
    world: Arc<Snapshot>,
    /// Where each piece of the source is on the pages
    index: Vec<Entry>,
}

/// A page: its size in points, and a number that is the same as long as its picture is.
#[derive(Clone, Copy, Debug)]
pub struct Page {
    pub width: f64,
    pub height: f64,
    pub hash: u64,
}

impl Document {
    pub fn control(&self) -> &'static Control {
        self.world.control()
    }
    pub fn pages(&self) -> Vec<Page> {
        let page = |p: &typst_layout::Page| Page {
            width: (p.frame.width() + p.bleed.left + p.bleed.right).to_pt(),
            height: (p.frame.height() + p.bleed.top + p.bleed.bottom).to_pt(),
            hash: places::look(p),
        };
        self.pages.pages().iter().map(page).collect()
    }
    /// What of the sources a place of a page (points from its top left) comes from.
    pub fn place_at(&self, page: usize, x: f64, y: f64) -> Option<Place> {
        places::place_at(&self.pages, &self.world, page, x, y)
    }
    /// Where byte `offset` of the document's source is on the pages (else what is nearest to it).
    pub fn spot_of(&self, offset: usize) -> Option<Spot> {
        places::spot_of(&self.index, offset)
    }
    /// The PDF. `tagged`: with the structure that screen readers use (bigger, slower).
    pub fn pdf(&self, tagged: bool) -> Result<Vec<u8>, String> {
        let options = PdfOptions {
            tagged,
            ..Default::default()
        };
        let made = catch_unwind(AssertUnwindSafe(|| typst_pdf::pdf(&self.pages, &options)));
        match made {
            Ok(Ok(pdf)) => Ok(pdf),
            Ok(Err(errors)) => Err(errors
                .first()
                .map_or_else(String::new, |e| e.message.to_string())),
            Err(panic) => Err(panic_text(&*panic)),
        }
    }
}

fn panic_text(panic: &(dyn std::any::Any + Send)) -> String {
    let text = panic
        .downcast_ref::<&str>()
        .map(|s| s.to_string())
        .or_else(|| panic.downcast_ref::<String>().cloned());
    format!(
        "Typst failed: {}",
        text.unwrap_or_else(|| "unknown reason".into())
    )
}

fn diagnostic(world: &Snapshot, d: &SourceDiagnostic) -> Diagnostic {
    let place = |span: DiagSpan| -> Option<(FileId, std::ops::Range<usize>)> {
        let id = span.id()?;
        Some((
            id,
            catch_unwind(AssertUnwindSafe(|| world.range(span)))
                .ok()
                .flatten()?,
        ))
    };
    // Where it is: in the document or a file of its own; of an error inside of a package or without a place, the
    // call that led there
    let own = |p: &(FileId, std::ops::Range<usize>)| *p.0.get().root() == VirtualRoot::Project;
    let at = place(d.span);
    let at = match at.as_ref().filter(|p| own(p)) {
        Some(_) => at,
        None => d
            .trace
            .iter()
            .filter_map(|t| place(t.span.into()))
            .find(own)
            .or(at),
    };
    let mut out = Diagnostic {
        error: d.severity == Severity::Error,
        message: d.message.to_string(),
        hints: d
            .hints
            .iter()
            .map(|h| h.v.as_str())
            .collect::<Vec<_>>()
            .join("\n"),
        file: None,
        range: None,
        line: 0,
        column: 0,
    };
    if let Some((id, range)) = at {
        out.file = world.name_of(id);
        if let Some((line, column)) = world
            .source(id)
            .ok()
            .and_then(|s| s.lines().byte_to_line_column(range.start))
        {
            (out.line, out.column) = (line + 1, column + 1);
        }
        out.range = Some((range.start, range.end));
    }
    out
}

/// Compiles on the calling thread.
fn compile(world: Arc<Snapshot>) -> Outcome {
    let compiled = typst::compile::<PagedDocument>(&*world);
    let mut diagnostics: Vec<Diagnostic> = Vec::new();
    let outcome = |status, document, pdf, mut found: Vec<Diagnostic>| {
        found.extend(compiled.warnings.iter().map(|d| diagnostic(&world, d)));
        let mut files = std::mem::take(&mut *world.asked.lock().unwrap());
        files.sort();
        files.dedup();
        world.data.lock().unwrap().clear(); // (the pictures: the document has what it needs of them)
        Outcome {
            status,
            diagnostics: found,
            document,
            pdf,
            files,
        }
    };
    let failed = match compiled.output {
        Ok(pages) => match typst_pdf::pdf(
            &pages,
            &PdfOptions {
                tagged: false,
                ..Default::default()
            },
        ) {
            Ok(pdf) => {
                let index = places::index(&pages, &world);
                let document = Document {
                    pages,
                    world: world.clone(),
                    index,
                };
                return outcome(Status::Ok, Some(document), pdf, diagnostics);
            }
            Err(errors) => errors,
        },
        Err(errors) => errors,
    };
    diagnostics.extend(failed.iter().map(|d| diagnostic(&world, d)));
    outcome(Status::Errors, None, Vec::new(), diagnostics)
}

// --- the engine -----------------------------------------------------------------------------------------------------

/// Compilations that nobody waits for any more, and that still run.
static ABANDONED: AtomicUsize = AtomicUsize::new(0);
pub fn abandoned() -> usize {
    ABANDONED.load(Ordering::SeqCst)
}

/// Compiles one text after the other, and keeps what helps the next one: the fonts, the files read, Typst's results.
/// One compilation at a time; `cancel` from any thread.
pub struct Engine {
    config: Config,
    control: &'static Control,
    pool: ThreadPool,
    library: Arc<LazyHash<Library>>,
    cache: Arc<Mutex<FileCache>>,
    main: Mutex<Option<Source>>,
    broken: Mutex<Option<Status>>,
}

impl Engine {
    pub fn new(config: Config) -> Result<Self, String> {
        let control = Control::new(config.memory_limit);
        let threads = match config.threads {
            0 => std::thread::available_parallelism().map_or(2, |n| n.get().clamp(1, 4)),
            n => n,
        };
        let pool = ThreadPoolBuilder::new()
            .num_threads(threads)
            .stack_size(STACK)
            .thread_name(|i| format!("typst-{i}"))
            .start_handler(move |_| control.adopt_thread())
            .build()
            .map_err(|e| e.to_string())?;
        Ok(Self {
            config,
            control,
            pool,
            library: Arc::new(LazyHash::new(Library::default())),
            cache: Arc::default(),
            main: Mutex::new(None),
            broken: Mutex::new(None),
        })
    }

    pub fn control(&self) -> &'static Control {
        self.control
    }

    /// The running compilation (or the next one) ends at once, as `Cancelled`.
    pub fn cancel(&self) {
        self.control.stop();
    }

    fn snapshot(&self, request: &Request) -> Snapshot {
        let folder = request
            .path
            .parent()
            .filter(|p| !p.as_os_str().is_empty())
            .unwrap_or(Path::new("."));
        let root = fs::canonicalize(folder).ok();
        {
            let mut cache = self.cache.lock().unwrap();
            let new = root.clone().unwrap_or_default();
            if cache.root != new {
                *cache = FileCache {
                    root: new,
                    files: HashMap::new(),
                };
            }
        }
        let name = request
            .path
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or("main.typ");
        let path = VirtualPath::new(name)
            .or_else(|_| VirtualPath::new("main.typ"))
            .expect("a plain name");
        let id = FileId::new(RootedPath::new(VirtualRoot::Project, path));
        // The text before, changed: only what changed is parsed again, and the rest keeps its spans
        let mut last = self.main.lock().unwrap();
        let main = match last.take() {
            Some(mut source) if source.id() == id => {
                source.replace(&request.text);
                source
            }
            _ => Source::new(id, request.text.clone()),
        };
        *last = Some(main.clone());
        Snapshot {
            library: self.library.clone(),
            fonts: fonts(self.config.system_fonts),
            root,
            main,
            now: SystemTime::now()
                .duration_since(UNIX_EPOCH)
                .map_or(0, |d| d.as_secs() as i64),
            utc_offset_minutes: request.utc_offset_minutes,
            control: self.control,
            cache: self.cache.clone(),
            sources: Mutex::default(),
            data: Mutex::default(),
            asked: Mutex::default(),
        }
    }

    /// Compile, and wait for it: until it is done, the time is over, the memory is, or `cancel` was called. After
    /// anything but `Ok`, `Errors` and `Failed` the engine is of no use any more: every later call ends the same way.
    pub fn compile(&self, request: Request) -> Outcome {
        let nothing = |status, message: Option<String>| Outcome {
            status,
            diagnostics: message
                .map(|message| Diagnostic {
                    error: true,
                    message,
                    hints: String::new(),
                    file: None,
                    range: None,
                    line: 0,
                    column: 0,
                })
                .into_iter()
                .collect(),
            document: None,
            pdf: Vec::new(),
            files: Vec::new(),
        };
        let mut broken = self.broken.lock().unwrap();
        if let Some(status) = *broken {
            return nothing(status, None);
        }
        let world = Arc::new(
            match catch_unwind(AssertUnwindSafe(|| self.snapshot(&request))) {
                Ok(world) => world,
                Err(panic) => return nothing(Status::Failed, Some(panic_text(&*panic))),
            },
        );
        let started = Instant::now();
        let (done, result) = channel();
        // Which came first: the end of the compilation or of the waiting (for the count of abandoned ones)
        const RUNNING: u8 = 0;
        const ENDED: u8 = 1;
        const LEFT: u8 = 2;
        let state = Arc::new(AtomicU8::new(RUNNING));
        let theirs = state.clone();
        let control = self.control;
        self.pool.spawn(move || {
            let outcome = catch_unwind(AssertUnwindSafe(|| {
                let outcome = compile(world);
                // What the last three compilations did not use goes (kept longer it is no faster, and each key in 100
                // pages leaves 33 MB); more of it when it takes much of what is allowed
                typst::comemo::evict(if control.fullness() > 0.25 { 1 } else { 3 });
                outcome
            }));
            if theirs.swap(ENDED, Ordering::SeqCst) == LEFT {
                ABANDONED.fetch_sub(1, Ordering::SeqCst); // (it ended after all)
            }
            let _ = done.send(outcome);
        });
        let status = loop {
            match result.recv_timeout(Duration::from_millis(10)) {
                Ok(Ok(outcome)) => return outcome,
                Ok(Err(panic)) => return nothing(Status::Failed, Some(panic_text(&*panic))),
                Err(RecvTimeoutError::Disconnected) => return nothing(Status::Failed, None),
                Err(RecvTimeoutError::Timeout) => {}
            }
            if self.control.over() {
                break Status::OutOfMemory;
            } else if self.control.stopped() {
                break Status::Cancelled;
            } else if request.limit.is_some_and(|limit| started.elapsed() > limit) {
                break Status::TimedOut;
            }
        };
        self.control.stop();
        ABANDONED.fetch_add(1, Ordering::SeqCst);
        if state.swap(LEFT, Ordering::SeqCst) == ENDED {
            ABANDONED.fetch_sub(1, Ordering::SeqCst); // (it ended just now)
        }
        *broken = Some(status);
        nothing(status, None)
    }
}
