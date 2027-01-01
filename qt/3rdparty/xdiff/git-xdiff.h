/*
 * xournal-qt: what xdiff needs of the program it is built into (in git: git-compat-util.h, in libgit2: a file of this
 * name). Its functions get names of their own, so that another xdiff in the same program (libgit2's) is not mixed up
 * with this one.
 *
 * @license GNU LGPL v2.1 or later (as xdiff)
 */
#ifndef XQT_GIT_XDIFF_H
#define XQT_GIT_XDIFF_H

#include <assert.h>
#include <ctype.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define xdl_alloc_grow_helper xqt_xdl_alloc_grow_helper
#define xdl_bogosqrt xqt_xdl_bogosqrt
#define xdl_blankline xqt_xdl_blankline
#define xdl_build_script xqt_xdl_build_script
#define xdl_cha_alloc xqt_xdl_cha_alloc
#define xdl_cha_free xqt_xdl_cha_free
#define xdl_cha_init xqt_xdl_cha_init
#define xdl_change_compact xqt_xdl_change_compact
#define xdl_diff xqt_xdl_diff
#define xdl_do_diff xqt_xdl_do_diff
#define xdl_do_histogram_diff xqt_xdl_do_histogram_diff
#define xdl_do_patience_diff xqt_xdl_do_patience_diff
#define xdl_emit_diff xqt_xdl_emit_diff
#define xdl_emit_diffrec xqt_xdl_emit_diffrec
#define xdl_emit_hunk_hdr xqt_xdl_emit_hunk_hdr
#define xdl_fall_back_diff xqt_xdl_fall_back_diff
#define xdl_free_env xqt_xdl_free_env
#define xdl_free_script xqt_xdl_free_script
#define xdl_get_hunk xqt_xdl_get_hunk
#define xdl_guess_lines xqt_xdl_guess_lines
#define xdl_hash_record_verbatim xqt_xdl_hash_record_verbatim
#define xdl_hash_record_with_whitespace xqt_xdl_hash_record_with_whitespace
#define xdl_hash_record xqt_xdl_hash_record
#define xdl_hashbits xqt_xdl_hashbits
#define xdl_mmfile_first xqt_xdl_mmfile_first
#define xdl_mmfile_size xqt_xdl_mmfile_size
#define xdl_num_out xqt_xdl_num_out
#define xdl_prepare_env xqt_xdl_prepare_env
#define xdl_recmatch xqt_xdl_recmatch
#define xdl_recs_cmp xqt_xdl_recs_cmp

#if defined(__GNUC__) || defined(__clang__)
#define XDL_UNUSED __attribute__((unused))
#else
#define XDL_UNUSED
#endif

#define xdl_malloc(x) malloc(x)
#define xdl_calloc(n, sz) calloc(n, sz)
#define xdl_free(ptr) free(ptr)
#define xdl_realloc(ptr, x) realloc(ptr, x)

/* (a fault of xdiff itself: no result instead of the end of the program) */
#define XDL_BUG(ret, ...) return ret

static inline bool xdl_signed_add_overflows(long a, long b) {
    return (b > 0 && a > LONG_MAX - b) || (b < 0 && a < LONG_MIN - b);
}
static inline bool xdl_st_add_overflow_(size_t a, size_t b, size_t* out) {
    *out = a + b;
    return b > SIZE_MAX - a;
}
#define xdl_st_add_overflow(a, b, out) xdl_st_add_overflow_((a), (b), (out))
#define xdl_st_add3_overflow(a, b, c, out) \
    (xdl_st_add_overflow((a), (b), (out)) || xdl_st_add_overflow(*(out), (c), (out)))
#define xdl_st_add4_overflow(a, b, c, d, out) \
    (xdl_st_add3_overflow((a), (b), (c), (out)) || xdl_st_add_overflow(*(out), (d), (out)))
#define xdl_st_add5_overflow(a, b, c, d, e, out) \
    (xdl_st_add4_overflow((a), (b), (c), (d), (out)) || xdl_st_add_overflow(*(out), (e), (out)))

/* (lines ignored by a regular expression: not used) */
typedef int xdl_regex_t;
typedef int xdl_regmatch_t;
static inline int xdl_regexec_buf(const xdl_regex_t* preg, const char* buf, size_t size, size_t nmatch,
                                  xdl_regmatch_t pmatch[], int eflags) {
    (void)preg; (void)buf; (void)size; (void)nmatch; (void)pmatch; (void)eflags;
    return -1;
}

#endif
