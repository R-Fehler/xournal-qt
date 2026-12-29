//! The C API of the Typst compiler (`include/xqt_rust.h` documents it). Plain data only; whatever is returned is freed
//! by the function named there, and no panic leaves a function.

use std::ffi::{c_char, CString};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::path::PathBuf;
use std::ptr;
use std::sync::Arc;
use std::time::Duration;

use crate::engine::{self, ArchiveKind, Config, Document, Engine, Outcome, PackageDirs, Request};
use crate::guard::{self, Control};

/// The version of Typst that is pinned in Cargo.toml.
const TYPST_VERSION: &[u8] = b"0.15.1\0";

#[repr(C)]
pub struct CPage {
    width: f64,
    height: f64,
    hash: u64,
}
#[repr(C)]
pub struct CDiagnostic {
    message: *const c_char,
    hints: *const c_char,
    /// Null: the document itself, or no place
    file: *const c_char,
    /// `start > end`: no place
    start: u64,
    end: u64,
    line: u32,
    column: u32,
    is_error: i32,
}
#[repr(C)]
pub struct CResult {
    status: i32,
    pdf: *const u8,
    pdf_size: usize,
    pages: *const CPage,
    page_count: usize,
    diagnostics: *const CDiagnostic,
    diagnostic_count: usize,
    files: *const *const c_char,
    file_count: usize,
    missing_packages: *const *const c_char,
    missing_package_count: usize,
}
/// A text that wins over a file on the disk.
#[repr(C)]
pub struct COverlay {
    path: *const c_char,
    path_size: usize,
    text: *const c_char,
    text_size: usize,
}
#[repr(C)]
pub struct CPlace {
    file: *const c_char,
    offset: u64,
}
#[repr(C)]
pub struct CSpot {
    page: u32,
    exact: i32,
    x: f64,
    y: f64,
    width: f64,
    height: f64,
    caret: f64,
}

/// A result with what its pointers point to. `shown` first: a pointer to the one is a pointer to the other.
#[repr(C)]
struct Held {
    shown: CResult,
    pdf: Vec<u8>,
    pages: Vec<CPage>,
    diagnostics: Vec<CDiagnostic>,
    strings: Vec<CString>,
    files: Vec<*const c_char>,
    missing: Vec<*const c_char>,
    document: Option<Arc<Document>>,
    control: &'static Control,
}

fn c_string(text: &str) -> CString {
    CString::new(text.replace('\0', "\u{fffd}")).unwrap_or_default()
}

fn hold(outcome: Outcome, control: &'static Control) -> Box<Held> {
    let mut strings: Vec<CString> = Vec::new();
    let mut keep = |text: &str| {
        strings.push(c_string(text));
        strings.last().unwrap().as_ptr() // (its bytes stay where they are when the list grows)
    };
    let diagnostics = outcome
        .diagnostics
        .iter()
        .map(|d| CDiagnostic {
            message: keep(&d.message),
            hints: keep(&d.hints),
            file: d.file.as_ref().map_or(ptr::null(), |f| keep(f)),
            start: d.range.map_or(1, |r| r.0 as u64),
            end: d.range.map_or(0, |r| r.1 as u64),
            line: d.line as u32,
            column: d.column as u32,
            is_error: d.error.into(),
        })
        .collect();
    // (a name that is no UTF-8 cannot be watched for changes: left out)
    let files = outcome
        .files
        .iter()
        .filter_map(|f| f.to_str())
        .map(&mut keep)
        .collect();
    let missing = outcome.missing_packages.iter().map(|p| keep(p)).collect();
    let pages = outcome
        .document
        .iter()
        .flat_map(|d| d.pages())
        .map(|p| CPage {
            width: p.width,
            height: p.height,
            hash: p.hash,
        })
        .collect();
    let mut held = Box::new(Held {
        shown: CResult {
            status: outcome.status as i32,
            pdf: ptr::null(),
            pdf_size: outcome.pdf.len(),
            pages: ptr::null(),
            page_count: 0,
            diagnostics: ptr::null(),
            diagnostic_count: 0,
            files: ptr::null(),
            file_count: 0,
            missing_packages: ptr::null(),
            missing_package_count: 0,
        },
        pdf: outcome.pdf,
        pages,
        diagnostics,
        strings,
        files,
        missing,
        document: outcome.document.map(Arc::new),
        control,
    });
    held.shown.pdf = held.pdf.as_ptr();
    held.shown.pages = held.pages.as_ptr();
    held.shown.page_count = held.pages.len();
    held.shown.diagnostics = held.diagnostics.as_ptr();
    held.shown.diagnostic_count = held.diagnostics.len();
    held.shown.files = held.files.as_ptr();
    held.shown.file_count = held.files.len();
    held.shown.missing_packages = held.missing.as_ptr();
    held.shown.missing_package_count = held.missing.len();
    held
}

