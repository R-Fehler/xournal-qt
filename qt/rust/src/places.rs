//! From a place on the pages to the source, and back. Typst gives every glyph, picture and line the span of the source
//! it came from (also inside of `#include`d files). typst-ide has functions for both ways, but its way back only knows
//! plain text and gives no box; this is the same idea for all that a document shows.

use std::hash::{Hash, Hasher};

use typst::layout::{Abs, Frame, FrameItem, Point, Transform};
use typst::model::Destination;
use typst::syntax::{Source, Span, SyntaxKind};
use typst::text::TextItem;
use typst::World;
use typst_layout::PagedDocument;

use crate::engine::Snapshot;

/// A place in a source.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Place {
    /// From the document's folder; `None`: the document itself.
    pub file: Option<String>,
    /// Bytes from its beginning.
    pub offset: usize,
}

/// A place on the pages: a box in points from the top left of page `page` (from 0).
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Spot {
    pub page: usize,
    pub x: f64,
    pub y: f64,
    pub width: f64,
    pub height: f64,
    /// Where in the box the place itself is (a text's caret).
    pub caret: f64,
    /// It shows exactly this place; else it is what is nearest to it.
    pub exact: bool,
}

/// A piece of one of the document's sources (its own folder's, not packages') and where it is shown.
pub struct Entry {
    /// From the document's folder; `None`: the document itself.
    file: Option<std::sync::Arc<str>>,
    start: usize,
    end: usize,
    page: usize,
    min: Point,
    max: Point,
    size: f64,
    /// Written text (its places run from left to right with the source's), not what a call made
    text: bool,
    /// Shown as a link into the document (the table of contents repeats the headings)
    linked: bool,
}

/// How far text may be from a click to be meant by it.
const NEAR: f64 = 14.0;

fn corners(ts: Transform, min: Point, max: Point) -> (Point, Point) {
    let all =
        [min, max, Point::new(min.x, max.y), Point::new(max.x, min.y)].map(|p| p.transform(ts));
    (
        all.iter().copied().reduce(Point::min).unwrap(),
        all.iter().copied().reduce(Point::max).unwrap(),
    )
}

fn vertical(text: &TextItem) -> (Abs, Abs) {
    let metrics = text.font.metrics();
    (
        metrics.ascender.at(text.size),
        metrics.descender.at(text.size),
    )
}

/// Call `f` for every item, with the way from its place to the page's.
fn walk<'a>(frame: &'a Frame, ts: Transform, f: &mut impl FnMut(&'a FrameItem, Transform)) {
    for (pos, item) in frame.items() {
        let here = ts.pre_concat(Transform::translate(pos.x, pos.y));
        if let FrameItem::Group(group) = item {
            walk(&group.frame, here.pre_concat(group.transform), f);
        } else {
            f(item, here);
        }
    }
}

/// What a page looks like: the same as long as its picture is. (Typst's own hash of a page also has the spans of the
/// source in it, which change with the text around them.)
pub fn look(page: &typst_layout::Page) -> u64 {
    struct Look<'a>(&'a typst_layout::Page);
    impl Hash for Look<'_> {
        fn hash<H: Hasher>(&self, state: &mut H) {
            (self.0.frame.size(), &self.0.bleed, &self.0.fill).hash(state);
            hash_frame(&self.0.frame, state);
        }
    }
    typst::utils::hash128(&Look(page)) as u64
}
fn hash_frame<H: Hasher>(frame: &Frame, state: &mut H) {
    for (pos, item) in frame.items() {
        match item {
            FrameItem::Group(group) => {
                (0u8, pos, group.transform, &group.clip).hash(state);
                hash_frame(&group.frame, state);
                9u8.hash(state);
            }
            FrameItem::Text(text) => {
                (1u8, pos, &text.font, text.size, &text.fill, &text.stroke).hash(state);
                for g in &text.glyphs {
                    (g.id, g.x_advance, g.x_offset, g.y_advance, g.y_offset).hash(state);
                }
            }
            FrameItem::Shape(shape, _) => (2u8, pos, shape).hash(state),
            FrameItem::Image(image, size, _) => (3u8, pos, image, size).hash(state),
            // (nothing to see; where links go is read from the new PDF)
            FrameItem::Link(..) | FrameItem::Tag(_) => {}
        }
    }
}

