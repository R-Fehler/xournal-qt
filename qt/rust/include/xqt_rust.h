/*
 * xournal-qt: the C API of the app's Rust library (qt/rust/README.md, qt/docs/decisions/0009-rust-library.md). Only the
 * adapter of each feature includes it (Typst: qt/src/typst/RustTypesetter.cpp); the library is opened at run time.
 *
 * Text is UTF-8. What a function returns belongs to the library and is freed by the function named with it. No
 * function throws or panics. Change XQT_RUST_ABI_VERSION (and ABI_VERSION in src/lib.rs) with every change that an app
 * built before could not live with.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XQT_RUST_ABI_VERSION 5

uint32_t xqt_rust_abi_version(void);

void xqt_rust_bytes_free(uint8_t* data, size_t size);
void xqt_rust_string_free(char* string);

/* --- Typst ------------------------------------------------------------------------------------------------------- */

/* Compiles one text after the other on threads of its own; keeps the fonts, the files read and Typst's results between
 * the calls. */
typedef struct xqt_typst_engine xqt_typst_engine;
/* A compiled document, for the places of its text. It does not need its engine any more. */
typedef struct xqt_typst_document xqt_typst_document;

enum {
    XQT_TYPST_OK = 0,
    XQT_TYPST_ERRORS = 1,
    /* After one of these three the engine is of no use any more: free it and make another. */
    XQT_TYPST_TIMED_OUT = 2,
    XQT_TYPST_CANCELLED = 3,
    XQT_TYPST_OUT_OF_MEMORY = 4,
    /* The compiler itself failed (a panic was caught); the engine can go on. */
    XQT_TYPST_FAILED = 5
};

typedef struct {
    double width, height; /* points */
    uint64_t hash;        /* the same as long as the page looks the same */
} xqt_typst_page;

typedef struct {
    const char* message;
    const char* hints; /* what Typst suggests, a line each; "" */
    const char* file;  /* from the document's folder; NULL: the document itself (or no place) */
    uint64_t start, end; /* bytes of that file; start > end: no place */
    uint32_t line, column; /* from 1; 0: no place */
    int32_t is_error;
} xqt_typst_diagnostic;

typedef struct {
    int32_t status;
    const uint8_t* pdf; /* without the structure for screen readers (see xqt_typst_document_pdf) */
    size_t pdf_size;
    const xqt_typst_page* pages;
    size_t page_count;
    const xqt_typst_diagnostic* diagnostics;
    size_t diagnostic_count;
    const char* const* files; /* absolute: the files the document read or looked for */
    size_t file_count;
    /* packages it imports that are not on this machine, "@preview/name:1.2.3" (Typst's package folders: see
     * xqt_typst_package_cache), sorted */
    const char* const* missing_packages;
    size_t missing_package_count;
} xqt_typst_result;

typedef struct {
    char* file; /* NULL: the document itself; else free it with xqt_rust_string_free */
    uint64_t offset; /* bytes */
} xqt_typst_place;

typedef struct {
    uint32_t page; /* from 0 */
    int32_t exact; /* 0: what is nearest to the place */
    double x, y, width, height; /* points from the page's top left */
    double caret; /* from x: where in the box the place is */
} xqt_typst_spot;

/* "0.15.1"; never freed */
const char* xqt_typst_version(void);
/* Compilations nobody waits for any more that still run */
size_t xqt_typst_abandoned(void);

/* system_fonts: also the machine's fonts. memory_limit: bytes, 0: none. NULL if its threads cannot be made. */
xqt_typst_engine* xqt_typst_engine_new(int32_t system_fonts, uint64_t memory_limit);
/* Returns at once, also when an abandoned compilation still runs. Not while xqt_typst_compile is in a call. */
void xqt_typst_engine_free(xqt_typst_engine* engine);
/* From any thread: the running compilation returns within some milliseconds as XQT_TYPST_CANCELLED. */
void xqt_typst_cancel(const xqt_typst_engine* engine);

/* A text that wins over the file `path` (absolute) of the document's folder: a file open in the app, not yet saved. */
typedef struct {
    const char* path;
    size_t path_size;
    const char* text;
    size_t text_size;
} xqt_typst_overlay;

/* Compile `source` as the file `path` (absolute; it is not read, only the files of its folder are, or their
 * `overlays`). Waits for it, at most limit_ms (0: for ever). Free the result with xqt_typst_result_free. */
xqt_typst_result* xqt_typst_compile(const xqt_typst_engine* engine, const char* source, size_t source_size,
                                    const char* path, size_t path_size, const xqt_typst_overlay* overlays,
                                    size_t overlay_count, int32_t utc_offset_minutes, uint32_t limit_ms);
