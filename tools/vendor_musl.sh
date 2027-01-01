#!/bin/sh
# Copies the parts of musl that user/libc uses, unmodified. YouOS code lives in user/libc/youos and is not touched.
set -e
M=${1:?usage: bash tools/vendor_musl.sh <unpacked musl 1.2.4 tree>, after "./configure && make obj/include/bits/alltypes.h obj/include/bits/syscall.h" in it}
L=$(cd "$(dirname "$0")/.." && pwd)/user/libc
rm -rf $L/include $L/musl; mkdir -p $L/include/bits $L/musl/src $L/musl/arch $L/musl/private/bits $L/youos
cp -r $M/include/. $L/include/; rm $L/include/alltypes.h.in $L/include/sys/syscall.h
cp $M/arch/generic/bits/*.h $L/include/bits/
cp $M/arch/x86_64/bits/*.h $L/include/bits/
cp $M/obj/include/bits/alltypes.h $L/include/bits/
cp $M/obj/include/bits/syscall.h $L/musl/private/bits/
mkdir -p $L/musl/private/sys $L/musl/arch/generic; cp $M/include/sys/syscall.h $L/musl/private/sys/; cp $M/arch/generic/*.h $L/musl/arch/generic/ 2>/dev/null || true
mkdir -p $L/musl/src/multibyte; cp $M/src/multibyte/internal.h $L/musl/src/multibyte/
mkdir -p $L/musl/arch/x86_64 $L/musl/src/include $L/musl/src/internal
cp $M/arch/x86_64/*.h $L/musl/arch/x86_64/
cp -r $M/src/include/. $L/musl/src/include/
cp $M/src/internal/*.h $L/musl/src/internal/
cp $M/COPYRIGHT $L/musl/COPYRIGHT
take() { d=$1; shift; mkdir -p $L/musl/src/$d; for f in "$@"; do cp $M/src/$d/$f.c $L/musl/src/$d/; done; }
take string $(cd $M/src/string && ls *.c | grep -v '^wc\|^wm' | sed 's/\.c$//')
take ctype isalnum isalpha isascii isblank iscntrl isdigit isgraph islower isprint ispunct isspace isupper isxdigit toascii tolower toupper __ctype_b_loc __ctype_tolower_loc __ctype_toupper_loc
take stdlib abs labs llabs atoi atol atoll atof bsearch div ldiv lldiv imaxabs imaxdiv strtol strtod qsort qsort_nr ecvt fcvt gcvt
take internal floatscan intscan shgetc
take stdio __overflow __toread __towrite __uflow fflush fputs fwrite printf fprintf vprintf vfprintf snprintf sprintf vsnprintf vsprintf asprintf vasprintf puts putc_unlocked putchar_unlocked perror setvbuf setbuf setbuffer setlinebuf ofl __stdio_exit sscanf vsscanf vfscanf fileno ferror feof clearerr
cp $M/src/stdio/putc.h $L/musl/src/stdio/
take multibyte wcrtomb wctomb mbrtowc mbsinit mbtowc mbstowcs wcstombs mbsrtowcs wcsrtombs
# all of maths (only what a program calls is linked); where there is an x86_64 version it replaces the generic one
# (not fma, fmaf: those are for processors with FMA, and include the generic file from the folder above)
mkdir -p $L/musl/src/math; cp $M/src/math/*.c $M/src/math/*.h $L/musl/src/math/; for f in $M/src/math/x86_64/*.c; do case $f in */fma.c|*/fmaf.c) ;; *) cp $f $L/musl/src/math/ ;; esac; done
# the floating point environment: x86_64 has it in assembler, in place of the generic fenv.c
take fenv __flt_rounds fegetexceptflag feholdexcept fesetexceptflag fesetround feupdateenv
cp $M/src/fenv/x86_64/fenv.s $L/musl/src/fenv/
take errno strerror
take locale c_locale __lctrans
take multibyte internal
cp $M/src/errno/__strerror.h $L/musl/src/errno/
take prng rand rand_r

# files (what reads, writes and opens is in youos/: musl's own calls Linux)
take stdio ofl_add fclose fread fseek ftell rewind fgetpos fsetpos fgets getdelim getline ungetc __fmodeflags fscanf scanf vscanf
take temp mkstemp mkostemps __randname
# time (the time zone is YouOS's: youos/time.c in place of __tz.c)
take time __secs_to_tm __tm_to_secs __year_to_secs __month_to_secs gmtime gmtime_r localtime localtime_r mktime timegm strftime asctime asctime_r ctime ctime_r difftime
cp $M/src/time/time_impl.h $L/musl/src/time/
take locale langinfo
# character sets. 1.2.4 has CVE-2025-26519 (writes outside the output buffer): musl's own two patches, as Debian ships them
take locale iconv iconv_close
cp $M/src/locale/big5.h $M/src/locale/codepages.h $M/src/locale/gb18030.h $M/src/locale/hkscs.h $M/src/locale/jis0208.h \
   $M/src/locale/ksc.h $M/src/locale/legacychars.h $M/src/locale/revjis.h $L/musl/src/locale/
for p in tools/musl-patches/CVE-2025-26519-*.patch; do patch -s -d $L/musl -p1 --no-backup-if-mismatch < $p; done
# addresses in text and byte order (sockets and names are in youos/socket.c)
take network htonl htons ntohl ntohs inet_addr inet_aton inet_ntoa inet_ntop inet_pton gai_strerror
