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
use typst::syntax::package::{PackageManifest, PackageSpec};
use typst::syntax::{DiagSpan, FileId, RootedPath, Source, VirtualPath, VirtualRoot};
use typst::text::{Font, FontBook, FontInfo};
use typst::utils::LazyHash;
use typst::{Library, LibraryExt, World, WorldExt};
use typst_kit::fonts::FontStore;
use typst_layout::PagedDocument;
use typst_pdf::PdfOptions;

use crate::guard::Control;
use crate::places::{self, Entry, Place, Spot};

/// A picture or a data file bigger than this is refused.
const MAX_FILE: u64 = 256 << 20;
/// A package that unpacks to more than this is refused.
const MAX_PACKAGE: u64 = 128 << 20;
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
    /// Packages it imports that are not on this machine ("@preview/name:1.2.3"), sorted, each once.
    pub missing_packages: Vec<String>,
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
    /// Texts of files of the folder that win over what is on the disk (other files open in the app, not yet saved).
    pub overlays: Vec<(PathBuf, String)>,
}

#[derive(Clone, Debug)]
pub struct Config {
    /// Also the fonts installed on the machine, not only those that come with the library.
    pub system_fonts: bool,
    /// Bytes the compiler may take; 0: no limit.
    pub memory_limit: usize,
    /// Threads; 0: as many as sensible.
    pub threads: usize,
    /// Where packages are looked for.
    pub packages: PackageDirs,
}