void xqt_typst_result_free(xqt_typst_result* result);
/* The document of an XQT_TYPST_OK result, once (then NULL); free it with xqt_typst_document_free. */
xqt_typst_document* xqt_typst_take_document(xqt_typst_result* result);
void xqt_typst_document_free(xqt_typst_document* document);

/* What of the sources a place of a page (points from the top left) comes from; 0: nothing. */
int32_t xqt_typst_place_at(const xqt_typst_document* document, uint32_t page, double x, double y, xqt_typst_place* out);
/* Where a byte of a source is on the pages: of `file` (from the document's folder, as in xqt_typst_place; NULL: the
 * document itself); 0: nothing is. */
int32_t xqt_typst_spot_of(const xqt_typst_document* document, const char* file, size_t file_size, uint64_t offset,
                          xqt_typst_spot* out);
/* The document as PDF, tagged: with the structure that screen readers use. NULL and *error (free it with
 * xqt_rust_string_free) if it fails; free it with xqt_rust_bytes_free. */
uint8_t* xqt_typst_document_pdf(const xqt_typst_document* document, int32_t tagged, size_t* size, char** error);

/* Writing help (qt/docs/features/typst.md, "Writing help"), over the document with one of its files as an editor has it
 * now: `file` (from the document's folder; NULL: the document itself) with the text `source`. Each waits at most
 * limit_ms for a thread of the engine, under its memory limit; any thread may ask. */
/* What may be written at byte `cursor` (asked: Ctrl+Space, not only typed). NULL: nothing (or not in time). Else the
 * suggestions, which replace the text from byte *from to the cursor: one per record (0x1e between them), with four
 * fields (0x1f between them): the kind (0 syntax, 1 function, 2 type, 3 parameter, 4 constant, 5 path, 6 package,
 * 7 label or key of a bibliography, 8 font, 9 symbol), what is shown, what is written (`${name}` marks a place to fill
 * in) and a line about it. Free it with xqt_rust_string_free. */
char* xqt_typst_suggest(const xqt_typst_document* document, const char* file, size_t file_size, const char* source,
                        size_t source_size, uint64_t cursor, int32_t asked, uint32_t limit_ms, uint64_t* from);
/* What the thing at byte `cursor` is; NULL: nothing to say. *code 1: it is Typst code, 0: a text. Free it with
 * xqt_rust_string_free. */
char* xqt_typst_describe(const xqt_typst_document* document, const char* file, size_t file_size, const char* source,
                         size_t source_size, uint64_t cursor, uint32_t limit_ms, int32_t* code);
/* Where the thing at byte `cursor` is defined; 0: not in a file (Typst's own, or nothing). *file: from the document's
 * folder (free it with xqt_rust_string_free), NULL: the document itself; *start and *end bytes there (0, 0: the whole
 * file, as of an #include). */
/* The labelled elements and the figures of the document, in its order: records (0x1e between them) of eight fields (0x1f
 * between them): 1 a figure / 0 not, its label ("" none), what it says (a figure's caption), its page (0-based), x and y
 * (points from the page's top left), its file from the document's folder ("" the document itself), and the byte in that
 * file where it is written. NULL: none, or not within `limit_ms`. Free it with xqt_rust_string_free. */
char* xqt_typst_landmarks(const xqt_typst_document* document, uint32_t limit_ms);
int32_t xqt_typst_definition(const xqt_typst_document* document, const char* file, size_t file_size,
                             const char* source, size_t source_size, uint64_t cursor, uint32_t limit_ms,
                             char** out_file, uint64_t* start, uint64_t* end);

/* Unpack the archive of a package, downloaded by the app, where the next compilation finds it. `spec` is
 * "@namespace/name:1.2.3", and the archive's typst.toml must name that. `from_repository` 0: a package of Typst Universe
 * ("@preview", the .tar.gz of packages.typst.org/preview/<name>-<version>.tar.gz), into the folder of downloaded
 * packages. 1: a tag of a Git repository as GitHub or GitLab give it (its files in one folder at the top; any namespace
 * but "preview"), into the folder of packages put there by hand (TYPST_PACKAGE_PATH, or the system's data folder +
 * typst/packages). This library never downloads. 1: it is there (also if it was already); 0 and *error (free it with
 * xqt_rust_string_free) if it fails, and nothing was written. */
int32_t xqt_typst_install_package(const char* spec, size_t spec_size, const uint8_t* archive, size_t archive_size,
                                  int32_t from_repository, char** error);
/* The folder of downloaded packages (TYPST_PACKAGE_CACHE_PATH, or the system's cache folder + typst/packages):
 * 1 and *out (free it with xqt_rust_string_free), or 0 if there is none. */
int32_t xqt_typst_package_cache(char** out);

#ifdef __cplusplus
}
#endif
