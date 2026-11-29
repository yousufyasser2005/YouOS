/* Host test for user/src/libclass.h: every extension in every library, and the matching rules. The lists below are
 * the SPECIFICATION (written separately from the header): deleting an entry from the header fails a check here,
 * and so does adding one that is not listed here (so the spec and the table are always changed together). */
#include <stdio.h>
#include <string.h>
#include "user/src/libclass.h"
static int failures = 0, checks = 0;
#define expect(c, msg) do { checks++; if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)

static const char* SPEC[LIB_KINDS] = {
 /* pictures  */ " png jpg jpeg jpe jfif gif bmp dib webp tif tiff ico cur svg svgz heic heif avif jxl apng raw dng cr2 cr3 nef arw orf rw2 raf psd xcf ai eps tga pcx pnm ppm pgm pbm exr hdr jp2 j2k emf wmf ymjp ",
 /* music     */ " mp3 wav flac ogg oga opus aac m4a m4b wma aiff aif aifc mid midi kar amr ape ac3 dts wv mka weba mpc ra caf au snd aax ",
 /* videos    */ " mp4 m4v mkv webm avi mov qt wmv asf flv f4v mpg mpeg mpe m2v mpv 3gp 3g2 ogv ogm mts m2ts vob divx rm rmvb dv mxf mk3d ",
 /* documents */ " txt md markdown rtf pdf doc docx dot dotx odt ott xls xlsx xlsm ods ppt pptx odp csv tsv epub mobi djvu log tex json xml yaml yml ini cfg conf html htm xhtml pages numbers key ",
 /* archives  */ " zip tar gz tgz bz2 tbz xz txz zst lz lzma 7z rar iso img cab jar war deb rpm apk dmg cpio z ",
 /* code      */ " c h cpp hpp cc cxx hxx hh rs go py pyw js mjs ts tsx jsx java kt cs asm nasm s sh bash zsh bat cmd ps1 lua php rb pl swift dart sql css scss json xml html htm toml yaml yml mk meson cmake gradle vue svelte ",
};

static int in_spec(int lib, const char* ext) {
    char key[24]; snprintf(key, sizeof key, " %s ", ext);
    return strstr(SPEC[lib], key) != 0;
}
static void upper(const char* s, char* o) { int i = 0; for (; s[i]; i++) o[i] = (s[i] >= 'a' && s[i] <= 'z') ? (char)(s[i] - 32) : s[i]; o[i] = 0; }
static unsigned cls(const char* n) { return lib_classify(n); }
#define BIT(l) (1u << (l))

