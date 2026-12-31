/* Unified media player: one window (WIN_MEDIAPLAYER) for images,
 * video, and audio — replaces the separate WIN_IMGVIEW/WIN_VIDEOPLAYER
 * windows and WAV's previous no-window fire-and-forget playback.
 * media_kind picks which draw_* function runs; still just one active
 * window at a time, same "single active buffer" pattern the image
 * viewer/video player/WAV playback each already used individually.
 * Declared here (before play_wav_file, the earliest user) rather than
 * near open_imgview/draw_imgview_content further down — C requires
 * file-scope declaration-before-use in this single-translation-unit,
 * no-header style. */
static int media_win=-1;
static int media_kind=0; /* 0=none, 1=image, 2=video, 3=audio */
static char media_filename[40]="";

static int  wav_playing=0;
static u32  wav_channels=0,wav_sample_rate=0;
static u32  wav_samples_total=0;

static void wav_debug_print(void){
    char l[64];int i=0;
    const char*p1="wav_playing=";int j=0;while(p1[j])l[i++]=p1[j++];
    l[i++]=wav_playing?'1':'0';
    const char*p2=" total=";j=0;while(p2[j])l[i++]=p2[j++];
    i=u32_append_dec(l,i,wav_samples_total);
    l[i]=0;tprint(l);
}
static int media_ok=0;                                /* a media loader sets this when it really opened its file */
#include "audio_player.h"
static void play_wav_file(const char*path, const char*shortname){      /* WAV, FLAC and MP3 */
    const char*why=ap_open(path);
    if(why){tprint(why);return;}
    media_kind=3;
    {
        int k=u8_copy(media_filename,40,shortname,39);
        media_filename[k]=0;
    }
    int max_w=(int)FB_W-60, max_h=(int)FB_H-TITLEBAR_H-60;
    int aww=360<max_w?360:max_w;
    int awh=150+TITLEBAR_H<max_h?150+TITLEBAR_H:max_h;
    if(media_win>=0 && media_win<win_count && wins[media_win].visible){
        wins[media_win].w=aww; wins[media_win].h=awh;
        wins[media_win].minimized=0;
        focused=media_win;
    } else {
        int i=wm_new(WIN_MEDIAPLAYER,180,90,aww,awh,"Media Player",PURPLE);
        if(i<0){ap_close();tprint("too many windows open");return;}
        media_win=i;
    }
    u8_copy(wins[media_win].title,31,shortname,30);
    media_ok=1;
}
/* Whole-file amplitude/nonzero scan — separate from the streaming
 * playback path, reads the file independently start-to-finish to
 * answer one question directly: is there real, nonzero PCM data
 * anywhere in this file, or is it silence/garbage throughout? The
 * first-8-samples dump alone can't answer this (many short UI dings
 * legitimately start with some silence). */
static void wav_scan_file(const char*path){
    u64 fd=sys_open(path,0);
    if((s64)fd<0){tprint("SCAN: open failed");return;}
    u8 riff_hdr[12];
    if(sys_fread(fd,riff_hdr,12)!=12){tprint("SCAN: bad header");sys_close(fd);return;}
    u32 data_size=0;int have_data=0;
    while(!have_data){
        u8 chdr[8];
        if(sys_fread(fd,chdr,8)!=8)break;
        u32 csize=(u32)chdr[4]|((u32)chdr[5]<<8)|((u32)chdr[6]<<16)|((u32)chdr[7]<<24);
        if(chdr[0]=='f'&&chdr[1]=='m'&&chdr[2]=='t'&&chdr[3]==' '){
            u8 skip[64];u32 rem=csize;while(rem>0){u32 c=rem>64?64:rem;sys_fread(fd,skip,c);rem-=c;}
        } else if(chdr[0]=='d'&&chdr[1]=='a'&&chdr[2]=='t'&&chdr[3]=='a'){
            data_size=csize;have_data=1;
        } else {
            u8 skip[64];u32 rem=csize;while(rem>0){u32 c=rem>64?64:rem;if(sys_fread(fd,skip,c)!=(s64)c){sys_close(fd);return;}rem-=c;}
        }
    }
    if(!have_data){tprint("SCAN: no data chunk");sys_close(fd);return;}
    u32 total_samples=data_size/2;
    u32 nonzero=0;int maxabs=0;u32 firstnz=0xFFFFFFFF;
    short buf[1024];u32 read_so_far=0;
    while(read_so_far<total_samples){
        u32 want=total_samples-read_so_far;
        if(want>1024)want=1024;
        s64 got=sys_fread(fd,buf,(u64)want*2);
        if(got<=0)break;
        u32 gs=(u32)got/2;
        for(u32 i=0;i<gs;i++){
            int v=buf[i];
            if(v!=0){
                nonzero++;
                if(firstnz==0xFFFFFFFF)firstnz=read_so_far+i;
                int av=v<0?-v:v;
                if(av>maxabs)maxabs=av;
            }
        }
        read_so_far+=gs;
    }
    sys_close(fd);
    char l[80];int li=0;
    const char*p1="SCAN: total=";int j=0;while(p1[j])l[li++]=p1[j++];
    li=u32_append_dec(l,li,total_samples);
    const char*p2=" nonzero=";j=0;while(p2[j])l[li++]=p2[j++];
    li=u32_append_dec(l,li,nonzero);
    const char*p3=" maxabs=";j=0;while(p3[j])l[li++]=p3[j++];
    li=u32_append_dec(l,li,(unsigned int)maxabs);
    l[li]=0;tprint(l);
    char l2[64];int li2=0;
    const char*p4="SCAN: first_nonzero_at=";j=0;while(p4[j])l2[li2++]=p4[j++];
    li2=u32_append_dec(l2,li2,firstnz==0xFFFFFFFF?0:firstnz);
    l2[li2]=0;tprint(l2);
}