/// `f`, or `other` should it panic.
fn safe<T>(other: T, f: impl FnOnce() -> T) -> T {
    catch_unwind(AssertUnwindSafe(f)).unwrap_or(other)
}

unsafe fn text<'a>(data: *const c_char, size: usize) -> std::borrow::Cow<'a, str> {
    if data.is_null() || size == 0 {
        return "".into();
    }
    String::from_utf8_lossy(std::slice::from_raw_parts(data.cast(), size))
}

#[no_mangle]
pub extern "C" fn xqt_typst_version() -> *const c_char {
    TYPST_VERSION.as_ptr().cast()
}

#[no_mangle]
pub extern "C" fn xqt_typst_abandoned() -> usize {
    engine::abandoned()
}

#[no_mangle]
pub extern "C" fn xqt_typst_engine_new(system_fonts: i32, memory_limit: u64) -> *mut Engine {
    let config = Config {
        system_fonts: system_fonts != 0,
        memory_limit: usize::try_from(memory_limit).unwrap_or(usize::MAX),
        threads: 0,
        packages: PackageDirs::system(),
    };
    safe(ptr::null_mut(), || {
        Engine::new(config).map_or(ptr::null_mut(), |e| Box::into_raw(Box::new(e)))
    })
}

/// # Safety
/// See `xqt_rust.h`.
#[no_mangle]
pub unsafe extern "C" fn xqt_typst_engine_free(engine: *mut Engine) {
    if !engine.is_null() {
        safe((), || drop(Box::from_raw(engine)));
    }
}

/// # Safety
/// See `xqt_rust.h`.
#[no_mangle]
pub unsafe extern "C" fn xqt_typst_cancel(engine: *const Engine) {
    if let Some(engine) = engine.as_ref() {
        safe((), || engine.cancel());
    }
}

/// # Safety
/// See `xqt_rust.h`.
#[no_mangle]
pub unsafe extern "C" fn xqt_typst_compile(
    engine: *const Engine,
    source: *const c_char,
    source_size: usize,
    path: *const c_char,
    path_size: usize,
    overlays: *const COverlay,
    overlay_count: usize,
    utc_offset_minutes: i32,
    limit_ms: u32,
) -> *mut CResult {
    let Some(engine) = engine.as_ref() else {
        return ptr::null_mut();
    };
    safe(ptr::null_mut(), || {
        let request = Request {
            text: text(source, source_size).into_owned(),
            path: PathBuf::from(text(path, path_size).as_ref()),
            utc_offset_minutes,
            limit: (limit_ms > 0).then(|| Duration::from_millis(limit_ms.into())),
            overlays: if overlays.is_null() || overlay_count == 0 {
                Vec::new()
            } else {
                std::slice::from_raw_parts(overlays, overlay_count)
                    .iter()
                    .map(|o| {
                        (
                            PathBuf::from(text(o.path, o.path_size).as_ref()),
                            text(o.text, o.text_size).into_owned(),
                        )
                    })
                    .collect()
            },
        };
        Box::into_raw(hold(engine.compile(request), engine.control())).cast()
    })
}

/// # Safety
/// See `xqt_rust.h`.
#[no_mangle]
pub unsafe extern "C" fn xqt_typst_result_free(result: *mut CResult) {
    if !result.is_null() {
        safe((), || {
            let held = Box::from_raw(result.cast::<Held>());
            guard::give_back(held.control, held);
        });
    }
}

/// # Safety
/// See `xqt_rust.h`.
#[no_mangle]
pub unsafe extern "C" fn xqt_typst_take_document(result: *mut CResult) -> *mut Document {
    if result.is_null() {
        return ptr::null_mut();
    }
    (*result.cast::<Held>())
        .document
        .take()
        .map_or(ptr::null_mut(), |d| Arc::into_raw(d).cast_mut())
}

/// # Safety
/// See `xqt_rust.h`.
#[no_mangle]
pub unsafe extern "C" fn xqt_typst_document_free(document: *mut Document) {
    if !document.is_null() {
        safe((), || {
            let document = Arc::from_raw(document.cast_const());
            guard::give_back(document.control(), document);
        });
    }
}

