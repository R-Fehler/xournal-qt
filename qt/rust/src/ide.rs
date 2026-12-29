//! What an editor asks about a text while it is written (qt/docs/features/typst.md, "Writing help"): what may come at
//! the cursor, what the thing under it is, and where it is defined. Typst's own `typst-ide` answers, over the last
//! compiled document with the editor's text as it is now: the other files, the packages and the fonts are those the
//! document was made with, and labels and the keys of its bibliography come from its pages.

use std::panic::{catch_unwind, AssertUnwindSafe};

use typst::diag::FileResult;
use typst::foundations::{Bytes, Datetime, Duration as TypstDuration};
use typst::syntax::{FileId, RootedPath, Side, Source, VirtualPath, VirtualRoot};
use typst::text::{Font, FontBook};
use typst::utils::LazyHash;
use typst::{Library, World, WorldExt};
use typst::foundations::{NativeElement, Selector, Value};
use typst::introspection::Introspector;
use typst::model::FigureElem;
use typst_ide::{CompletionKind, Definition, IdeWorld, Tooltip};

use crate::engine::{Document, Snapshot};

/// At most this many suggestions (Typst gives all functions of its library at `#`)
const MAX_SUGGESTIONS: usize = 400;

/// One thing that may be written at the cursor.
#[derive(Clone, Debug, PartialEq)]
pub struct Suggestion {
    pub kind: Kind,
    /// What is shown
    pub label: String,
    /// What is written; `${name}` marks a place to fill in (the first one: where the cursor goes)
    pub apply: String,
    /// A line about it, if any
    pub detail: String,
}

/// What a suggestion is, for its icon.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u8)]
pub enum Kind {
    Syntax = 0,
    Function = 1,
    Type = 2,
    Parameter = 3,
    Constant = 4,
    Path = 5,
    Package = 6,
    Label = 7,
    Font = 8,
    Symbol = 9,
}

/// Where the suggestions replace the text: from byte `from` to the cursor.
#[derive(Clone, Debug, Default)]
pub struct Suggestions {
    pub from: usize,
    pub items: Vec<Suggestion>,
}

/// A place in a file of the document.
/// A labelled element or a figure of the document (Go to a heading, when searching: qt/docs/features/navigation.md)
#[derive(Clone, Debug, PartialEq)]
pub struct Landmark {
    pub figure: bool,
    /// Its label without `<>`, "" if it has none
    pub label: String,
    /// What it says: a figure's caption, else the text of the element (as the suggestions after `@` show it)
    pub title: String,
    /// 0-based
    pub page: usize,
    /// Where it begins on its page (points from the top left)
    pub x: f64,
    pub y: f64,
    /// Its file from the document's folder (`None`: the document itself)
    pub file: Option<String>,
    /// Where it is written in that file (bytes; 0 if not known)
    pub start: usize,
}

#[derive(Clone, Debug, PartialEq)]
pub struct Defined {
    /// From the document's folder; `None`: the document itself. A package's file: `@ns/name:1.0.0/path`.
    pub file: Option<String>,
    /// Bytes of that file; a whole file (an `#include`d one): 0..0
    pub start: usize,
    pub end: usize,
}

/// The compiled document's world, with one file's text as the editor has it now.
struct Now<'a> {
    base: &'a Snapshot,
    source: Source,
}

impl World for Now<'_> {
    fn library(&self) -> &LazyHash<Library> {
        self.base.library()
    }
    fn book(&self) -> &LazyHash<FontBook> {
        self.base.book()
    }
    fn main(&self) -> FileId {
        self.base.main()
    }
    fn source(&self, id: FileId) -> FileResult<Source> {
        if id == self.source.id() {
            return Ok(self.source.clone());
        }
        self.base.source(id)
    }
    fn file(&self, id: FileId) -> FileResult<Bytes> {
        if id == self.source.id() {
            return Ok(Bytes::from_string(self.source.clone()));
        }
        self.base.file(id)
    }
    fn font(&self, index: usize) -> Option<Font> {
        self.base.font(index)
    }
    fn today(&self, offset: Option<TypstDuration>) -> Option<Datetime> {
        self.base.today(offset)
    }
}

impl IdeWorld for Now<'_> {
    fn upcast(&self) -> &dyn World {
        self
    }
    fn files(&self) -> Vec<FileId> {
        self.base.project_files()
    }
}