/// The path without symbolic links, as `fs::canonicalize`; on Windows without the `\\?\` that it puts in front there
/// (`C:\x`, as the app and its user know the file; a path longer than Windows takes without it keeps it).
fn canonical(path: impl AsRef<Path>) -> std::io::Result<PathBuf> {
    let path = fs::canonicalize(path)?;
    #[cfg(windows)]
    {
        const MAX_PATH: usize = 260;
        if let Some(plain) = path.to_str().and_then(|p| p.strip_prefix(r"\\?\")) {
            // (not `\\?\UNC\server\share`, and others that only the long form can name)
            if plain.as_bytes().get(1) == Some(&b':') && plain.len() < MAX_PATH {
                return Ok(PathBuf::from(plain));
            }
        }
    }
    Ok(path)
}

// --- packages -------------------------------------------------------------------------------------------------------

/// Where packages are (qt/docs/features/typst.md, "Packages"): Typst's own folders, as its command line has them, so a
/// package put there by hand or downloaded by Typst is found too. Nothing is ever downloaded here.
#[derive(Clone, Debug, Default)]
pub struct PackageDirs {
    /// Packages put there by hand (`@local/…` among them): `TYPST_PACKAGE_PATH`, or `~/.local/share/typst/packages`
    pub data: Option<PathBuf>,
    /// Downloaded packages: `TYPST_PACKAGE_CACHE_PATH`, or `~/.cache/typst/packages`
    pub cache: Option<PathBuf>,
}

impl PackageDirs {
    pub fn system() -> Self {
        let env = |key: &str| std::env::var_os(key).filter(|v| !v.is_empty()).map(PathBuf::from);
        Self {
            data: env("TYPST_PACKAGE_PATH").or_else(|| dirs::data_dir().map(|d| d.join("typst/packages"))),
            cache: env("TYPST_PACKAGE_CACHE_PATH").or_else(|| dirs::cache_dir().map(|d| d.join("typst/packages"))),
        }
    }

    /// The folder of a package (without symbolic links), if it is here.
    fn find(&self, spec: &PackageSpec) -> Option<PathBuf> {
        let sub = format!("{}/{}/{}", spec.namespace, spec.name, spec.version);
        [&self.data, &self.cache]
            .into_iter()
            .flatten()
            .map(|dir| dir.join(&sub))
            .find(|dir| dir.is_dir())
            .and_then(|dir| canonical(dir).ok())
    }
}

/// The packages that `.typ` files under `folder` import: the text of each `"@namespace/name:1.2.3"` in them. Typst stops
/// at the first import it cannot resolve, so a compilation names one missing package; this names the others too.
/// Hidden folders are skipped, and in a package (`package`) those that are not part of what it gives (its docs, tests,
/// examples and the template of `typst init`, which import packages of their own); at most `MAX_SCANNED` files of at
/// most `MAX_FILE` bytes are read.
fn imports_under(folder: &Path, package: bool, found: &mut Vec<PackageSpec>) {
    const NOT_OF_A_PACKAGE: [&str; 7] = ["docs", "doc", "tests", "test", "examples", "example", "template"];
    const MAX_SCANNED: usize = 4000;
    let mut todo = vec![folder.to_path_buf()];
    let mut read = 0;
    while let Some(dir) = todo.pop() {
        let Ok(entries) = fs::read_dir(&dir) else { continue };
        for entry in entries.flatten() {
            let path = entry.path();
            let name = entry.file_name();
            let name = name.to_string_lossy();
            let skipped = name.starts_with('.') || (package && dir == folder && NOT_OF_A_PACKAGE.contains(&&*name));
            let Ok(kind) = entry.file_type() else { continue };
            if kind.is_dir() && !skipped {
                todo.push(path);
            } else if kind.is_file() && path.extension().is_some_and(|e| e == "typ") {
                read += 1;
                if read > MAX_SCANNED {
                    return;
                }
                if entry.metadata().map_or(true, |m| m.len() > MAX_FILE) {
                    continue;
                }
                if let Ok(text) = fs::read_to_string(&path) {
                    imports_in(&text, found);
                }
            }
        }
    }
}

/// The package specs written in a text as strings (`"@preview/cetz:0.4.0"`).
fn imports_in(text: &str, found: &mut Vec<PackageSpec>) {
    for (at, _) in text.match_indices("\"@") {
        let rest = &text[at + 1..];
        let Some(end) = rest.find(['"', '\n']) else { continue };
        // ("@preview/cetz:0.4.0/src/x.typ" is a path into it: the spec is before the slash after the version)
        let mut spec = &rest[..end];
        if let Some(colon) = spec.find(':') {
            if let Some(slash) = spec[colon..].find('/') {
                spec = &spec[..colon + slash];
            }
        }
        if let Ok(spec) = spec.parse::<PackageSpec>() {
            if !found.contains(&spec) {
                found.push(spec);
            }
        }
    }
}

impl PackageDirs {
    /// The packages that `text` and the files under `folder` import, and theirs in turn: the folders of those that are
    /// here, and the names of those that are not.
    fn used_under(&self, text: &str, folder: Option<&Path>) -> (Vec<PathBuf>, Vec<String>) {
        let mut specs = Vec::new();
        imports_in(text, &mut specs);
        if let Some(folder) = folder {
            imports_under(folder, false, &mut specs);
        }
        let (mut here, mut missing) = (Vec::new(), Vec::new());
        let mut i = 0;
        while i < specs.len() {
            match self.find(&specs[i]) {
                Some(dir) => {
                    imports_under(&dir, true, &mut specs);
                    here.push(dir);
                }
                None => missing.push(specs[i].to_string()),
            }
            i += 1;
        }
        (here, missing)
    }
}

/// Wraps a reader so that it fails past `left` bytes (an archive that unpacks to far more than it is).
struct Limited<R> {
    inner: R,
    left: u64,
}
impl<R: std::io::Read> std::io::Read for Limited<R> {
    fn read(&mut self, buf: &mut [u8]) -> std::io::Result<usize> {
        let n = self.inner.read(buf)?;
        if n as u64 > self.left {
            return Err(std::io::Error::other(format!(
                "it unpacks to more than {} MB",
                MAX_PACKAGE >> 20
            )));
        }
        self.left -= n as u64;
        Ok(n)
    }
}

/// Where a package's archive comes from.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ArchiveKind {
    /// Typst Universe (`@preview`): its files at the top; into the folder of downloaded packages.
    Universe,
    /// A tag of a Git repository, as GitHub or GitLab give it (any namespace but `@preview`): its files in one folder at
    /// the top; into the folder of packages put there by hand, where the `typst` program looks for them too.
    Repository,
}

