/* libclass.h -- which library a file belongs to, decided only by its extension.
 *
 * A "library" (Pictures, Music, Videos ...) is a filtered view over the whole disk, not a folder. The table
 * lists every common extension of each kind, whether or not YouOS can open it yet, so a file lands in the right
 * library today and nothing has to be revisited when support for a format arrives. To add an extension, add one
 * string to the right list below.
 *
 * Rules: the LAST extension counts ("backup.tar.gz" is "gz"); matching ignores case ("PHOTO.JPG" = "photo.jpg");
 * a name with no extension, only a leading dot (".bashrc"), or a trailing dot belongs to no library. One
 * extension may sit in two libraries on purpose (json is both a document and code): a library is a view. */
#ifndef LIBCLASS_H
#define LIBCLASS_H

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("no-tree-loop-distribute-patterns")
#endif

enum { LIB_PICTURES = 0, LIB_MUSIC, LIB_VIDEOS, LIB_DOCUMENTS, LIB_ARCHIVES, LIB_CODE, LIB_RECENT, LIB_COUNT };
#define LIB_KINDS 6                       /* libraries decided by extension (everything before LIB_RECENT) */
#define LIB_EXT_MAX 8                     /* longest extension in the table; longer names never match */

static const char* const lib_ext_pictures[] = {
    "png","jpg","jpeg","jpe","jfif","gif","bmp","dib","webp","tif","tiff","ico","cur","svg","svgz","heic","heif",
    "avif","jxl","apng","raw","dng","cr2","cr3","nef","arw","orf","rw2","raf","psd","xcf","ai","eps","tga","pcx",
    "pnm","ppm","pgm","pbm","exr","hdr","jp2","j2k","emf","wmf","ymjp", 0 };
static const char* const lib_ext_music[] = {
    "mp3","wav","flac","ogg","oga","opus","aac","m4a","m4b","wma","aiff","aif","aifc","mid","midi","kar","amr",
    "ape","ac3","dts","wv","mka","weba","mpc","ra","caf","au","snd","aax", 0 };
static const char* const lib_ext_videos[] = {
    "mp4","m4v","mkv","webm","avi","mov","qt","wmv","asf","flv","f4v","mpg","mpeg","mpe","m2v","mpv","3gp","3g2",
    "ogv","ogm","mts","m2ts","vob","divx","rm","rmvb","dv","mxf","mk3d", 0 };
static const char* const lib_ext_documents[] = {
    "txt","md","markdown","rtf","pdf","doc","docx","dot","dotx","odt","ott","xls","xlsx","xlsm","ods","ppt","pptx",
    "odp","csv","tsv","epub","mobi","djvu","log","tex","json","xml","yaml","yml","ini","cfg","conf","html","htm",
    "xhtml","pages","numbers","key", 0 };
static const char* const lib_ext_archives[] = {
    "zip","tar","gz","tgz","bz2","tbz","xz","txz","zst","lz","lzma","7z","rar","iso","img","cab","jar","war","deb",
    "rpm","apk","dmg","cpio","z", 0 };
static const char* const lib_ext_code[] = {
    "c","h","cpp","hpp","cc","cxx","hxx","hh","rs","go","py","pyw","js","mjs","ts","tsx","jsx","java","kt","cs","asm",
    "nasm","s","sh","bash","zsh","bat","cmd","ps1","lua","php","rb","pl","swift","dart","sql","css","scss","json",
    "xml","html","htm","toml","yaml","yml","mk","meson","cmake","gradle","vue","svelte", 0 };

static inline const char* const* lib_ext_list(int lib) {
    switch (lib) {
        case LIB_PICTURES:  return lib_ext_pictures;
        case LIB_MUSIC:     return lib_ext_music;
        case LIB_VIDEOS:    return lib_ext_videos;
        case LIB_DOCUMENTS: return lib_ext_documents;
        case LIB_ARCHIVES:  return lib_ext_archives;
        case LIB_CODE:      return lib_ext_code;
        default:            return 0;
    }
}

static inline const char* lib_name(int lib) {
    static const char* const n[LIB_COUNT] = { "Pictures", "Music", "Videos", "Documents", "Archives", "Code", "Recent" };
    return (lib >= 0 && lib < LIB_COUNT) ? n[lib] : "";
}

/* Copies the extension of `name` (lower-cased, no dot) into ext[LIB_EXT_MAX + 1]. Returns its length, or 0 when
 * the name has none (or it is longer than LIB_EXT_MAX, which no listed extension is). */
static inline int lib_extension(const char* name, char* ext) {
    int len = 0, dot = -1;
    while (name[len]) { if (name[len] == '.') dot = len; len++; }
    if (dot <= 0 || dot == len - 1) { ext[0] = 0; return 0; }          /* no dot, leading dot only, or trailing dot */
    int n = len - dot - 1;
    if (n > LIB_EXT_MAX) { ext[0] = 0; return 0; }
    for (int i = 0; i < n; i++) {
        char c = name[dot + 1 + i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        ext[i] = c;
    }
    ext[n] = 0;
    return n;
}

static inline int lib_ext_listed(int lib, const char* ext) {
    const char* const* l = lib_ext_list(lib);
    if (!l) return 0;
    for (int i = 0; l[i]; i++) {
        const char* a = l[i]; const char* b = ext;
        while (*a && *a == *b) { a++; b++; }
        if (*a == 0 && *b == 0) return 1;
    }
    return 0;
}

/* Bit (1 << LIB_xxx) for every library that lists this file's extension; 0 = none. */
static inline unsigned lib_classify(const char* name) {
    char ext[LIB_EXT_MAX + 1];
    if (lib_extension(name, ext) == 0) return 0;
    unsigned m = 0;
    for (int k = 0; k < LIB_KINDS; k++) if (lib_ext_listed(k, ext)) m |= (1u << k);
    return m;
}

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
#endif