static void imgview_tick(void);   /* media_windows.h: animated pictures share this once-a-frame call */
static void vid_tick(int click); /* media_windows.h: a video's sound and its button */
static void wav_poll(void){
    static int btn_was=0;
    int click=(mouse_btn&1)&&!btn_was;
    btn_was=mouse_btn&1;
    imgview_tick();
    vid_tick(click);
    if(!ap.file)return;
    /* closing the window, or opening a picture or video in it, ends the sound */
    if(media_kind!=3||media_win<0||media_win>=win_count||!wins[media_win].visible){ap_close();return;}
    Win*w=&wins[media_win];
    int bx=w->x+AP_BAR_X,bw=w->w-2*AP_BAR_X,by=w->y+TITLEBAR_H+AP_BAR_Y;
    int vx=w->x+AP_VOL_X,vw=w->w-AP_VOL_X-AP_VOL_RIGHT,vy=w->y+w->h-AP_BTN_UP;
    if(click&&focused==media_win&&!w->minimized){
        if(in_box(mouse_x,mouse_y,w->x+AP_BTN_X,vy,AP_BTN_W,AP_BTN_H))ap_toggle();
        else if(ap.src->length_ms&&in_box(mouse_x,mouse_y,bx,by-AP_BAR_GRAB,bw,AP_BAR_H+2*AP_BAR_GRAB))ap.drag=1;
        else if(vw>0&&in_box(mouse_x,mouse_y,vx,vy,vw+1,AP_BTN_H))ap.drag=2;
    }
    if(ap.drag==1){                        /* the jump happens when the button is let go */
        if(mouse_btn&1)ap.drag_ms=ap_along(mouse_x,bx,bw,ap.src->length_ms);
        else{ap.drag=0;ap_seek(ap.drag_ms);}
    }else if(ap.drag==2){                  /* the volume follows the mouse */
        if(mouse_btn&1)audio_volume((int)ap_along(mouse_x,vx,vw,100));
        else ap.drag=0;
    }
    ap_pump();
}

/* ---- one decoder for wallpaper and thumbnails: every picture the viewer opens, except BMP ---- */
#include "../media/imgload.h"
/* A whole picture file in memory (progressive JPEG, any PNG, GIF's first frame, lossless WebP) into dst as
 * 0x00RRGGBB, shrunk to fit max_w x max_h. Returns 0 or the reason. desktop.c may call this from wall_load(). */
__attribute__((unused)) static const char* wall_decode_any(const u8*data,u32 len,u32*dst,u32 max_w,u32 max_h,int*w,int*h){
    imgload_t im;
    const char*why=img_load(data,len,max_w,max_h,&im);
    if(why)return why;
    for(u64 i=0;i<(u64)im.w*im.h;i++)dst[i]=im.px[i];
    *w=(int)im.w;*h=(int)im.h;
    free(im.px);
    return 0;
}