/// Unpack a package's archive (which the app downloaded) where the next compilation finds it. Its `typst.toml` must name
/// the package and version that were asked for. One that is there already is left as it is. Its files cannot land
/// outside of its folder (the archive's paths are checked), and a half-unpacked one is never seen.
pub fn install_package(dirs: &PackageDirs, spec: &str, archive: &[u8], kind: ArchiveKind) -> Result<(), String> {
    let spec: PackageSpec = spec.parse().map_err(|e| format!("{spec}: {e}"))?;
    let folder = match kind {
        ArchiveKind::Universe if spec.namespace == "preview" => dirs.cache.as_ref(),
        ArchiveKind::Universe => return Err(format!("{spec} is no package of Typst Universe")),
        ArchiveKind::Repository if spec.namespace == "preview" => {
            return Err(format!("{spec} comes from Typst Universe, not from a repository"))
        }
        ArchiveKind::Repository => dirs.data.as_ref(),
    };
    let folder = folder.ok_or("there is no folder for packages")?;
    let store = typst_kit::packages::FsPackages::new(folder);
    if store.obtain(&spec).is_some() {
        return Ok(());
    }
    let malformed = |why: String| PackageError::MalformedArchive(Some(why.into()));
    store
        .store(&spec, |dir| {
            let mut tar = tar::Archive::new(Limited {
                inner: flate2::read::GzDecoder::new(archive),
                left: MAX_PACKAGE,
            });
            tar.set_preserve_permissions(false);
            tar.set_preserve_mtime(false);
            tar.set_unpack_xattrs(false);
            tar.set_overwrite(false);
            tar.unpack(dir).map_err(|e| malformed(e.to_string()))?;
            if kind == ArchiveKind::Repository {
                lift_single_folder(dir).map_err(|e| malformed(e.to_string()))?;
            }
            let manifest = fs::read_to_string(dir.join("typst.toml"))
                .map_err(|_| malformed("it has no typst.toml".into()))?;
            let manifest: PackageManifest =
                toml::from_str(&manifest).map_err(|e| malformed(format!("its typst.toml: {}", e.message())))?;
            manifest.validate(&spec).map_err(|e| malformed(e.to_string()))?;
            Ok(())
        })
        .map_err(|e| e.to_string())
}

/// An archive of a repository has its files in one folder (`kinetic-kit-0.2.2/`): they go up into `dir`.
fn lift_single_folder(dir: &Path) -> std::io::Result<()> {
    let entries: Vec<_> = fs::read_dir(dir)?.collect::<Result<_, _>>()?;
    let [only] = entries.as_slice() else { return Ok(()) };
    if !only.file_type()?.is_dir() || dir.join("typst.toml").exists() {
        return Ok(());
    }
    let top = dir.join(".xqt-top");
    fs::rename(only.path(), &top)?;
    for entry in fs::read_dir(&top)? {
        let entry = entry?;
        fs::rename(entry.path(), dir.join(entry.file_name()))?;
    }
    fs::remove_dir(top)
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
            // (where Android keeps them, which Typst's search does not know)
            #[cfg(target_os = "android")]
            store.extend(typst_kit::fonts::scan(Path::new("/system/fonts")));
        }
        Arc::new(store)
    };
    if system {
        ALL.get_or_init(|| make(true)).clone()
    } else {
        BUNDLED.get_or_init(|| make(false)).clone()
    }
}

/// The fonts of a document (qt/docs/features/typst.md, "Fonts"): its own (`extra`, which win over the others of the same
/// name), then the bundled and the machine's.
pub struct Fonts {
    extra: FontStore,
    extra_count: usize,
    base: Arc<FontStore>,
    /// (both books in one; the base's own if there are no others)
    book: Option<LazyHash<FontBook>>,
}