impl Document {
    /// The file `file` (from the document's folder; `None`: the document itself) with the text `text`.
    fn now(&self, file: Option<&str>, text: &str) -> Option<Now<'_>> {
        let base = self.world();
        let id = match file {
            None | Some("") => base.main(),
            Some(name) => FileId::new(RootedPath::new(VirtualRoot::Project, VirtualPath::new(name).ok()?)),
        };
        Some(Now {
            base,
            source: Source::new(id, text.into()),
        })
    }

    /// What may be written at byte `cursor` of `text`. `explicit`: asked for (Ctrl+Space), not only typed.
    pub fn suggest(&self, file: Option<&str>, text: &str, cursor: usize, explicit: bool) -> Suggestions {
        let Some(now) = self.now(file, text) else {
            return Suggestions::default();
        };
        let cursor = cursor.min(text.len());
        let found = catch_unwind(AssertUnwindSafe(|| {
            typst_ide::autocomplete(&now, Some(self.paged()), &now.source, cursor, explicit)
        }));
        let Ok(Some((from, found))) = found else {
            return Suggestions::default();
        };
        let items = found
            .into_iter()
            .take(MAX_SUGGESTIONS)
            .map(|c| Suggestion {
                kind: match c.kind {
                    CompletionKind::Syntax => Kind::Syntax,
                    CompletionKind::Func => Kind::Function,
                    CompletionKind::Type => Kind::Type,
                    CompletionKind::Param => Kind::Parameter,
                    CompletionKind::Constant => Kind::Constant,
                    CompletionKind::Path => Kind::Path,
                    CompletionKind::Package => Kind::Package,
                    CompletionKind::Label => Kind::Label,
                    CompletionKind::Font => Kind::Font,
                    CompletionKind::Symbol(_) => Kind::Symbol,
                },
                apply: c.apply.as_deref().unwrap_or(&c.label).to_string(),
                label: c.label.to_string(),
                detail: c.detail.map(|d| d.to_string()).unwrap_or_default(),
            })
            .collect();
        Suggestions { from, items }
    }

    /// What the thing at byte `cursor` of `text` is: a text, or Typst code (`code`). `None`: nothing to say.
    pub fn describe(&self, file: Option<&str>, text: &str, cursor: usize) -> Option<(String, bool)> {
        let now = self.now(file, text)?;
        let cursor = cursor.min(text.len());
        let found = catch_unwind(AssertUnwindSafe(|| {
            typst_ide::tooltip(&now, Some(self.paged()), &now.source, cursor, Side::After)
                .or_else(|| typst_ide::tooltip(&now, Some(self.paged()), &now.source, cursor, Side::Before))
        }));
        match found.ok()?? {
            Tooltip::Text(t) => Some((t.to_string(), false)),
            Tooltip::Code(c) => Some((c.to_string(), true)),
        }
    }

    /// Where the thing at byte `cursor` of `text` is defined, if in a file (not in Typst's own library).
    /// The labelled elements and the figures, in the order of the document.
    pub fn landmarks(&self) -> Vec<Landmark> {
        const LONGEST: usize = 120;
        let found = catch_unwind(AssertUnwindSafe(|| {
            let introspector = self.paged().introspector();
            let mut elems = introspector.query_labelled().to_vec();
            for figure in introspector.query(&Selector::Elem(FigureElem::ELEM, None)) {
                if figure.label().is_none() {
                    elems.push(figure);
                }
            }
            let mut out = Vec::new();
            for elem in elems {
                let Some(location) = elem.location() else { continue };
                let Some(at) = introspector.position(location) else { continue };
                let figure = elem.to_packed::<FigureElem>();
                // (as typst_ide's analyze_labels: the caption's body, else the element's body, else all of it)
                let caption = figure.as_ref().and_then(|f| match f.caption.as_option() {
                    Some(Some(caption)) => Some(caption.clone().pack()),
                    _ => None,
                });
                let shown = caption.as_ref().unwrap_or(&elem);
                let body = match shown.get_by_name("body") {
                    Ok(Value::Content(content)) => Some(content),
                    _ => None,
                };
                let mut title: String = body.as_ref().unwrap_or(shown).plain_text().trim().to_string();
                if title.chars().count() > LONGEST {
                    title = title.chars().take(LONGEST).collect::<String>() + "…";
                }
                out.push(Landmark {
                    figure: figure.is_some(),
                    label: elem.label().map(|l| l.resolve().to_string()).unwrap_or_default(),
                    title,
                    page: at.page.get() - 1,
                    x: at.point.x.to_pt(),
                    y: at.point.y.to_pt(),
                    file: elem.span().id().and_then(|id| self.world().name_of(id)),
                    start: self.world().range(elem.span()).map_or(0, |r| r.start),
                });
            }
            out.sort_by(|a, b| (a.page, a.y).partial_cmp(&(b.page, b.y)).unwrap_or(std::cmp::Ordering::Equal));
            out
        }));
        found.unwrap_or_default()
    }

    pub fn definition(&self, file: Option<&str>, text: &str, cursor: usize) -> Option<Defined> {
        let now = self.now(file, text)?;
        let cursor = cursor.min(text.len());
        let found = catch_unwind(AssertUnwindSafe(|| {
            let at = |side| typst_ide::definition(&now, Some(self.paged()), &now.source, cursor, side);
            at(Side::After).or_else(|| at(Side::Before))
        }));
        let name = |id: FileId| {
            if id == now.source.id() {
                file.filter(|f| !f.is_empty()).map(str::to_string)
            } else {
                self.world().name_of(id)
            }
        };
        match found.ok()?? {
            Definition::Span(span) => {
                let id = span.id()?;
                let range = catch_unwind(AssertUnwindSafe(|| now.range(span))).ok()??;
                Some(Defined {
                    file: name(id),
                    start: range.start,
                    end: range.end,
                })
            }
            Definition::File(id) => Some(Defined {
                file: name(id),
                start: 0,
                end: 0,
            }),
            Definition::Std(_) => None,
        }
    }
}