/// From the page as it was laid out to the page of the PDF, which has the bleed around it.
fn to_paper(page: &typst_layout::Page) -> Transform {
    Transform::translate(page.bleed.left, page.bleed.top)
}

/// A box of an item with what it comes from.
struct Boxed {
    min: Point,
    max: Point,
    span: Span,
    /// The glyph's place in its span's text, and its length there
    within: usize,
    length: usize,
    kind: Kind,
}
#[derive(Clone, Copy, Eq, PartialEq)]
enum Kind {
    Text,
    Image,
    Shape,
}

fn boxes(item: &FrameItem, f: &mut impl FnMut(Boxed)) {
    match item {
        FrameItem::Text(text) => {
            let (up, down) = vertical(text);
            let mut x = Abs::zero();
            for glyph in &text.glyphs {
                let width = glyph.x_advance.at(text.size);
                f(Boxed {
                    min: Point::new(x, -up),
                    max: Point::new(x + width, -down),
                    span: glyph.span.0,
                    within: glyph.span.1.into(),
                    length: glyph.range().len(),
                    kind: Kind::Text,
                });
                x += width;
            }
        }
        FrameItem::Image(_, size, span) => f(Boxed {
            min: Point::zero(),
            max: size.to_point(),
            span: *span,
            within: 0,
            length: 0,
            kind: Kind::Image,
        }),
        FrameItem::Shape(shape, span) => {
            let bbox = shape.bbox(true);
            f(Boxed {
                min: bbox.min,
                max: bbox.max,
                span: *span,
                within: 0,
                length: 0,
                kind: Kind::Shape,
            });
        }
        _ => {}
    }
}

fn is_text(kind: SyntaxKind) -> bool {
    matches!(kind, SyntaxKind::Text | SyntaxKind::MathText)
}

pub fn place_at(
    pages: &PagedDocument,
    world: &Snapshot,
    page: usize,
    x: f64,
    y: f64,
) -> Option<Place> {
    let page = pages.pages().get(page)?;
    let click = Point::new(Abs::pt(x), Abs::pt(y));
    // The best so far: how well it fits (smaller is better), then its box
    let mut best: Option<((u8, f64), Span, usize)> = None;
    walk(&page.frame, to_paper(page), &mut |item, ts| {
        let Some(at) = ts.invert().map(|inverse| click.transform(inverse)) else {
            return;
        };
        boxes(item, &mut |b| {
            if b.span.id().is_none() {
                return; // (a number, a bullet: Typst made it)
            }
            let outside =
                |v: Abs, min: Abs, max: Abs| (min - v).max(v - max).max(Abs::zero()).to_pt();
            let (dx, dy) = (
                outside(at.x, b.min.x, b.max.x),
                outside(at.y, b.min.y, b.max.y),
            );
            // (beside a line belongs to the line, so what is above or below is further away)
            let distance = dx.hypot(3.0 * dy);
            let area = ((b.max.x - b.min.x).to_pt() * (b.max.y - b.min.y).to_pt()).abs();
            let fit = match b.kind {
                Kind::Text if distance == 0.0 => (0, 0.0),
                Kind::Image if distance == 0.0 => (1, area),
                Kind::Text if distance < NEAR => (2, distance),
                Kind::Shape if distance == 0.0 => (3, area),
                Kind::Text => (4, distance),
                _ => (5, distance),
            };
            if best.as_ref().is_none_or(|(known, ..)| fit <= *known) {
                // The right half of a letter is the place after it
                let after = b.kind == Kind::Text && at.x > (b.min.x + b.max.x) / 2.0;
                best = Some((fit, b.span, b.within + if after { b.length } else { 0 }));
            }
        });
    });
    let (_, span, within) = best?;
    let id = span.id()?;
    let source = world.source(id).ok()?;
    let node = source.find(span)?;
    let range = node.range();
    let offset = if is_text(node.kind()) {
        (range.start + within).min(range.end)
    } else {
        range.start
    };
    Some(Place {
        file: world.name_of(id),
        offset,
    })
}