impl Fonts {
    fn new(extra: FontStore, base: Arc<FontStore>) -> Self {
        let mut extra_count = 0;
        while extra.book().info(extra_count).is_some() {
            extra_count += 1;
        }
        let book = (extra_count > 0).then(|| {
            let infos = (0..extra_count).filter_map(|i| extra.book().info(i).cloned());
            let mut i = 0;
            let base_infos = std::iter::from_fn(|| {
                let info = base.book().info(i).cloned();
                i += 1;
                info
            });
            LazyHash::new(FontBook::from_infos(infos.chain(base_infos)))
        });
        Self { extra, extra_count, base, book }
    }
    fn book(&self) -> &LazyHash<FontBook> {
        self.book.as_ref().unwrap_or_else(|| self.base.book())
    }
    fn font(&self, index: usize) -> Option<Font> {
        if index < self.extra_count {
            self.extra.font(index)
        } else {
            self.base.font(index - self.extra_count)
        }
    }
}

/// A font file and what tells that it changed.
type FontFile = (PathBuf, u64, Option<SystemTime>);

/// The font files a document sees besides the bundled and the machine's: those in its folder and below, in the folders of
/// `TYPST_FONT_PATHS` (as the `typst` program has them), and in the `fonts` folder of each package it uses (which Typst
/// itself does not do yet; templates bring their fonts so). Hidden folders are skipped, and at most `MAX_WALKED`
/// entries are looked at in all.
fn font_files(folders: &[PathBuf]) -> Vec<FontFile> {
    const MAX_WALKED: usize = 20_000;
    let mut out = Vec::new();
    let mut walked = 0;
    let mut todo: Vec<PathBuf> = folders.to_vec();
    while let Some(dir) = todo.pop() {
        let Ok(entries) = fs::read_dir(&dir) else { continue };
        for entry in entries.flatten() {
            walked += 1;
            if walked > MAX_WALKED {
                out.sort();
                return out;
            }
            let path = entry.path();
            if entry.file_name().to_string_lossy().starts_with('.') {
                continue;
            }
            let Ok(kind) = entry.file_type() else { continue };
            if kind.is_dir() {
                todo.push(path);
            } else if kind.is_file()
                && path.extension().is_some_and(|e| {
                    ["ttf", "otf", "ttc", "otc"].iter().any(|f| e.eq_ignore_ascii_case(f))
                })
            {
                let meta = entry.metadata().ok();
                out.push((
                    path,
                    meta.as_ref().map_or(0, |m| m.len()),
                    meta.and_then(|m| m.modified().ok()),
                ));
            }
        }
    }
    out.sort();
    out.dedup();
    out
}

/// The fonts of the last document, kept while its font files stay the same; looked at again after `RECHECK`.
struct FontCache {
    root: Option<PathBuf>,
    checked: Instant,
    files: Vec<FontFile>,
    fonts: Arc<Fonts>,
}
const RECHECK: Duration = Duration::from_secs(3);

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
    fonts: Arc<Fonts>,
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
    packages: PackageDirs,
    missing: Mutex<Vec<String>>,
    /// (without symbolic links)
    overlays: HashMap<PathBuf, String>,
}

