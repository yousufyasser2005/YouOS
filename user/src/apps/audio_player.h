/*
 * The media player's sound side: WAV, FLAC and MP3 through the audio stream
 * (media/audio_src.h -> audio_write). Included by media_playback.h.
 *
 * The file is read into memory a piece per frame while it already plays, so a
 * long song starts at once and a slow disk is only waited for when the decoder
 * catches up. Each frame the stream is topped up (it holds about 1.3 s).
 */
#include <stddef.h>
#include "../media/audio_src.h"

void* malloc(size_t n);
void  free(void* p);

#define AP_MAX_FILE   (64u*1024*1024)
#define AP_LOAD_STEP  (128u*1024)          /* read ahead per frame */
#define AP_PER_FRAME  48000u               /* values decoded per frame at most: 0.5 s */
#define AP_OUT        4096u

static struct {
    u8* file; u32 size, loaded, at;
    s64 fd;
    audio_src_t* src;
    short out[AP_OUT]; u32 out_len, out_at;
    u32 written;                           /* values handed to the stream */
    int paused, drained;
} ap = { .fd = -1 };

static void ap_load(u32 upto){
    if(upto>ap.size)upto=ap.size;
    while(ap.fd>=0&&ap.loaded<upto){
        s64 n=sys_fread((u64)ap.fd,ap.file+ap.loaded,(u64)(upto-ap.loaded));
        if(n<=0){ap.size=ap.loaded;break;}
        ap.loaded+=(u32)n;
    }
    if(ap.fd>=0&&ap.loaded>=ap.size){sys_close((u64)ap.fd);ap.fd=-1;}
}
static long ap_read(void*ctx,u8*buf,u32 cap){
    (void)ctx;
    if(ap.at+cap>ap.loaded)ap_load(ap.at+cap);
    u32 n=ap.loaded-ap.at;if(n>cap)n=cap;
    for(u32 i=0;i<n;i++)buf[i]=ap.file[ap.at+i];
    ap.at+=n;
    return (long)n;
}

/* Stop the sound and give the memory back. */
static void ap_close(void){
    if(!ap.file)return;
    audio_stop();
    if(ap.fd>=0)sys_close((u64)ap.fd);
    ap.fd=-1;
    free(ap.file);free(ap.src);ap.file=0;ap.src=0;
    wav_playing=0;
}

/* Decode from the start of the loaded file. 0, or why not. */
static const char* ap_begin(void){
    audio_stop();
    ap.at=0;ap.out_len=ap.out_at=ap.written=0;ap.paused=ap.drained=0;
    const char*why=audio_src_open(ap.src,ap_read,0,ap.size);
    if(!why){wav_playing=1;wav_channels=ap.src->channels;wav_sample_rate=ap.src->rate;wav_samples_total=0;}
    return why;
}

static void ap_pump(void){
    if(!wav_playing||ap.paused)return;
    u32 decoded=0;
    for(;;){
        if(ap.out_at==ap.out_len){
            if(ap.drained||decoded>=AP_PER_FRAME)break;
            long n=audio_src_read(ap.src,ap.out,AP_OUT);
            if(n<=0){ap.drained=1;if(n<0)tprint("AUDIO: the file is damaged, stopped early");break;}
            ap.out_at=0;ap.out_len=(u32)n;decoded+=(u32)n;
        }
        int k=audio_write(ap.out+ap.out_at,ap.out_len-ap.out_at);
        if(k<=0)break;                     /* full (or the card is taken): next frame */
        ap.out_at+=(u32)k;ap.written+=(u32)k;
    }
    if(ap.drained&&ap.out_at==ap.out_len&&audio_played()>=ap.written)wav_playing=0;
}

/* Open a sound file and start playing it. 0, or why not. */
static const char* ap_open(const char*path){
    s64 fd=(s64)sys_open(path,0);
    if(fd<0)return "could not open the file";
    s64 size=(s64)sys_fsize((u64)fd);
    if(size<=0||size>(s64)AP_MAX_FILE){sys_close((u64)fd);return size>0?"file is larger than 64 MiB":"file is empty or unreadable";}
    ap_close();                            /* only now: a file that cannot be read leaves the song playing */
    ap.file=(u8*)malloc((size_t)size);
    ap.src=(audio_src_t*)malloc(sizeof(audio_src_t));
    ap.fd=fd;ap.size=(u32)size;ap.loaded=0;
    if(!ap.file||!ap.src){
        sys_close((u64)fd);ap.fd=-1;free(ap.file);free(ap.src);ap.file=0;ap.src=0;
        return "not enough memory";
    }
    const char*why=ap_begin();
    if(!why){
        /* the first write tells whether there is a sound card to use */
        long n=audio_src_read(ap.src,ap.out,AP_OUT);
        if(n<=0)why="no sound in this file";
        else{
            ap.out_len=(u32)n;
            int k=audio_write(ap.out,ap.out_len);
            if(k<0)why="no sound card, or another program is playing";
            else{ap.out_at=ap.written=(u32)k;ap_pump();}
        }
    }
    if(why)ap_close();
    return why;
}

static void ap_toggle(void){
    if(!ap.file)return;
    if(!wav_playing){if(!ap_begin())ap_pump();return;}     /* finished: again from the start */
    ap.paused=!ap.paused;
    audio_pause(ap.paused);
}

/* The Play / Pause button, relative to the window's content. */
#define AP_BTN_X 16
#define AP_BTN_W 72
#define AP_BTN_H 24
#define AP_BTN_UP 36                       /* from the bottom */
