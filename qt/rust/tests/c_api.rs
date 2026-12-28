//! The C API as the app calls it.
#![cfg(feature = "typst")]

use std::ffi::{c_char, c_void, CStr};

// (declared again here, as a C program sees them; the crate itself is only linked)
extern crate xqt_rust;

#[repr(C)]
struct Page {
    width: f64,
    height: f64,
    hash: u64,
}
#[repr(C)]
struct Diagnostic {
    message: *const c_char,
    hints: *const c_char,
    file: *const c_char,
    start: u64,
    end: u64,
    line: u32,
    column: u32,
    is_error: i32,
}
#[repr(C)]
struct Compiled {
    status: i32,
    pdf: *const u8,
    pdf_size: usize,
    pages: *const Page,
    page_count: usize,
    diagnostics: *const Diagnostic,
    diagnostic_count: usize,
    files: *const *const c_char,
    file_count: usize,
    missing_packages: *const *const c_char,
    missing_package_count: usize,
}
#[repr(C)]
struct Place {
    file: *mut c_char,
    offset: u64,
}

extern "C" {
    fn xqt_rust_abi_version() -> u32;
    fn xqt_rust_bytes_free(data: *mut u8, size: usize);
    fn xqt_typst_version() -> *const c_char;
    fn xqt_typst_engine_new(system_fonts: i32, memory_limit: u64) -> *mut c_void;
    fn xqt_typst_engine_free(engine: *mut c_void);
    fn xqt_typst_compile(
        engine: *const c_void,
        source: *const u8,
        source_size: usize,
        path: *const u8,
        path_size: usize,
        overlays: *const c_void,
        overlay_count: usize,
        utc_offset_minutes: i32,
        limit_ms: u32,
    ) -> *mut Compiled;
    fn xqt_typst_result_free(result: *mut Compiled);
    fn xqt_typst_take_document(result: *mut Compiled) -> *mut c_void;
    fn xqt_typst_document_free(document: *mut c_void);
    fn xqt_typst_place_at(
        document: *const c_void,
        page: u32,
        x: f64,
        y: f64,
        out: *mut Place,
    ) -> i32;
    fn xqt_typst_document_pdf(
        document: *const c_void,
        tagged: i32,
        size: *mut usize,
        error: *mut *mut c_char,
    ) -> *mut u8;
}

unsafe fn compile(engine: *const c_void, text: &[u8]) -> *mut Compiled {
    let path = b"/nowhere/at/all.typ";
    xqt_typst_compile(
        engine,
        text.as_ptr(),
        text.len(),
        path.as_ptr(),
        path.len(),
        std::ptr::null(),
        0,
        0,
        60_000,
    )
}

#[test]
fn versions() {
    unsafe {
        assert_eq!(xqt_rust_abi_version(), 4);
        let version = CStr::from_ptr(xqt_typst_version()).to_str().unwrap();
        // (the one that Cargo.toml pins)
        let pinned =
            include_str!("../Cargo.toml").contains(&format!("typst = {{ version = \"={version}\""));
        assert!(pinned, "{version}");
    }
}

#[test]
fn a_document_outlives_its_result_and_its_engine() {
    unsafe {
        let engine = xqt_typst_engine_new(0, 1 << 30);
        assert!(!engine.is_null());
        let result = compile(
            engine,
            b"#set page(width: 90pt, height: 50pt, margin: 5pt)\nHello world",
        );
        let shown = &*result;
        assert_eq!(
            (
                shown.status,
                shown.page_count,
                shown.diagnostic_count,
                shown.file_count
            ),
            (0, 1, 0, 0)
        );
        assert_eq!(std::slice::from_raw_parts(shown.pdf, 5), b"%PDF-");
        assert!(shown.pdf_size > 500);
        let page = &*shown.pages;
        assert!(page.width == 90.0 && page.height == 50.0 && page.hash != 0);
        let document = xqt_typst_take_document(result);
        assert!(!document.is_null() && xqt_typst_take_document(result).is_null());
        xqt_typst_result_free(result);
        xqt_typst_engine_free(engine);
        let mut place = Place {
            file: std::ptr::null_mut(),
            offset: 0,
        };
        assert_eq!(xqt_typst_place_at(document, 0, 7.0, 10.0, &mut place), 1);
        assert!(
            place.file.is_null() && place.offset >= 50,
            "{}",
            place.offset
        );
        let (mut size, mut error) = (0, std::ptr::null_mut());
        let pdf = xqt_typst_document_pdf(document, 1, &mut size, &mut error);
        assert!(!pdf.is_null() && size > 500 && error.is_null());
        xqt_rust_bytes_free(pdf, size);
        xqt_typst_document_free(document);
    }
}

#[test]
fn an_error_and_text_that_is_no_utf8() {
    unsafe {
        let engine = xqt_typst_engine_new(0, 0);
        let result = compile(engine, b"\xff\xfe\n#nothing \0 more");
        let shown = &*result;
        assert_eq!((shown.status, shown.pdf_size, shown.page_count), (1, 0, 0));
        let error = &*shown.diagnostics;
        assert_eq!(
            CStr::from_ptr(error.message).to_str().unwrap(),
            "unknown variable: nothing"
        );
        assert!(error.file.is_null() && error.is_error == 1 && !error.hints.is_null());
        assert_eq!((error.line, error.column), (2, 2));
        assert!(error.start < error.end && !shown.files.is_null() && shown.file_count == 0);
        xqt_typst_result_free(result);
        xqt_typst_engine_free(engine);
    }
}

#[test]
fn nothing_given_is_no_crash() {
    unsafe {
        xqt_typst_engine_free(std::ptr::null_mut());
        xqt_typst_result_free(std::ptr::null_mut());
        xqt_typst_document_free(std::ptr::null_mut());
        assert!(compile(std::ptr::null(), b"").is_null());
        assert!(xqt_typst_take_document(std::ptr::null_mut()).is_null());
    }
}