impl Snapshot {
    /// The only way to a file. A document reads files of its own folder and the folders in it: a path cannot leave it
    /// (Typst itself refuses `..` above the root, and takes `/x` as `x` in the folder), a symbolic link that leads out
    /// is refused here, and so is everything that is no plain file (reading a pipe would never end). A package's files
    /// come from its folder in Typst's package folders (`PackageDirs`), under the same rules; a package that is not
    /// there is noted as missing (the app offers to download it) and refused.
    fn read(&self, id: FileId) -> FileResult<Cached> {
        if self.control.stopped() {
            return Err(FileError::AccessDenied);
        }
        let path = id.get().vpath();
        let shown = PathBuf::from(path.get_without_slash());
        let (root, in_package) = match id.get().root() {
            VirtualRoot::Package(spec) => match self.packages.find(spec) {
                Some(dir) => (dir, true),
                None => {
                    self.missing.lock().unwrap().push(spec.to_string());
                    return Err(FileError::Package(PackageError::NotFound(spec.clone())));
                }
            },
            VirtualRoot::Project => match &self.root {
                Some(root) => (root.clone(), false),
                None => return Err(FileError::NotFound(shown)),
            },
        };
        let wanted = path.realize(&root)?;
        if !in_package {
            self.asked.lock().unwrap().push(wanted.clone());
        }
        let real = canonical(&wanted).map_err(|e| FileError::from_io(e, &shown))?;
        if !real.starts_with(&root) {
            return Err(FileError::Other(Some(if in_package {
                "it is outside of its package's folder".into()
            } else {
                "it is outside of the document's folder".into()
            })));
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
        if let Some(text) = self.overlays.get(&real) {
            // (never kept for later: `modified` None is never taken from the cache)
            return Ok(Cached {
                modified: None,
                size: text.len() as u64,
                bytes: Bytes::from_string(text.clone()),
                source: None,
            });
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
        let root = match id.get().root() {
            VirtualRoot::Package(spec) => self.packages.find(spec),
            VirtualRoot::Project => self.root.clone(),
        };
        if let Some(real) = root.and_then(|r| canonical(id.get().vpath().realize(&r).ok()?).ok()) {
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
    /// The files of the document's folder and those in it that a document may name (for the completion of paths)
    pub(crate) fn project_files(&self) -> Vec<FileId> {
        const MAX: usize = 2000;
        let Some(root) = self.root.as_deref() else { return Vec::new() };
        let mut found = Vec::new();
        let mut folders = vec![root.to_path_buf()];
        while let Some(folder) = folders.pop() {
            let Ok(entries) = fs::read_dir(&folder) else { continue };
            for entry in entries.flatten() {
                if found.len() >= MAX {
                    return found;
                }
                let path = entry.path();
                let name = entry.file_name();
                if name.to_string_lossy().starts_with('.') {
                    continue;
                }
                let Ok(kind) = entry.file_type() else { continue };
                if kind.is_dir() {
                    folders.push(path);
                } else if kind.is_file() {
                    let Ok(relative) = path.strip_prefix(root) else { continue };
                    let Some(relative) = relative.to_str() else { continue };
                    if let Ok(vpath) = VirtualPath::new(relative.replace('\\', "/")) {
                        found.push(FileId::new(RootedPath::new(VirtualRoot::Project, vpath)));
                    }
                }
            }
        }
        found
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
    /// The engine's threads, for questions about it (`ask`); they stay with it
    pool: Arc<ThreadPool>,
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
    pub(crate) fn world(&self) -> &Snapshot {
        &self.world
    }
    pub(crate) fn paged(&self) -> &PagedDocument {
        &self.pages
    }
    /// `f` on a thread of the engine (under its memory limit), waited for at most `limit`: `None` after that, or when
    /// the engine is stopped. (A question that does not end is left to end on its own, at the lowest priority.)
    pub fn ask<T: Send + 'static>(self: &Arc<Self>, limit: Duration, f: impl FnOnce(&Document) -> T + Send + 'static) -> Option<T> {
        if self.control().stopped() {
            return None;
        }
        let (done, result) = channel();
        let me = self.clone();
        self.pool.spawn(move || {
            let answer = catch_unwind(AssertUnwindSafe(|| f(&me)));
            let _ = done.send(answer);
        });
        match result.recv_timeout(limit) {
            Ok(Ok(answer)) => Some(answer),
            _ => None,
        }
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
    /// `file`: from the document's folder; `None`: the document itself.
    pub fn spot_of(&self, file: Option<&str>, offset: usize) -> Option<Spot> {
        places::spot_of(&self.index, file, offset)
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
fn compile(world: Arc<Snapshot>, pool: Arc<ThreadPool>) -> Outcome {
    let compiled = typst::compile::<PagedDocument>(&*world);
    let mut diagnostics: Vec<Diagnostic> = Vec::new();
    let outcome = |status, document, pdf, mut found: Vec<Diagnostic>| {
        found.extend(compiled.warnings.iter().map(|d| diagnostic(&world, d)));
        let mut files = std::mem::take(&mut *world.asked.lock().unwrap());
        files.sort();
        files.dedup();
        world.data.lock().unwrap().clear(); // (the pictures: the document has what it needs of them)
        let mut missing_packages = std::mem::take(&mut *world.missing.lock().unwrap());
        if !missing_packages.is_empty() {
            missing_packages.extend(
                world
                    .packages
                    .used_under(world.main.text(), world.root.as_deref())
                    .1,
            );
        }
        missing_packages.sort();
        missing_packages.dedup();
        Outcome {
            status,
            diagnostics: found,
            document,
            pdf,
            files,
            missing_packages,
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
                    pool: pool.clone(),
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
    pool: Arc<ThreadPool>,
    library: Arc<LazyHash<Library>>,
    cache: Arc<Mutex<FileCache>>,
    main: Mutex<Option<Source>>,
    broken: Mutex<Option<Status>>,
    fonts: Mutex<Option<FontCache>>,
}

impl Engine {
    /// The fonts for a document in `root`: those of the last one while nothing changed.
    fn fonts_of(&self, root: Option<&Path>, main: &Source) -> Arc<Fonts> {
        let mut cache = self.fonts.lock().unwrap();
        if let Some(c) = cache.as_ref() {
            if c.root.as_deref() == root && c.checked.elapsed() < RECHECK {
                return c.fonts.clone();
            }
        }
        let mut folders: Vec<PathBuf> = root.into_iter().map(Path::to_path_buf).collect();
        if let Some(paths) = std::env::var_os("TYPST_FONT_PATHS") {
            folders.extend(std::env::split_paths(&paths).filter(|p| !p.as_os_str().is_empty()));
        }
        let (packages, _) = self.config.packages.used_under(main.text(), root);
        folders.extend(packages.into_iter().map(|p| p.join("fonts")));
        let files = font_files(&folders);
        if let Some(c) = cache.as_mut() {
            if c.root.as_deref() == root && c.files == files {
                c.checked = Instant::now();
                return c.fonts.clone();
            }
        }
        let mut extra = FontStore::new();
        for (path, size, _) in &files {
            if *size > MAX_FILE {
                continue;
            }
            let Ok(data) = fs::read(path) else { continue };
            for (index, info) in FontInfo::iter(&data).enumerate() {
                extra.push((typst_kit::fonts::FontPath { path: path.clone(), index: index as u32 }, info));
            }
        }
        let fonts = Arc::new(Fonts::new(extra, fonts(self.config.system_fonts)));
        *cache = Some(FontCache {
            root: root.map(Path::to_path_buf),
            checked: Instant::now(),
            files,
            fonts: fonts.clone(),
        });
        fonts
    }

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
            pool: Arc::new(pool),
            library: Arc::new(LazyHash::new(Library::default())),
            cache: Arc::default(),
            main: Mutex::new(None),
            broken: Mutex::new(None),
            fonts: Mutex::new(None),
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
        let root = canonical(folder).ok();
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
            fonts: self.fonts_of(root.as_deref(), &main),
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
            packages: self.config.packages.clone(),
            missing: Mutex::default(),
            overlays: request
                .overlays
                .iter()
                .filter_map(|(path, text)| Some((canonical(path).ok()?, text.clone())))
                .collect(),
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
            missing_packages: Vec::new(),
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
        let pool = self.pool.clone();
        self.pool.spawn(move || {
            let outcome = catch_unwind(AssertUnwindSafe(|| {
                let outcome = compile(world, pool);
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
