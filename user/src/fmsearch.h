/* fmsearch.h -- the file manager's search box: does a file name match what was typed?
 *
 * The text is split on spaces into terms and EVERY term must match (so "report 2026" finds "Report_2026.pdf").
 * A term without wildcards matches anywhere in the name; a term with `*` (any run of characters) or `?` (any one
 * character) must match the whole name ("*.png", "img_??.jpg"). Case never matters. An empty box matches all.
 * Pure code: no allocation, no libc. */
#ifndef FMSEARCH_H
#define FMSEARCH_H

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("no-tree-loop-distribute-patterns")
#endif

static inline int fmq_lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

/* Whole-name wildcard match of pattern p[0..pn) against s (case-insensitive), iterative with one backtrack point. */
static inline int fmq_wild(const char* p, int pn, const char* s) {
    int pi = 0, star = -1; const char* sp = 0; const char* si = s;
    while (*si) {
        if (pi < pn && p[pi] == '*') { star = pi++; sp = si; }
        else if (pi < pn && (p[pi] == '?' || fmq_lower((unsigned char)p[pi]) == fmq_lower((unsigned char)*si))) { pi++; si++; }
        else if (star >= 0) { pi = star + 1; si = ++sp; }
        else return 0;
    }
    while (pi < pn && p[pi] == '*') pi++;
    return pi == pn;
}

/* Substring match of t[0..tn) anywhere in s (case-insensitive). */
static inline int fmq_sub(const char* t, int tn, const char* s) {
    if (tn == 0) return 1;
    for (; *s; s++) {
        int i = 0;
        while (i < tn && s[i] && fmq_lower((unsigned char)s[i]) == fmq_lower((unsigned char)t[i])) i++;
        if (i == tn) return 1;
    }
    return 0;
}

/* 1 when `name` matches every term of `query`. */
static inline int fm_match(const char* query, const char* name) {
    const char* q = query;
    for (;;) {
        while (*q == ' ') q++;
        if (!*q) return 1;
        const char* st = q; int wild = 0;
        while (*q && *q != ' ') { if (*q == '*' || *q == '?') wild = 1; q++; }
        int tn = (int)(q - st);                                      /* no copy is made, so a term of any length is safe */
        if (wild ? !fmq_wild(st, tn, name) : !fmq_sub(st, tn, name)) return 0;
    }
}

/* 1 when the box holds something to search for (not empty, not only blanks). */
static inline int fm_query_active(const char* query) {
    for (; *query; query++) if (*query != ' ') return 1;
    return 0;
}

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
#endif