int main(void) {
    setbuf(stdout, 0);
    printf("== every listed extension lands in its library\n");
    for (int lib = 0; lib < LIB_KINDS; lib++) {
        int n = 0, miss = 0, extra = 0, missup = 0, toolong = 0;
        /* every word of the spec must classify into this library, in lower and UPPER case */
        char word[24]; const char* p = SPEC[lib];
        while (*p) {
            while (*p == ' ') p++;
            if (!*p) break;
            int k = 0; while (*p && *p != ' ' && k < 20) word[k++] = *p++;
            word[k] = 0; n++;
            char name[64], up[24], upn[64]; snprintf(name, sizeof name, "file.%s", word); upper(word, up); snprintf(upn, sizeof upn, "FILE.%s", up);
            if (!(cls(name) & BIT(lib))) { miss++; printf("    missing: %s in %s\n", word, lib_name(lib)); }
            if (!(cls(upn) & BIT(lib))) missup++;
        }
        /* and every entry of the header's table must be in the spec (no unreviewed additions) */
        const char* const* l = lib_ext_list(lib);
        for (int i = 0; l[i]; i++) {
            if (!in_spec(lib, l[i])) { extra++; printf("    not in spec: %s in %s\n", l[i], lib_name(lib)); }
            if (strlen(l[i]) > LIB_EXT_MAX) toolong++;
        }
        char msg[96];
        snprintf(msg, sizeof msg, "%s: all %d extensions classify (lower case)", lib_name(lib), n); expect(miss == 0 && n > 20, msg);
        snprintf(msg, sizeof msg, "%s: all of them also in UPPER case", lib_name(lib)); expect(missup == 0, msg);
        snprintf(msg, sizeof msg, "%s: the table holds nothing the spec does not list", lib_name(lib)); expect(extra == 0, msg);
        snprintf(msg, sizeof msg, "%s: no extension is longer than LIB_EXT_MAX", lib_name(lib)); expect(toolong == 0, msg);
    }

    printf("== the formats you asked for\n");
    expect(cls("clip.mp4") == BIT(LIB_VIDEOS), "mp4 is a video (and only a video)");
    expect(cls("movie.mkv") == BIT(LIB_VIDEOS), "mkv is a video");
    expect(cls("clip.webm") == BIT(LIB_VIDEOS), "webm is a video");
    expect(cls("old.avi") == BIT(LIB_VIDEOS) && cls("phone.3gp") == BIT(LIB_VIDEOS) && cls("cam.mov") == BIT(LIB_VIDEOS), "avi, 3gp and mov are videos");
    expect(cls("pic.webp") == BIT(LIB_PICTURES), "webp is a picture (even when animated), not a video");
    expect(cls("photo.heic") == BIT(LIB_PICTURES) && cls("shot.avif") == BIT(LIB_PICTURES), "heic and avif are pictures");
    expect(cls("song.mp3") == BIT(LIB_MUSIC) && cls("track.flac") == BIT(LIB_MUSIC) && cls("ding.wav") == BIT(LIB_MUSIC), "mp3, flac, wav are music");
    expect(cls("test.ymjp") == BIT(LIB_PICTURES), "the system's own ymjp pictures are pictures");
    expect(cls("a.ts") == BIT(LIB_CODE), ".ts is TypeScript (Code), not a video");
    expect(cls("a.mts") == BIT(LIB_VIDEOS) && cls("a.m2ts") == BIT(LIB_VIDEOS), "mts and m2ts are videos");

    printf("== matching rules\n");
    expect(cls("PHOTO.JPG") == BIT(LIB_PICTURES) && cls("photo.jpg") == BIT(LIB_PICTURES) && cls("Photo.JpG") == BIT(LIB_PICTURES), "case never matters");
    expect(cls("backup.tar.gz") == BIT(LIB_ARCHIVES), "only the LAST extension counts: backup.tar.gz is an archive");
    expect(cls("holiday.jpg.txt") == BIT(LIB_DOCUMENTS), "photo.jpg.txt is a text document (last extension)");
    expect(cls("notes.txt.mp4") == BIT(LIB_VIDEOS), "notes.txt.mp4 is a video");
    expect(cls(".bashrc") == 0 && cls(".png") == 0, "a name that is only a dot-extension has no library");
    expect(cls("Makefile") == 0 && cls("README") == 0, "no extension, no library");
    expect(cls("name.") == 0, "a trailing dot is not an extension");
    expect(cls("") == 0 && cls(".") == 0 && cls("..") == 0, "empty and dot names are safe");
    expect(cls("a.b.c.d.unknownext") == 0, "an unlisted extension is in no library");
    expect(cls("file.abcdefghijk") == 0, "an extension longer than the table's longest never matches");
    expect(cls("file.png ") == 0, "a trailing space is part of the extension, so no match");
    expect(cls("data.json") == (BIT(LIB_DOCUMENTS) | BIT(LIB_CODE)), "json is in Documents and Code at once (a library is a view)");
    expect(cls("page.html") == (BIT(LIB_DOCUMENTS) | BIT(LIB_CODE)) && cls("a.xml") == (BIT(LIB_DOCUMENTS) | BIT(LIB_CODE)), "html and xml likewise");
    expect(cls("main.c") == BIT(LIB_CODE) && cls("MAIN.C") == BIT(LIB_CODE) && cls("boot.S") == BIT(LIB_CODE), "c, C and S (assembly) are code");
    expect(cls("x.7z") == BIT(LIB_ARCHIVES), "an extension that starts with a digit works");
    expect(cls("a.png.") == 0, "'a.png.' ends in a dot: no extension");

    printf("== extension extraction and names\n");
    { char e[LIB_EXT_MAX + 1]; int n = lib_extension("Report.PDF", e); expect(n == 3 && !strcmp(e, "pdf"), "lib_extension lower-cases and returns the length"); }
    { char e[LIB_EXT_MAX + 1]; int n = lib_extension("noext", e); expect(n == 0 && e[0] == 0, "no extension gives an empty string"); }
    expect(!strcmp(lib_name(LIB_PICTURES), "Pictures") && !strcmp(lib_name(LIB_RECENT), "Recent") && !strcmp(lib_name(LIB_CODE), "Code"), "library names");
    expect(lib_name(-1)[0] == 0 && lib_name(99)[0] == 0, "an unknown library has an empty name");
    expect(lib_ext_list(LIB_RECENT) == 0 && lib_ext_list(-1) == 0, "Recent has no extension list");
    expect(LIB_COUNT == 7 && LIB_KINDS == 6, "six extension libraries plus Recent");
    {   /* a word cannot be in two lists by accident except the ones named above */
        const char* shared[] = { "json", "xml", "html", "htm", "yaml", "yml", 0 }; int unexpected = 0;
        for (int a = 0; a < LIB_KINDS; a++) for (int i = 0; lib_ext_list(a)[i]; i++) {
            int cnt = 0; for (int b = 0; b < LIB_KINDS; b++) if (lib_ext_listed(b, lib_ext_list(a)[i])) cnt++;
            if (cnt > 1) { int ok = 0; for (int k = 0; shared[k]; k++) if (!strcmp(shared[k], lib_ext_list(a)[i])) ok = 1; if (!ok) { unexpected++; printf("    in two libraries: %s\n", lib_ext_list(a)[i]); } }
        }
        expect(unexpected == 0, "the only extensions shared by two libraries are json, xml, html, htm, yaml, yml");
    }
    printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
