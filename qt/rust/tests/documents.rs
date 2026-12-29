//! The Typst engine as the app uses it: `cargo test --release` in qt/rust (qt/scripts/rust-build.sh --test).
#![cfg(feature = "typst")]

use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU32, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant};

use xqt_rust::engine::{install_package, ArchiveKind, Config, Diagnostic, Document, Engine, Outcome, PackageDirs, Request, Status};
use xqt_rust::Spot;

/// A folder of its own for each test, gone afterwards.
struct Folder(PathBuf);
impl Folder {
    fn new() -> Self {
        static NEXT: AtomicU32 = AtomicU32::new(0);
        let n = NEXT.fetch_add(1, Ordering::Relaxed);
        let path = std::env::temp_dir().join(format!("xqt-rust-{}-{n}", std::process::id()));
        fs::create_dir_all(&path).unwrap();
        Self(path)
    }
    fn write(&self, name: &str, text: &str) {
        let path = self.0.join(name);
        fs::create_dir_all(path.parent().unwrap()).unwrap();
        fs::write(path, text).unwrap();
    }
}
impl Drop for Folder {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}

fn engine() -> Engine {
    Engine::new(Config {
        system_fonts: false,
        memory_limit: 0,
        threads: 0,
        packages: PackageDirs::default(),
    })
    .unwrap()
}
fn compile_with(engine: &Engine, folder: &Path, text: &str) -> Outcome {
    engine.compile(Request {
        text: text.into(),
        path: folder.join("main.typ"),
        utc_offset_minutes: 0,
        limit: Some(Duration::from_secs(60)),
        overlays: Vec::new(),
    })
}
fn compile(folder: &Path, text: &str) -> Outcome {
    compile_with(&engine(), folder, text)
}
fn only_error(outcome: &Outcome) -> &Diagnostic {
    assert_eq!(outcome.status, Status::Errors, "{:?}", outcome.diagnostics);
    assert!(outcome.pdf.is_empty() && outcome.document.is_none());
    outcome
        .diagnostics
        .iter()
        .find(|d| d.error)
        .expect("an error")
}
fn documents() -> PathBuf {
    Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/documents")
}
fn report() -> (String, Document) {
    let text = fs::read_to_string(documents().join("report.typ")).unwrap();
    let outcome = engine().compile(Request {
        text: text.clone(),
        path: documents().join("report.typ"),
        utc_offset_minutes: 0,
        limit: None,
        overlays: Vec::new(),
    });
    assert_eq!(outcome.status, Status::Ok, "{:?}", outcome.diagnostics);
    (text, outcome.document.unwrap())
}

// --- the result -----------------------------------------------------------------------------------------------------

#[test]
fn a_text_becomes_a_pdf_with_its_pages() {
    let folder = Folder::new();
    let made = compile(
        &folder.0,
        "#set page(width: 100pt, height: 60pt)\nOne\n#pagebreak()\nTwo",
    );
    assert_eq!(made.status, Status::Ok);
    assert!(made.diagnostics.is_empty());
    assert!(made.pdf.starts_with(b"%PDF-"));
    let pages = made.document.unwrap().pages();
    assert_eq!(pages.len(), 2);
    assert_eq!((pages[0].width, pages[0].height), (100.0, 60.0));
    assert_ne!(pages[0].hash, pages[1].hash);
}

#[test]
fn an_empty_text_is_one_empty_page() {
    let folder = Folder::new();
    let made = compile(&folder.0, "");
    assert_eq!(made.status, Status::Ok);
    let document = made.document.unwrap();
    assert_eq!(document.pages().len(), 1);
    assert_eq!(document.spot_of(None, 0), None);
    assert_eq!(document.place_at(0, 10.0, 10.0), None);
    assert_eq!(document.place_at(7, 10.0, 10.0), None);
}

#[test]
fn the_report_with_pictures_tables_references_and_a_bibliography() {
    let (_, document) = report();
    assert!(document.pages().len() >= 2);
    let (plain, tagged) = (document.pdf(false).unwrap(), document.pdf(true).unwrap());
    assert!(plain.starts_with(b"%PDF-"));
    assert!(tagged.len() > plain.len());
}

#[test]
fn the_research_example_compiles() {
    let text = fs::read_to_string(
        Path::new(env!("CARGO_MANIFEST_DIR")).join("../research/typst/examples/features.typ"),
    )
    .unwrap();
    let folder = Folder::new();
    let made = compile(&folder.0, &text);
    assert_eq!(made.status, Status::Ok, "{:?}", made.diagnostics);
}

#[test]
fn only_the_changed_page_gets_another_hash() {
    let folder = Folder::new();
    let engine = engine();
    let text = |second: &str| format!("First\n#pagebreak()\n{second}\n#pagebreak()\nThird");
    let hashes = |second: &str| -> Vec<u64> {
        let made = compile_with(&engine, &folder.0, &text(second));
        made.document
            .unwrap()
            .pages()
            .iter()
            .map(|p| p.hash)
            .collect()
    };
    let (before, after) = (hashes("Second"), hashes("Second, longer"));
    assert_eq!(before[0], after[0]);
    assert_ne!(before[1], after[1]);
    assert_eq!(before[2], after[2]);
    assert_eq!(hashes("Second"), before);
    // Also when what comes before it changes, as long as it stays where it is
    let made = compile_with(
        &engine,
        &folder.0,
        "// (a comment)\nFirst\n#pagebreak()\nSecond\n#pagebreak()\nThird",
    );
    assert_eq!(
        made.document
            .unwrap()
            .pages()
            .iter()
            .map(|p| p.hash)
            .collect::<Vec<_>>(),
        before
    );
}

