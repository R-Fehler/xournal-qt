//! The Typst engine as the app uses it: `cargo test --release` in qt/rust (qt/scripts/rust-build.sh --test).
#![cfg(feature = "typst")]

use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU32, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant};

use xqt_rust::engine::{Config, Diagnostic, Document, Engine, Outcome, Request, Status};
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
    })
    .unwrap()
}
fn compile_with(engine: &Engine, folder: &Path, text: &str) -> Outcome {
    engine.compile(Request {
        text: text.into(),
        path: folder.join("main.typ"),
        utc_offset_minutes: 0,
        limit: Some(Duration::from_secs(60)),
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
    assert_eq!(document.spot_of(0), None);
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
    let root = fs::canonicalize(&folder.0).unwrap();
    assert_eq!(made.files, vec![root.join("deep/er/text.txt")]);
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
    assert!(only_error(&made).message.contains("not found"));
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
fn a_package_is_refused_with_the_reason() {
    let folder = Folder::new();
    let made = compile(&folder.0, "Text\n#import \"@preview/cetz:0.4.0\": canvas");
    let error = only_error(&made);
    assert!(
        error.message.contains("@preview/cetz:0.4.0"),
        "{}",
        error.message
    );
    assert!(
        error.message.contains("does not download packages"),
        "{}",
        error.message
    );
    assert_eq!(error.line, 2);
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
    let spot = document.spot_of(at + 1).unwrap();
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
    let spot = document.spot_of(at).unwrap();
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
        document.spot_of(at).unwrap(),
        document.spot_of(at + 10).unwrap(),
    );
    assert_eq!(a.y, b.y);
    assert!(b.x + b.caret > a.x + a.caret + 20.0);
}

#[test]
fn a_place_that_is_not_shown_goes_to_the_nearest() {
    let (text, document) = report();
    let spot = document.spot_of(text.find("#pagebreak").unwrap()).unwrap();
    assert!(!spot.exact);
    assert_eq!(
        document.spot_of(usize::MAX / 2).map(|s| s.exact),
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
    let spot = document.spot_of(text.find("words").unwrap()).unwrap();
    assert!(spot.exact && spot.height > spot.width, "{spot:?}");
    let (x, y) = middle(&spot);
    let offset = document.place_at(0, x, y).unwrap().offset;
    assert!(offset >= text.find("Turned").unwrap(), "{offset}");
}
