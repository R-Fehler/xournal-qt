//! Experiment: the Typst compiler behind a C function, to measure its size, speed and portability
//! (qt/research/typst/README.md). Not the wrapper the app would ship: it keeps nothing between calls but Typst's own
//! cache, gives no error messages, and loads the fonts anew each time.

use std::panic::catch_unwind;

use typst::diag::{FileError, FileResult};
use typst::foundations::{Bytes, Datetime, Duration};
use typst::syntax::{FileId, RootedPath, Source, VirtualPath, VirtualRoot};
use typst::text::{Font, FontBook};
use typst::utils::LazyHash;
use typst::{Library, LibraryExt, World};
use typst_layout::PagedDocument;

/// All that Typst can see: one source text and the bundled fonts. Every other file (images, packages) is refused; a
/// real wrapper decides here which files a document may read.
struct OneFile {
    library: LazyHash<Library>,
    book: LazyHash<FontBook>,
    fonts: Vec<Font>,
    source: Source,
}

impl World for OneFile {
    fn library(&self) -> &LazyHash<Library> {
        &self.library
    }
    fn book(&self) -> &LazyHash<FontBook> {
        &self.book
    }
    fn main(&self) -> FileId {
        self.source.id()
    }
    fn source(&self, id: FileId) -> FileResult<Source> {
        if id == self.source.id() {
            Ok(self.source.clone())
        } else {
            Err(FileError::AccessDenied)
        }
    }
    fn file(&self, _: FileId) -> FileResult<Bytes> {
        Err(FileError::AccessDenied)
    }
    fn font(&self, index: usize) -> Option<Font> {
        self.fonts.get(index).cloned()
    }
    fn today(&self, _: Option<Duration>) -> Option<Datetime> {
        None
    }
}

fn pdf_of(text: &str) -> Option<Vec<u8>> {
    let fonts: Vec<Font> = typst_assets::fonts().flat_map(|data| Font::iter(Bytes::new(data))).collect();
    let id = FileId::new(RootedPath::new(VirtualRoot::Project, VirtualPath::new("main.typ").ok()?));
    let world = OneFile {
        library: LazyHash::new(Library::default()),
        book: LazyHash::new(FontBook::from_fonts(&fonts)),
        fonts,
        source: Source::new(id, text.into()),
    };
    let document = typst::compile::<PagedDocument>(&world).output.ok()?;
    typst_pdf::pdf(&document, &Default::default()).ok()
}

/// Compiles `size` bytes of UTF-8 Typst source at `text`. The size of the PDF made; 0 when it cannot be compiled.
///
/// # Safety
/// `text` points to `size` readable bytes.
#[no_mangle]
pub unsafe extern "C" fn xqt_typst(text: *const u8, size: usize) -> usize {
    if text.is_null() {
        return 0;
    }
    let bytes = std::slice::from_raw_parts(text, size);
    let Ok(text) = std::str::from_utf8(bytes) else {
        return 0;
    };
    catch_unwind(|| pdf_of(text).map_or(0, |pdf| pdf.len())).unwrap_or(0)
}