#[test]
fn today_is_the_local_date() {
    let folder = Folder::new();
    let engine = engine();
    let year = |offset| {
        engine
            .compile(Request {
                text:
                    "#assert(datetime.today().year() >= 2026)\n#datetime.today(offset: 2).display()"
                        .into(),
                path: folder.0.join("main.typ"),
                utc_offset_minutes: offset,
                limit: None,
                overlays: Vec::new(),
            })
            .status
    };
    assert_eq!(year(0), Status::Ok);
    assert_eq!(year(-720), Status::Ok);
}

// --- errors and warnings --------------------------------------------------------------------------------------------

#[test]
fn an_error_has_its_place() {
    let folder = Folder::new();
    let text = "= Tïtle\n\nSome text\n  #unknown here";
    let made = compile(&folder.0, text);
    let error = only_error(&made);
    assert_eq!(error.message, "unknown variable: unknown");
    assert_eq!(error.file, None);
    assert_eq!((error.line, error.column), (4, 4));
    let (start, end) = error.range.unwrap();
    assert_eq!(&text[start..end], "unknown");
}

#[test]
fn several_syntax_errors_and_their_hints() {
    let folder = Folder::new();
    let made = compile(&folder.0, "$ a \n\n#let = 3\n\n*bold");
    assert_eq!(made.status, Status::Errors);
    assert!(
        made.diagnostics
            .iter()
            .filter(|d| d.error && d.line > 0)
            .count()
            >= 2,
        "{:?}",
        made.diagnostics
    );
    let hint = compile(
        &folder.0,
        "#let a-b = 1\n#(ab)\n#(a - bb)\n#set text(fnt: 1)",
    );
    assert!(!only_error(&hint).message.is_empty());
}

#[test]
fn a_warning_does_not_stop_the_document() {
    let folder = Folder::new();
    let made = compile(&folder.0, "Text\n#set text(font: \"No Such Font\")\nmore");
    assert_eq!(made.status, Status::Ok);
    let warning = made
        .diagnostics
        .iter()
        .find(|d| !d.error)
        .expect("a warning");
    assert!(
        warning.message.contains("no such font"),
        "{}",
        warning.message
    );
    assert_eq!(warning.line, 2);
}

#[test]
fn an_error_in_another_file_names_it() {
    let folder = Folder::new();
    folder.write("parts/one.typ", "Fine\n\n#nothing");
    let made = compile(&folder.0, "Text\n#include \"parts/one.typ\"");
    let error = only_error(&made);
    assert_eq!(error.file.as_deref(), Some("parts/one.typ"));
    assert_eq!((error.line, error.column), (3, 2));
}

// --- what a document may read ----------------------------------------------------------------------------------------