/// Where the pieces of the document's own sources are (the document and the files of its folder that it includes), for
/// `spot_of`.
pub fn index(pages: &PagedDocument, world: &Snapshot) -> Vec<Entry> {
    use std::collections::HashMap;
    use typst::syntax::{FileId, VirtualRoot};
    // (each file's source and name once)
    let mut sources: HashMap<FileId, Option<(Source, Option<std::sync::Arc<str>>)>> = HashMap::new();
    let mut source_of = |id: FileId| -> Option<(Source, Option<std::sync::Arc<str>>)> {
        sources
            .entry(id)
            .or_insert_with(|| {
                if !matches!(id.get().root(), VirtualRoot::Project) {
                    return None;
                }
                let source = if id == world.main_source().id() {
                    world.main_source().clone()
                } else {
                    world.source(id).ok()?
                };
                Some((source, world.name_of(id).map(std::sync::Arc::from)))
            })
            .clone()
    };
    let mut all: Vec<Entry> = Vec::new();
    for (number, page) in pages.pages().iter().enumerate() {
        let first = all.len();
        let mut links: Vec<(Point, Point)> = Vec::new();
        walk(&page.frame, to_paper(page), &mut |item, ts| {
            if let FrameItem::Link(Destination::Location(_) | Destination::Position(_), size) = item
            {
                links.push(corners(ts, Point::zero(), size.to_point()));
                return;
            }
            // The glyphs of one piece of text that follow each other are one entry
            let mut run: Option<Boxed> = None;
            let size = if let FrameItem::Text(text) = item {
                text.size.to_pt()
            } else {
                0.0
            };
            let mut finish = |b: Boxed| {
                let Some((source, file)) = b.span.id().and_then(&mut source_of) else {
                    return;
                };
                let Some(node) = source.find(b.span) else {
                    return;
                };
                let range = node.range();
                let text = b.kind == Kind::Text && is_text(node.kind());
                let start = if text {
                    (range.start + b.within).min(range.end)
                } else {
                    range.start
                };
                let end = if text {
                    (start + b.length).min(range.end)
                } else {
                    range.end
                };
                let (min, max) = corners(ts, b.min, b.max);
                all.push(Entry {
                    file,
                    start,
                    end,
                    page: number,
                    min,
                    max,
                    size,
                    text,
                    linked: false,
                });
            };
            boxes(item, &mut |b| {
                if b.span.id().is_none() {
                    return;
                }
                match &mut run {
                    Some(r) if r.span == b.span && b.within >= r.within => {
                        r.length = r.length.max(b.within + b.length - r.within);
                        r.max = r.max.max(b.max);
                    }
                    _ => {
                        if let Some(r) = run.replace(b) {
                            finish(r);
                        }
                    }
                }
            });
            if let Some(r) = run {
                finish(r);
            }
        });
        for entry in &mut all[first..] {
            let (x, y) = (
                (entry.min.x + entry.max.x) / 2.0,
                (entry.min.y + entry.max.y) / 2.0,
            );
            entry.linked = links
                .iter()
                .any(|(a, b)| x >= a.x && x <= b.x && y >= a.y && y <= b.y);
        }
    }
    all
}

pub fn spot_of(index: &[Entry], file: Option<&str>, offset: usize) -> Option<Spot> {
    // Written text with the place in it; else what a small piece of the source around the place made (a picture's
    // call, a word of a formula); else what is nearest. Shown several times (a heading in the table of contents or at
    // the top of the pages): the biggest one that is no link, then the first.
    let cost = |e: &Entry| {
        let inside = e.start <= offset && offset <= e.end;
        let away = match (inside, e.text) {
            (true, true) => 0,
            (true, false) => 1 + (e.end - e.start) / 8,
            _ => 2 + offset.abs_diff(e.start).min(offset.abs_diff(e.end)),
        };
        (away, e.linked, -e.size)
    };
    let mut best: Option<(&Entry, (usize, bool, f64))> = None;
    for e in index.iter().filter(|e| e.file.as_deref() == file) {
        let c = cost(e);
        if best.as_ref().is_none_or(|(_, b)| c < *b) {
            best = Some((e, c));
        }
    }
    let (e, _) = best?;
    let inside = e.start <= offset && offset <= e.end;
    let (x, width) = (e.min.x.to_pt(), (e.max.x - e.min.x).to_pt());
    let part = if e.text && e.end > e.start {
        (offset.clamp(e.start, e.end) - e.start) as f64 / (e.end - e.start) as f64
    } else {
        0.0
    };
    Some(Spot {
        page: e.page,
        x,
        y: e.min.y.to_pt(),
        width,
        height: (e.max.y - e.min.y).to_pt(),
        caret: part * width,
        exact: inside,
    })
}