/// # Safety
/// See `xqt_rust.h`.
#[no_mangle]
pub unsafe extern "C" fn xqt_typst_place_at(
    document: *const Document,
    page: u32,
    x: f64,
    y: f64,
    out: *mut CPlace,
) -> i32 {
    let (Some(document), false) = (document.as_ref(), out.is_null()) else {
        return 0;
    };
    safe(0, || {
        let Some(place) = document.place_at(page as usize, x, y) else {
            return 0;
        };
        let file = place
            .file
            .map_or(ptr::null(), |f| c_string(&f).into_raw().cast_const());
        out.write(CPlace {
            file,
            offset: place.offset as u64,
        });
        1
    })
}

/// # Safety
/// See `xqt_rust.h`.
#[no_mangle]
pub unsafe extern "C" fn xqt_typst_spot_of(
    document: *const Document,
    file: *const c_char,
    file_size: usize,
    offset: u64,
    out: *mut CSpot,
) -> i32 {
    let (Some(document), false) = (document.as_ref(), out.is_null()) else {
        return 0;
    };
    safe(0, || {
        let file = (!file.is_null()).then(|| text(file, file_size).into_owned());
        let Some(s) = document.spot_of(file.as_deref(), offset as usize) else {
            return 0;
        };
        out.write(CSpot {
            page: s.page as u32,
            exact: s.exact.into(),
            x: s.x,
            y: s.y,
            width: s.width,
            height: s.height,
            caret: s.caret,
        });
        1
    })
}

/// # Safety
/// See `xqt_rust.h`.
#[no_mangle]
pub unsafe extern "C" fn xqt_typst_document_pdf(
    document: *const Document,
    tagged: i32,
    size: *mut usize,
    error: *mut *mut c_char,
) -> *mut u8 {
    let (Some(document), false) = (document.as_ref(), size.is_null()) else {
        return ptr::null_mut();
    };
    safe(ptr::null_mut(), || match document.pdf(tagged != 0) {
        Ok(pdf) => {
            size.write(pdf.len());
            Box::into_raw(pdf.into_boxed_slice()).cast()
        }
        Err(message) => {
            if !error.is_null() {
                error.write(c_string(&message).into_raw());
            }
            ptr::null_mut()
        }
    })
}

/// # Safety
/// See `xqt_rust.h`.
#[no_mangle]
pub unsafe extern "C" fn xqt_typst_install_package(
    spec: *const c_char,
    spec_size: usize,
    archive: *const u8,
    archive_size: usize,
    from_repository: i32,
    error: *mut *mut c_char,
) -> i32 {
    let fail = |message: &str| {
        if !error.is_null() {
            error.write(c_string(message).into_raw());
        }
        0
    };
    if archive.is_null() && archive_size > 0 {
        return fail("no archive");
    }
    let bytes: &[u8] = if archive_size == 0 {
        &[]
    } else {
        std::slice::from_raw_parts(archive, archive_size)
    };
    let spec = text(spec, spec_size).into_owned();
    match catch_unwind(AssertUnwindSafe(|| {
        let kind = if from_repository != 0 { ArchiveKind::Repository } else { ArchiveKind::Universe };
        engine::install_package(&PackageDirs::system(), &spec, bytes, kind)
    })) {
        Ok(Ok(())) => 1,
        Ok(Err(message)) => fail(&message),
        Err(_) => fail("the package could not be unpacked"),
    }
}

/// # Safety
/// See `xqt_rust.h`.
#[no_mangle]
pub unsafe extern "C" fn xqt_typst_package_cache(out: *mut *mut c_char) -> i32 {
    if out.is_null() {
        return 0;
    }
    safe(0, || match PackageDirs::system().cache.as_ref().and_then(|p| p.to_str()) {
        Some(path) => {
            out.write(c_string(path).into_raw());
            1
        }
        None => 0,
    })
}

/// # Safety
/// See `xqt_rust.h`.
#[no_mangle]
pub unsafe extern "C" fn xqt_rust_bytes_free(data: *mut u8, size: usize) {
    if !data.is_null() {
        drop(Box::from_raw(ptr::slice_from_raw_parts_mut(data, size)));
    }
}

/// # Safety
/// See `xqt_rust.h`.
#[no_mangle]
pub unsafe extern "C" fn xqt_rust_string_free(string: *mut c_char) {
    if !string.is_null() {
        drop(CString::from_raw(string));
    }
}

// --- writing help (src/ide.rs) ---------------------------------------------------------------------------------------

/// The document behind a handle, for a thread of its own (the handle stays the caller's)
unsafe fn shared(document: *const Document) -> Arc<Document> {
    Arc::increment_strong_count(document);
    Arc::from_raw(document)
}