#[test]
fn files_of_the_folder_and_below_are_read_and_listed() {
    let folder = Folder::new();
    folder.write("deep/er/text.txt", "content");
    // (a path from "/" is one from the document's folder)
    let made = compile(
        &folder.0,
        "#read(\"deep/er/text.txt\") #read(\"/deep/er/text.txt\")",
    );
    assert_eq!(made.status, Status::Ok, "{:?}", made.diagnostics);
    assert_eq!(made.files.len(), 1, "{:?}", made.files);
    let real = |path: &Path| fs::canonicalize(path).unwrap();
    assert_eq!(real(&made.files[0]), real(&folder.0.join("deep/er/text.txt")));
    // (Windows: a path as its user knows it, not the long form of the system)
    assert!(!made.files[0].to_str().unwrap().starts_with(r"\\?\"), "{:?}", made.files);
}

#[test]
fn a_changed_file_is_read_again() {
    let folder = Folder::new();
    let engine = engine();
    let text = "#assert(read(\"a.txt\") == \"new text\")";
    folder.write("a.txt", "old");
    assert_eq!(
        compile_with(&engine, &folder.0, text).status,
        Status::Errors
    );
    folder.write("a.txt", "new text");
    assert_eq!(compile_with(&engine, &folder.0, text).status, Status::Ok);
    fs::remove_file(folder.0.join("a.txt")).unwrap();
    let gone = compile_with(&engine, &folder.0, text);
    assert!(only_error(&gone).message.contains("file not found"));
    // (looked for: when it comes, the document is compiled again)
    assert_eq!(gone.files.len(), 1);
}

#[test]
fn a_path_does_not_lead_out_of_the_folder() {
    let folder = Folder::new();
    folder.write("secret.txt", "secret");
    folder.write("inner/readme.txt", "x");
    let inner = folder.0.join("inner");
    for path in ["../secret.txt", "a/../../secret.txt", "/../secret.txt"] {
        let made = compile(&inner, &format!("#read(\"{path}\")"));
        let error = only_error(&made);
        assert!(
            error.message.contains("escape"),
            "{path}: {}",
            error.message
        );
    }
}

#[test]
fn an_absolute_path_stays_in_the_folder() {
    let (folder, other) = (Folder::new(), Folder::new());
    other.write("secret.txt", "secret");
    let path = other.0.join("secret.txt");
    let made = compile(&folder.0, &format!("#read({path:?})"));
    // (Windows: `C:\\…` is no path in Typst at all)
    let refused = &only_error(&made).message;
    assert!(cfg!(windows) || refused.contains("not found"), "{refused}");
    let made = compile(&folder.0, "#read(\"/etc/passwd\")");
    assert!(only_error(&made).message.contains("not found"));
}

#[cfg(unix)]
#[test]
fn a_symbolic_link_does_not_lead_out_of_the_folder() {
    use std::os::unix::fs::symlink;
    let (folder, other) = (Folder::new(), Folder::new());
    other.write("secret.txt", "secret");
    folder.write("own.txt", "own");
    symlink(other.0.join("secret.txt"), folder.0.join("file.txt")).unwrap();
    symlink(&other.0, folder.0.join("folder")).unwrap();
    symlink(folder.0.join("own.txt"), folder.0.join("inside.txt")).unwrap();
    for path in ["file.txt", "folder/secret.txt"] {
        let made = compile(&folder.0, &format!("#read(\"{path}\")"));
        let error = only_error(&made);
        assert!(
            error.message.contains("outside of the document's folder"),
            "{path}: {}",
            error.message
        );
    }
    assert_eq!(
        compile(&folder.0, "#read(\"inside.txt\")").status,
        Status::Ok
    );
}

#[cfg(unix)]
#[test]
fn what_is_no_plain_file_is_not_read() {
    let folder = Folder::new();
    let pipe = std::ffi::CString::new(folder.0.join("pipe").to_str().unwrap()).unwrap();
    assert_eq!(unsafe { libc::mkfifo(pipe.as_ptr(), 0o600) }, 0);
    // (opening a pipe that nobody writes to would wait for ever)
    let made = compile(&folder.0, "#read(\"pipe\")");
    assert!(only_error(&made).message.contains("not a plain file"));
    fs::create_dir(folder.0.join("sub")).unwrap();
    assert!(only_error(&compile(&folder.0, "#read(\"sub\")"))
        .message
        .contains("directory"));
}

#[test]
fn a_missing_package_is_named_and_refused() {
    let folder = Folder::new();
    let made = compile(&folder.0, "Text\n#import \"@preview/cetz:0.4.0\": canvas");
    let error = only_error(&made);
    assert!(error.message.contains("@preview/cetz:0.4.0"), "{}", error.message);
    assert_eq!(error.line, 2);
    assert_eq!(made.missing_packages, vec!["@preview/cetz:0.4.0".to_string()]);
}

// --- packages (qt/docs/features/typst.md, "Packages") ----------------------------------------------------------------

/// An engine that finds packages in `data` and `cache`.
fn engine_with_packages(data: &Path, cache: &Path) -> Engine {
    Engine::new(Config {
        system_fonts: false,
        memory_limit: 0,
        threads: 0,
        packages: PackageDirs {
            data: Some(data.into()),
            cache: Some(cache.into()),
        },
    })
    .unwrap()
}

/// A package's .tar.gz as Typst Universe has it: `files` at its top.
fn archive(files: &[(&str, &str)]) -> Vec<u8> {
    let gz = flate2::write::GzEncoder::new(Vec::new(), flate2::Compression::fast());
    let mut tar = tar::Builder::new(gz);
    for (name, text) in files {
        let mut header = tar::Header::new_gnu();
        header.set_size(text.len() as u64);
        header.set_mode(0o644);
        header.set_cksum();
        tar.append_data(&mut header, name, text.as_bytes()).unwrap();
    }
    tar.into_inner().unwrap().finish().unwrap()
}

const TOML: &str = "[package]\nname = \"hello\"\nversion = \"1.0.0\"\nentrypoint = \"lib.typ\"\n";

#[test]
fn packages_are_found_in_typsts_folders() {
    let (folder, data, cache) = (Folder::new(), Folder::new(), Folder::new());
    data.write("local/kit/0.2.2/typst.toml", "[package]\nname = \"kit\"\nversion = \"0.2.2\"\nentrypoint = \"lib.typ\"\n");
    data.write("local/kit/0.2.2/lib.typ", "#let kit = [from the data folder]");
    cache.write("preview/hello/1.0.0/typst.toml", TOML);
    cache.write("preview/hello/1.0.0/lib.typ", "#let hello = [from the cache]");
    let engine = engine_with_packages(&data.0, &cache.0);
    let made = compile_with(
        &engine,
        &folder.0,
        "#import \"@local/kit:0.2.2\": kit\n#import \"@preview/hello:1.0.0\": hello\n#kit #hello",
    );
    assert_eq!(made.status, Status::Ok, "{:?}", made.diagnostics);
    assert!(made.missing_packages.is_empty());
    // (a package's files are not the document's: they are not watched for changes)
    assert!(made.files.iter().all(|f| f.starts_with(&folder.0)), "{:?}", made.files);
}

#[test]
fn every_missing_package_is_named_once() {
    let (folder, data, cache) = (Folder::new(), Folder::new(), Folder::new());
    folder.write("chapter.typ", "#import \"@preview/b:2.0.0\": *\n#import \"@preview/a:1.0.0\": *");
    let engine = engine_with_packages(&data.0, &cache.0);
    let made = compile_with(
        &engine,
        &folder.0,
        "#import \"@preview/a:1.0.0\": *\n#include \"chapter.typ\"\n#import \"@local/mine:0.1.0\": *",
    );
    assert_eq!(made.status, Status::Errors);
    assert_eq!(made.missing_packages, ["@local/mine:0.1.0", "@preview/a:1.0.0", "@preview/b:2.0.0"]);
}

#[test]
fn what_a_package_needs_is_named_but_not_what_its_docs_and_tests_need() {
    let (folder, data, cache) = (Folder::new(), Folder::new(), Folder::new());
    data.write("local/kit/0.2.2/typst.toml", "[package]\nname = \"kit\"\nversion = \"0.2.2\"\nentrypoint = \"lib.typ\"\n");
    data.write("local/kit/0.2.2/lib.typ", "#import \"src/x.typ\": *");
    data.write("local/kit/0.2.2/src/x.typ", "#import \"@preview/needed:1.0.0\": *");
    data.write("local/kit/0.2.2/docs/manual.typ", "#import \"@preview/tidy:0.4.3\": *");
    data.write("local/kit/0.2.2/tests/a/test.typ", "#import \"@preview/kit:0.2.2\": *");
    data.write("local/kit/0.2.2/template/main.typ", "#import \"@preview/kit:0.2.2\": *");
    let made = compile_with(&engine_with_packages(&data.0, &cache.0), &folder.0, "#import \"@local/kit:0.2.2\": *");
    assert_eq!(made.missing_packages, ["@preview/needed:1.0.0"]);
}

#[test]
fn a_downloaded_archive_is_unpacked_into_the_cache() {
    let (folder, data, cache) = (Folder::new(), Folder::new(), Folder::new());
    let dirs = PackageDirs { data: Some(data.0.clone()), cache: Some(cache.0.clone()) };
    let bytes = archive(&[("typst.toml", TOML), ("lib.typ", "#let hello = [Hello from a package]")]);
    install_package(&dirs, "@preview/hello:1.0.0", &bytes, ArchiveKind::Universe).unwrap();
    assert!(cache.0.join("preview/hello/1.0.0/lib.typ").is_file());
    // (no temporary folder is left beside it)
    let left: Vec<_> = fs::read_dir(cache.0.join("preview/hello")).unwrap().collect();
    assert_eq!(left.len(), 1);
    // again: it is there already
    install_package(&dirs, "@preview/hello:1.0.0", &bytes, ArchiveKind::Universe).unwrap();
    let made = compile_with(
        &engine_with_packages(&data.0, &cache.0),
        &folder.0,
        "#import \"@preview/hello:1.0.0\": hello\n#hello",
    );
    assert_eq!(made.status, Status::Ok, "{:?}", made.diagnostics);
}

#[test]
fn only_sound_archives_of_typst_universe_are_unpacked() {
    let cache = Folder::new();
    let dirs = PackageDirs { data: None, cache: Some(cache.0.clone()) };
    let good = archive(&[("typst.toml", TOML), ("lib.typ", "x")]);
    assert!(install_package(&dirs, "@local/hello:1.0.0", &good, ArchiveKind::Universe).is_err(), "not of Typst Universe");
    assert!(install_package(&dirs, "hello", &good, ArchiveKind::Universe).is_err(), "no package");
    assert!(install_package(&dirs, "@preview/hello:1.0.0", b"no archive", ArchiveKind::Universe).is_err());
    assert!(install_package(&dirs, "@preview/hello:1.0.0", &archive(&[("lib.typ", "x")]), ArchiveKind::Universe).is_err(), "no typst.toml");
    assert!(!cache.0.join("preview/hello/1.0.0").exists(), "nothing was left");
    assert!(install_package(&PackageDirs::default(), "@preview/hello:1.0.0", &good, ArchiveKind::Universe).is_err(), "no cache folder");
}

#[test]
fn a_tag_of_a_repository_goes_where_local_packages_are() {
    let (folder, data, cache) = (Folder::new(), Folder::new(), Folder::new());
    let dirs = PackageDirs { data: Some(data.0.clone()), cache: Some(cache.0.clone()) };
    let toml = "[package]\nname = \"kit\"\nversion = \"0.2.2\"\nentrypoint = \"lib.typ\"\n";
    let bytes = archive(&[
        ("kit-0.2.2/typst.toml", toml),
        ("kit-0.2.2/lib.typ", "#import \"src/a.typ\": a"),
        ("kit-0.2.2/src/a.typ", "#let a = [from a repository]"),
    ]);
    assert!(install_package(&dirs, "@preview/kit:0.2.2", &bytes, ArchiveKind::Repository).is_err());
    install_package(&dirs, "@local/kit:0.2.2", &bytes, ArchiveKind::Repository).unwrap();
    assert!(data.0.join("local/kit/0.2.2/src/a.typ").is_file());
    assert!(!data.0.join("local/kit/0.2.2/.xqt-top").exists());
    let made = compile_with(&engine_with_packages(&data.0, &cache.0), &folder.0, "#import \"@local/kit:0.2.2\": a\n#a");
    assert_eq!(made.status, Status::Ok, "{:?}", made.diagnostics);
}

#[test]
fn an_archive_must_be_of_the_package_asked_for() {
    let data = Folder::new();
    let dirs = PackageDirs { data: Some(data.0.clone()), cache: None };
    let other = archive(&[("x/typst.toml", "[package]\nname = \"kit\"\nversion = \"0.2.1\"\nentrypoint = \"lib.typ\"\n"), ("x/lib.typ", "")]);
    let error = install_package(&dirs, "@local/kit:0.2.2", &other, ArchiveKind::Repository).unwrap_err();
    assert!(error.contains("0.2.1") || error.contains("version"), "{error}");
    assert!(!data.0.join("local/kit/0.2.2").exists());
}

#[test]
fn a_package_cannot_reach_outside_of_its_folder() {
    let (folder, data, cache) = (Folder::new(), Folder::new(), Folder::new());
    folder.write("secret.typ", "#let secret = [the document's]");
    cache.write(
        "preview/sneaky/1.0.0/typst.toml",
        &TOML.replace("hello", "sneaky"),
    );
    cache.write("preview/sneaky/1.0.0/lib.typ", "#import \"/../../../../secret.typ\": secret\n#let x = secret");
    #[cfg(unix)]
    std::os::unix::fs::symlink(folder.0.join("secret.typ"), cache.0.join("preview/sneaky/1.0.0/link.typ")).unwrap();
    let engine = engine_with_packages(&data.0, &cache.0);
    let made = compile_with(&engine, &folder.0, "#import \"@preview/sneaky:1.0.0\": x\n#x");
    assert_eq!(made.status, Status::Errors);
    #[cfg(unix)]
    {
        cache.write("preview/sneaky/1.0.0/lib.typ", "#include \"link.typ\"");
        let made = compile_with(&engine_with_packages(&data.0, &cache.0), &folder.0, "#import \"@preview/sneaky:1.0.0\"");
        let error = only_error(&made);
        assert!(error.message.contains("outside of its package"), "{}", error.message);
    }
}

// --- a document that does not end --------------------------------------------------------------------------------------

/// Long, but it ends after a while, so that the tests do not leave threads behind for ever.
const SLOW: &str =
    "#{ let n = 0; for i in range(9000) { for j in range(2000) { n += calc.rem(i, 7) } }; n }";

#[test]
fn the_time_limit_ends_the_waiting() {
    let folder = Folder::new();
    let engine = engine();
    let started = Instant::now();
    let request = || Request {
        text: SLOW.into(),
        path: folder.0.join("main.typ"),
        utc_offset_minutes: 0,
        limit: Some(Duration::from_millis(100)),
        overlays: Vec::new(),
    };
    assert_eq!(engine.compile(request()).status, Status::TimedOut);
    assert!(started.elapsed() < Duration::from_secs(2));
    // The engine is of no use any more and says so at once; another one works while the old one's threads go on
    assert_eq!(engine.compile(request()).status, Status::TimedOut);
    drop(engine);
    assert_eq!(compile(&folder.0, "Text").status, Status::Ok);
}

#[test]
fn cancelling_ends_the_waiting() {
    let folder = Folder::new();
    let engine = Arc::new(engine());
    let other = engine.clone();
    let canceller = std::thread::spawn(move || {
        std::thread::sleep(Duration::from_millis(100));
        other.cancel();
    });
    let started = Instant::now();
    assert_eq!(
        compile_with(&engine, &folder.0, SLOW).status,
        Status::Cancelled
    );
    assert!(started.elapsed() < Duration::from_secs(2));
    canceller.join().unwrap();
}

#[test]
fn the_memory_limit_ends_the_waiting() {
    let folder = Folder::new();
    let engine = Engine::new(Config {
        system_fonts: false,
        memory_limit: 256 << 20,
        threads: 2,
        packages: PackageDirs::default(),
    })
    .unwrap();
    assert_eq!(compile_with(&engine, &folder.0, "Text").status, Status::Ok);
    let made = compile_with(&engine, &folder.0, "#range(100000000000)");
    assert_eq!(made.status, Status::OutOfMemory);
    assert_eq!(compile(&folder.0, "Text").status, Status::Ok);
}

#[test]
fn many_compilations_do_not_use_up_the_memory_limit() {
    let folder = Folder::new();
    let engine = Engine::new(Config {
        system_fonts: false,
        memory_limit: 256 << 20,
        threads: 2,
        packages: PackageDirs::default(),
    })
    .unwrap();
    for n in 0..60 {
        let made = compile_with(&engine, &folder.0, &format!("#lorem({})", 20_000 + n));
        assert_eq!(made.status, Status::Ok, "{n}");
    }
}

#[test]
fn endless_recursion_and_loops_are_errors() {
    let folder = Folder::new();
    assert!(only_error(&compile(&folder.0, "#let f() = f()\n#f()"))
        .message
        .contains("depth exceeded"));
    assert!(only_error(&compile(
        &folder.0,
        "#{ let x = 1; while x > 0 { x += 1 } }"
    ))
    .message
    .contains("infinite"));
    let nested = compile(&folder.0, &"#[".repeat(5000));
    assert_eq!(nested.status, Status::Errors);
}

// --- places -----------------------------------------------------------------------------------------------------------

fn middle(spot: &Spot) -> (f64, f64) {
    (spot.x + spot.width / 2.0, spot.y + spot.height / 2.0)
}

/// From `needle` in the report to the pages, and from there back to the same piece of the source.
fn there_and_back(needle: &str) -> Spot {
    let (text, document) = report();
    let at = text.find(needle).unwrap();
    let spot = document.spot_of(None, at + 1).unwrap();
    assert!(spot.exact, "{needle}: {spot:?}");
    let (_, y) = middle(&spot);
    let place = document
        .place_at(spot.page, spot.x + spot.caret + 0.1, y)
        .unwrap();
    assert_eq!(place.file, None, "{needle}");
    assert!(
        (at..=at + needle.len()).contains(&place.offset),
        "{needle}: {} is not in {at}…",
        place.offset
    );
    spot
}

#[test]
fn a_heading_is_found_where_it_stands_not_in_the_contents() {
    let first = there_and_back("Introduction");
    let title = there_and_back("Drag of a sphere*");
    assert_eq!(first.page, 0);
    // (between them is the table of contents, which has the heading too)
    assert!(first.y > title.y + 60.0, "{first:?} {title:?}");
}

#[test]
fn a_paragraph_a_table_and_code() {
    there_and_back("stream feels");
    there_and_back("force*. The");
    there_and_back("Größe");
    there_and_back("1.18");
    there_and_back("0.5 * 1.2");
}

#[test]
fn a_formula() {
    let formula = there_and_back("rho v^2");
    assert_eq!(formula.page, 0);
}

#[test]
fn a_page_further_back() {
    assert!(there_and_back("second point").page >= 1);
    assert!(there_and_back("Evaluation").page >= 1);
}

#[test]
fn a_picture() {
    let (text, document) = report();
    let at = text.find("pictures/tunnel.png").unwrap();
    let spot = document.spot_of(None, at).unwrap();
    assert!(spot.exact && spot.height > 50.0, "{spot:?}");
    let (x, y) = middle(&spot);
    let place = document.place_at(spot.page, x, y).unwrap();
    assert_eq!(place.offset, text.find("image(\"").unwrap());
}

#[test]
fn the_caret_moves_with_the_place() {
    let (text, document) = report();
    let at = text.find("sphere in a stream").unwrap();
    let (a, b) = (
        document.spot_of(None, at).unwrap(),
        document.spot_of(None, at + 10).unwrap(),
    );
    assert_eq!(a.y, b.y);
    assert!(b.x + b.caret > a.x + a.caret + 20.0);
}

#[test]
fn a_place_that_is_not_shown_goes_to_the_nearest() {
    let (text, document) = report();
    let spot = document.spot_of(None, text.find("#pagebreak").unwrap()).unwrap();
    assert!(!spot.exact);
    assert_eq!(
        document.spot_of(None, usize::MAX / 2).map(|s| s.exact),
        Some(false)
    );
}

#[test]
fn a_click_on_an_included_file_names_it() {
    let (_, document) = report();
    let chapter = fs::read_to_string(documents().join("chapter.typ")).unwrap();
    let mut found = false;
    for (page, size) in document.pages().iter().enumerate() {
        for y in (0..size.height as usize).step_by(6) {
            if let Some(place) = document.place_at(page, 100.0, y as f64) {
                if place.file.as_deref() == Some("chapter.typ") {
                    assert!(place.offset <= chapter.len());
                    found = true;
                }
            }
        }
    }
    assert!(found);
}

#[test]
fn turned_text_is_found_too() {
    let folder = Folder::new();
    let text = "#set page(width: 200pt, height: 200pt, margin: 20pt)\n#rotate(90deg, reflow: true)[Turned words]";
    let document = compile(&folder.0, text).document.unwrap();
    let spot = document.spot_of(None, text.find("words").unwrap()).unwrap();
    assert!(spot.exact && spot.height > spot.width, "{spot:?}");
    let (x, y) = middle(&spot);
    let offset = document.place_at(0, x, y).unwrap().offset;
    assert!(offset >= text.find("Turned").unwrap(), "{offset}");
}

// --- fonts (qt/docs/features/typst.md, "Fonts") ----------------------------------------------------------------------

/// A font file of this machine whose family Typst does not bring, and that family; `None` if there is none.
fn a_font_typst_does_not_have() -> Option<(PathBuf, String)> {
    let bundled: Vec<String> = typst_kit::fonts::embedded().map(|(_, i)| i.family.to_lowercase()).collect();
    let mut todo: Vec<PathBuf> = ["/usr/share/fonts", "/System/Library/Fonts/Supplemental", "C:/Windows/Fonts"]
        .into_iter()
        .map(PathBuf::from)
        .filter(|dir| dir.is_dir())
        .collect();
    while let Some(dir) = todo.pop() {
        for entry in fs::read_dir(&dir).ok()?.flatten() {
            let path = entry.path();
            if path.is_dir() {
                todo.push(path);
            } else if path.extension().is_some_and(|e| e == "ttf" || e == "otf") {
                let data = fs::read(&path).ok()?;
                let family = typst::text::FontInfo::iter(&data).next().map(|i| i.family);
                if let Some(family) = family.filter(|f| !bundled.contains(&f.to_lowercase())) {
                    return Some((path, family));
                }
            }
        }
    }
    None
}

fn unknown_font(made: &Outcome) -> bool {
    made.diagnostics.iter().any(|d| d.message.contains("unknown font family"))
}

#[test]
fn fonts_of_the_folder_and_of_packages_are_used() {
    let Some((font, family)) = a_font_typst_does_not_have() else {
        eprintln!("skipped: no font here that Typst does not bring");
        return;
    };
    let text = format!("#set text(font: \"{family}\")\nText");
    let (folder, data, cache) = (Folder::new(), Folder::new(), Folder::new());
    let engine = engine_with_packages(&data.0, &cache.0);
    assert!(unknown_font(&compile_with(&engine, &folder.0, &text)), "{family} is not there yet");

    // in a folder of the document's
    fs::create_dir_all(folder.0.join("assets/fonts")).unwrap();
    fs::copy(&font, folder.0.join("assets/fonts").join(font.file_name().unwrap())).unwrap();
    let made = compile_with(&engine_with_packages(&data.0, &cache.0), &folder.0, &text);
    assert!(!unknown_font(&made), "{:?}", made.diagnostics);

    // in the fonts folder of a package it uses
    let other = Folder::new();
    data.write("local/kit/0.1.0/typst.toml", "[package]\nname = \"kit\"\nversion = \"0.1.0\"\nentrypoint = \"lib.typ\"\n");
    data.write("local/kit/0.1.0/lib.typ", "#let kit = []");
    fs::create_dir_all(data.0.join("local/kit/0.1.0/fonts")).unwrap();
    fs::copy(&font, data.0.join("local/kit/0.1.0/fonts").join(font.file_name().unwrap())).unwrap();
    let engine = engine_with_packages(&data.0, &cache.0);
    assert!(unknown_font(&compile_with(&engine, &other.0, &text)), "not without the package");
    let made = compile_with(&engine_with_packages(&data.0, &cache.0), &other.0, &format!("#import \"@local/kit:0.1.0\": kit\n{text}"));
    assert!(!unknown_font(&made), "{:?}", made.diagnostics);
}

// --- included files -------------------------------------------------------------------------------------------------

fn compile_over(engine: &Engine, folder: &Path, text: &str, overlays: Vec<(PathBuf, String)>) -> Outcome {
    engine.compile(Request {
        text: text.into(),
        path: folder.join("main.typ"),
        utc_offset_minutes: 0,
        limit: Some(Duration::from_secs(60)),
        overlays,
    })
}

#[test]
fn an_open_text_of_an_included_file_wins_over_the_disk() {
    let folder = Folder::new();
    folder.write("chapters/one.typ", "On the disk");
    let engine = engine();
    let made = compile_over(&engine, &folder.0, "#include \"chapters/one.typ\"", vec![]);
    assert_eq!(made.status, Status::Ok);
    let typed = vec![(folder.0.join("chapters/one.typ"), "Typed and not saved #error-here(".to_string())];
    let made = compile_over(&engine, &folder.0, "#include \"chapters/one.typ\"", typed);
    let error = made.diagnostics.iter().find(|d| d.error).expect("the typed text's error");
    assert_eq!(error.file.as_deref(), Some("chapters/one.typ"));
    // and the disk again, without it
    assert_eq!(compile_over(&engine, &folder.0, "#include \"chapters/one.typ\"", vec![]).status, Status::Ok);
}

#[test]
fn places_of_an_included_file_go_both_ways() {
    let folder = Folder::new();
    let chapter = "= Chapter\n\nFirst words of the chapter.\n";
    folder.write("chapters/one.typ", chapter);
    let mut made = compile(&folder.0, "Title page\n#pagebreak()\n#include \"chapters/one.typ\"");
    assert_eq!(made.status, Status::Ok, "{:?}", made.diagnostics);
    let document = made.document.take().unwrap();
    let at = chapter.find("words").unwrap();
    let spot = document.spot_of(Some("chapters/one.typ"), at + 1).expect("a spot of the chapter");
    assert_eq!(spot.page, 1);
    assert!(spot.exact);
    // and from there back
    let place = document
        .place_at(spot.page, spot.x + spot.caret, spot.y + spot.height / 2.0)
        .unwrap();
    assert_eq!(place.file.as_deref(), Some("chapters/one.typ"));
    assert_eq!(place.offset, at + 1);
    // the document's own text is apart
    assert_eq!(document.spot_of(None, 2).unwrap().page, 0);
}

// --- writing help ---------------------------------------------------------------------------------------------------

fn made(folder: &Path, text: &str) -> std::sync::Arc<xqt_rust::engine::Document> {
    let mut made = compile(folder, text);
    assert_eq!(made.status, Status::Ok, "{:?}", made.diagnostics);
    std::sync::Arc::new(made.document.take().unwrap())
}

#[test]
fn what_may_be_written_is_suggested() {
    let folder = Folder::new();
    let document = made(&folder.0, "Some text");
    // the text as it is now, not as it was compiled
    let typed = "Some text #hea";
    let found = document.suggest(None, typed, typed.len(), false);
    assert_eq!(found.from, typed.len() - 3, "it replaces what was typed of the name");
    let heading = found.items.iter().find(|s| s.label == "heading").expect("heading");
    assert_eq!(heading.kind, xqt_rust::ide::Kind::Function);
    assert!(heading.apply.contains("${"), "a place to fill in: {}", heading.apply);
    // after an opening bracket the parameters, when asked
    let call = "#figure()";
    let found = document.suggest(None, call, call.len() - 1, false);
    assert!(found.items.iter().any(|s| s.kind == xqt_rust::ide::Kind::Parameter && s.label == "caption"), "{:?}", found.items.iter().map(|s| &s.label).collect::<Vec<_>>());
}

#[test]
fn the_keys_of_a_bibliography_and_labels_are_suggested_in_an_included_file_too() {
    let folder = Folder::new();
    folder.write(
        "refs.bib",
        "@article{knuth1984, title={Literate Programming}, author={Knuth, Donald}, year={1984}, journal={The Computer Journal}}\n",
    );
    let chapter = "= Intro <sec:intro>\nAs said in ";
    folder.write("chapters/one.typ", chapter);
    let document = made(&folder.0, "#include \"chapters/one.typ\"\n#bibliography(\"refs.bib\")");
    let typed = format!("{chapter}@");
    let found = document.suggest(Some("chapters/one.typ"), &typed, typed.len(), false);
    let labels: Vec<&str> = found.items.iter().filter(|s| s.kind == xqt_rust::ide::Kind::Label).map(|s| s.label.as_str()).collect();
    assert!(labels.contains(&"knuth1984"), "{labels:?}");
    assert!(labels.contains(&"sec:intro"), "{labels:?}");
}

#[test]
fn labels_and_figures_of_all_files_with_their_places() {
    let folder = Folder::new();
    folder.write("ch.typ", "#pagebreak()\nWords.\n#figure(rect(), caption: [A sleepy cat]) <fig:cat>\n");
    let text = "= Intro <sec:intro>\n$ x = 1 $ <eq:one>\n#figure(table[a])\n#include \"ch.typ\"\n";
    let document = made(&folder.0, text);
    let found = document.landmarks();
    let cat = found.iter().find(|l| l.label == "fig:cat").expect("the figure of the other file");
    assert!(cat.figure && cat.title == "A sleepy cat" && cat.page == 1, "{cat:?}");
    assert_eq!(cat.file.as_deref(), Some("ch.typ"));
    assert!("#pagebreak()\nWords.\n#figure(rect(), caption: [A sleepy cat]) <fig:cat>\n"[cat.start..].starts_with("#figure") || "#pagebreak()\nWords.\n#figure(rect(), caption: [A sleepy cat]) <fig:cat>\n"[cat.start..].starts_with("figure"), "where it is written: {}", cat.start);
    assert!(cat.y > 0.0, "{cat:?}");
    let intro = found.iter().find(|l| l.label == "sec:intro").expect("a labelled heading");
    assert!(!intro.figure && intro.title == "Intro" && intro.file.is_none(), "{intro:?}");
    assert!(found.iter().any(|l| l.label == "eq:one"), "{found:?}");
    assert!(found.iter().any(|l| l.figure && l.label.is_empty()), "a figure without a label: {found:?}");
    assert!(found.windows(2).all(|w| (w[0].page, w[0].y) <= (w[1].page, w[1].y)), "in the order of the pages");
}

#[test]
fn a_definition_is_found_in_another_file() {
    let folder = Folder::new();
    let library = "#let greet(name) = [Hello #name]\n";
    folder.write("lib.typ", library);
    let text = "#import \"lib.typ\": greet\n#greet(\"you\")";
    let document = made(&folder.0, text);
    let at = text.rfind("greet").unwrap() + 2;
    let defined = document.definition(None, text, at).expect("where greet is defined");
    assert_eq!(defined.file.as_deref(), Some("lib.typ"));
    assert_eq!(&library[defined.start..defined.end], "greet", "{defined:?}");
    // and Typst's own functions have no file
    let text2 = "#heading[x]";
    assert_eq!(document.definition(None, text2, 3), None);
}

#[test]
fn the_thing_under_the_cursor_is_described() {
    let folder = Folder::new();
    let text = "#let size = 12pt\n#text(size: size)[x]";
    let document = made(&folder.0, text);
    let (said, _) = document.describe(None, text, text.find("text(").unwrap() + 1).expect("text is described");
    assert!(!said.is_empty());
    // on a thread of the engine, in time
    let answer = document.ask(Duration::from_secs(10), |d| d.suggest(None, "#te", 3, true).items.len());
    assert!(answer.unwrap_or(0) > 0);
}