/// (a field of the answers: without the characters that part them)
fn field(text: &str) -> String {
    text.replace(['\u{1e}', '\u{1f}', '\0'], " ")
}

/// # Safety
/// See `xqt_rust.h`.
#[no_mangle]
pub unsafe extern "C" fn xqt_typst_suggest(
    document: *const Document,
    file: *const c_char,
    file_size: usize,
    source: *const c_char,
    source_size: usize,
    cursor: u64,
    asked: i32,
    limit_ms: u32,
    from: *mut u64,
) -> *mut c_char {
    if document.is_null() || from.is_null() {
        return ptr::null_mut();
    }
    safe(ptr::null_mut(), || {
        let file = (!file.is_null()).then(|| text(file, file_size).into_owned());
        let source = text(source, source_size).into_owned();
        let document = shared(document);
        let found = document.ask(Duration::from_millis(limit_ms.into()), move |d| {
            d.suggest(file.as_deref(), &source, cursor as usize, asked != 0)
        });
        let Some(found) = found.filter(|f| !f.items.is_empty()) else {
            return ptr::null_mut();
        };
        from.write(found.from as u64);
        let lines: Vec<String> = found
            .items
            .iter()
            .map(|s| {
                format!(
                    "{}\u{1f}{}\u{1f}{}\u{1f}{}",
                    s.kind as u8,
                    field(&s.label),
                    field(&s.apply),
                    field(&s.detail)
                )
            })
            .collect();
        c_string(&lines.join("\u{1e}")).into_raw()
    })
}

/// # Safety
/// See `xqt_rust.h`.
#[no_mangle]
pub unsafe extern "C" fn xqt_typst_describe(
    document: *const Document,
    file: *const c_char,
    file_size: usize,
    source: *const c_char,
    source_size: usize,
    cursor: u64,
    limit_ms: u32,
    code: *mut i32,
) -> *mut c_char {
    if document.is_null() || code.is_null() {
        return ptr::null_mut();
    }
    safe(ptr::null_mut(), || {
        let file = (!file.is_null()).then(|| text(file, file_size).into_owned());
        let source = text(source, source_size).into_owned();
        let document = shared(document);
        let found = document.ask(Duration::from_millis(limit_ms.into()), move |d| {
            d.describe(file.as_deref(), &source, cursor as usize)
        });
        let Some(Some((said, is_code))) = found else {
            return ptr::null_mut();
        };
        code.write(is_code.into());
        c_string(&said).into_raw()
    })
}

/// # Safety
/// See `xqt_rust.h`.
#[no_mangle]
pub unsafe extern "C" fn xqt_typst_landmarks(document: *const Document, limit_ms: u32) -> *mut c_char {
    if document.is_null() {
        return ptr::null_mut();
    }
    safe(ptr::null_mut(), || {
        let document = shared(document);
        let Some(found) = document.ask(Duration::from_millis(limit_ms.into()), |d| d.landmarks()) else {
            return ptr::null_mut();
        };
        let lines: Vec<String> = found
            .iter()
            .map(|l| {
                format!(
                    "{}\u{1f}{}\u{1f}{}\u{1f}{}\u{1f}{}\u{1f}{}\u{1f}{}\u{1f}{}",
                    u8::from(l.figure),
                    field(&l.label),
                    field(&l.title),
                    l.page,
                    l.x,
                    l.y,
                    field(l.file.as_deref().unwrap_or("")),
                    l.start
                )
            })
            .collect();
        c_string(&lines.join("\u{1e}")).into_raw()
    })
}

/// # Safety
/// See `xqt_rust.h`.
#[no_mangle]
pub unsafe extern "C" fn xqt_typst_definition(
    document: *const Document,
    file: *const c_char,
    file_size: usize,
    source: *const c_char,
    source_size: usize,
    cursor: u64,
    limit_ms: u32,
    out_file: *mut *mut c_char,
    start: *mut u64,
    end: *mut u64,
) -> i32 {
    if document.is_null() || out_file.is_null() || start.is_null() || end.is_null() {
        return 0;
    }
    safe(0, || {
        let file = (!file.is_null()).then(|| text(file, file_size).into_owned());
        let source = text(source, source_size).into_owned();
        let document = shared(document);
        let found = document.ask(Duration::from_millis(limit_ms.into()), move |d| {
            d.definition(file.as_deref(), &source, cursor as usize)
        });
        let Some(Some(at)) = found else { return 0 };
        out_file.write(at.file.map_or(ptr::null_mut(), |f| c_string(&f).into_raw()));
        start.write(at.start as u64);
        end.write(at.end as u64);
        1
    })
}
