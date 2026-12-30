/* ═══ IMAGE VIEWER (PNG/JPEG) ═══════════════════════════════════════
 * One picture at a time; opening another reuses the viewer window. Loading
 * (media/imgload.h) sizes its memory to the picture, up to 4096x3072, and
 * keeps only a copy shrunk to fit the screen. The window shows it fitted and
 * centred. */
#include "../media/imgload.h"

#define IMG_MAX_FILE (16*1024*1024)
static imgload_t imgview;          /* the fitted picture now shown */
static imganim_t imganim;          /* running while an animated GIF is shown */
static u64 imganim_due;            /* tick of the next frame */

static void imgview_wait(u32 ms){u64 t=ms/10;if(t<2)t=2;imganim_due=sys_ticks()+t;}
/* Called every frame by wav_poll(). A closed or re-used window ends the animation. */
static void imgview_tick(void){
    if(!img_anim_running(&imganim))return;
    if(media_kind!=1||media_win<0||media_win>=win_count||!wins[media_win].visible){img_anim_close(&imganim);return;}
    if(wins[media_win].minimized||sys_ticks()<imganim_due)return;
    u32 ms=img_anim_step(&imganim,&imgview);
    if(ms)imgview_wait(ms);
}

/* open_media_player() turns the last line printed here into the notification. */
static void img_say(const char*why){
    char m[80];int p=0;
    const char*q="IMG: ";while(*q)m[p++]=*q++;
    while(*why&&p<79)m[p++]=*why++;
    m[p]=0;tprint(m);
}

static void open_imgview(const char*path, const char*shortname){
    s64 fd=(s64)sys_open(path,0);
    if(fd<0){img_say("open failed");return;}
    s64 size=(s64)sys_fsize(fd);
    if(size<=0||size>IMG_MAX_FILE){sys_close(fd);img_say(size>0?"file is larger than 16 MiB":"read failed, no data");return;}
    u8*file=(u8*)malloc((size_t)size+1);
    if(!file){sys_close(fd);img_say("not enough memory");return;}
    u32 got=0;
    while(got<=(u32)size){                          /* to the end: a file still growing shows up */
        s64 r=sys_fread(fd,file+got,(u64)(size+1-got));
        if(r<=0)break;
        got+=(u32)r;
    }
    sys_close(fd);

    int max_w=(int)FB_W-60, max_h=(int)FB_H-TITLEBAR_H-60;
    imgload_t im;
    const char*why=got==(u32)size?img_load(file,got,(u32)max_w,(u32)max_h,&im):"read failed";
    if(why){free(file);img_say(why);return;}
    img_anim_close(&imganim);
    free(imgview.px);imgview=im;
    media_kind=1;

    int ww=(int)im.w<240?240:(int)im.w;
    int wh=((int)im.h<160?160:(int)im.h)+TITLEBAR_H;

    if(media_win>=0 && media_win<win_count && wins[media_win].visible){
        wins[media_win].w=ww; wins[media_win].h=wh;
        wins[media_win].minimized=0;
        focused=media_win;
    } else {
        int i=wm_new(WIN_MEDIAPLAYER,180,90,ww,wh,"Media Player",PURPLE);
        if(i<0){free(file);img_say("too many windows open");return;}
        media_win=i;
    }
    /* a large picture would hang off the screen at the usual position */
    if(wins[media_win].x+ww>(int)FB_W)wins[media_win].x=((int)FB_W-ww)/2;
    if(wins[media_win].y+wh>(int)FB_H)wins[media_win].y=((int)FB_H-wh)/2;
    u8_copy(wins[media_win].title,31,shortname,30);
    media_ok=1;
    u32 ms=img_anim_open(&imganim,file,got,&imgview);        /* frees the file unless it animates */
    if(ms)imgview_wait(ms);
}

static void draw_imgview_content(int wi){
    Win*w=&wins[wi];
    int x=w->x,y=w->y+TITLEBAR_H,cw=w->w,ch=w->h-TITLEBAR_H;
    rect(x,y,cw,ch,IMG_BACKGROUND);
    if(!imgview.px||cw<=0||ch<=0)return;
    u32 dw,dh;img_fit(imgview.w,imgview.h,(u32)cw,(u32)ch,&dw,&dh);
    int ox=x+(cw-(int)dw)/2,oy=y+(ch-(int)dh)/2;
    for(u32 iy=0;iy<dh;iy++){
        const u32*row=imgview.px+(u64)(iy*(u64)imgview.h/dh)*imgview.w;
        for(u32 ix=0;ix<dw;ix++)px(ox+(int)ix,oy+(int)iy,row[(u64)ix*imgview.w/dw]);
    }
}

/* ═══ VIDEO PLAYER (Motion JPEG / .ymjp) ═══════════════════════════
 * Same "single active buffer" pattern as the image viewer and WAV
 * playback — one video plays at a time, reusing fixed static buffers
 * rather than per-window allocation. Playback is ordinary userspace
 * polling of sys_ticks() (100Hz PIT, confirmed in kernel_main.c, so
 * 10ms/tick) from draw_videoplayer_content(), called every redraw —
 * no IRQ hook needed, unlike WAV's sample-accurate AC97 feed, since
 * ~10ms of video-frame jitter is imperceptible where audio glitches
 * are not.
 *
 * No sys_fseek/sys_lseek syscall exists (checked) — only sequential
 * sys_open/sys_fread/sys_close — so, like the image viewer, this
 * reads the whole file into a static buffer up front rather than
 * streaming frames from disk. 16MB gives generous headroom (at the
 * test clip's ~100KB/s, that's well over two minutes of video) while
 * staying small next to the 249MB free RAM confirmed at boot.
 *
 * Decoding happens at most once per *target frame index* change, not
 * once per redraw tick — draw_videoplayer_content() compares against
 * vid_last_decoded_frame and skips the (relatively expensive, ~2-3ms)
 * JPEG decode entirely on ticks where the same frame is still showing.
 * At the end of the clip, playback holds on the last frame rather than
 * looping (mjpeg_frame_for_elapsed() clamps) — real loop/replay control
 * is a later iteration, same spirit as "no scrolling yet" on images. */
static u8  vid_file_buf[16*1024*1024]; /* raw .ymjp bytes, read whole */
static u8  vid_rgba[JPEG_MAX_W*JPEG_MAX_H*4];
static u8  vid_scratch[JPEG_SCRATCH_BYTES]; /* separate from img_scratch:
                                              * an image viewer and video
                                              * player window can be open
                                              * and visible simultaneously */
static mjpeg_info_t vid_info;
static u64 vid_start_tick=0;
static u32 vid_last_decoded_frame=0xFFFFFFFFu; /* sentinel: nothing decoded yet */
static int vid_paused=0;
static u64 vid_pause_tick=0; /* tick value when paused; only meaningful while vid_paused */
static int vid_has_audio=0;   /* this clip has sound and the stream took it: the pictures follow the sound */

/*
 * The clip's mono sound, converted to the stream's 48 kHz stereo and written a
 * piece per frame. Counts are output frames (48000 = one second).
 */
static struct {
    u32 total;                 /* frames in the whole clip */
    u32 base;                  /* where the stream's position 0 is */
    u32 next;                  /* the next frame to write */
    u32 heard;                 /* audio_played() when last asked */
} va;

static u32 vid_pos(void){ return va.base+audio_played()/2; }
static int vid_finished(void){ return va.next>=va.total&&vid_pos()>=va.total; }

/* Returns 0 if the stream will not take sound. */
static int vid_feed(void){
    static short out[4096];
    u32 heard=audio_played()/2;
    if(heard<va.heard){                            /* something else stopped the stream: go on from where we were */
        va.base+=va.heard;va.next=va.base;heard=0;
    }
    va.heard=heard;
    const u8*p=vid_info.audio_data;u32 rate=vid_info.audio_sample_rate,n=vid_info.audio_sample_count;
    while(va.next<va.total){
        u32 frames=va.total-va.next;if(frames>2048)frames=2048;
        for(u32 i=0;i<frames;i++){
            u64 t=(u64)(va.next+i)*rate;
            u32 k=(u32)(t/48000u),frac=(u32)(t%48000u);
            u32 k2=k+1<n?k+1:k;
            int a=(short)(p[2*k]|(p[2*k+1]<<8)),b=(short)(p[2*k2]|(p[2*k2+1]<<8));
            out[2*i]=out[2*i+1]=(short)(a+(int)((s64)(b-a)*frac/48000));
        }
        int took=audio_write(out,frames*2);
        if(took<0)return 0;
        va.next+=(u32)took/2;
        if((u32)took<frames*2)break;               /* full: the rest next frame */
    }
    return 1;
}

static int vid_start_sound(u32 from){
    audio_stop();
    va.base=va.next=from;va.heard=0;
    return vid_feed();
}

static void vid_stop_sound(void){
    if(vid_has_audio)audio_stop();
    vid_has_audio=0;
}

/* The Play / Pause button of a clip with sound. */
static void vid_toggle(void){
    if(vid_finished()){vid_paused=0;vid_start_sound(0);return;}
    vid_paused=!vid_paused;
    audio_pause(vid_paused);
}

/* Once a frame, from wav_poll(). */
static void vid_tick(int click){
    if(!vid_has_audio)return;
    if(media_kind!=2||media_win<0||media_win>=win_count||!wins[media_win].visible){
        if(!ap.file)audio_stop();                  /* a song that took over keeps the stream */
        vid_has_audio=0;return;
    }
    Win*w=&wins[media_win];
    if(click&&focused==media_win&&!w->minimized&&in_box(mouse_x,mouse_y,w->x+6,w->y+w->h-26,52,20))vid_toggle();
    if(!vid_paused)vid_feed();
}

static void open_videoplayer(const char*path, const char*shortname){
    vid_stop_sound();                       /* the old clip's buffer is about to be overwritten */
    ap_close();   /* now, not on the next frame: stopping the music later would cut the video's own sound */
    u64 fd=sys_open(path,0);
    if((s64)fd<0){tprint("VID: open failed");return;}
    u32 got=0;
    for(;;){
        if(got>=sizeof(vid_file_buf))break;
        u64 want=sizeof(vid_file_buf)-got;
        s64 r=sys_fread(fd,vid_file_buf+got,want);
        if(r<=0)break;
        got+=(u32)r;
    }
    sys_close(fd);
    if(got==0){tprint("VID: read failed, no data");return;}

    u8 rc=mjpeg_open(vid_file_buf,got,&vid_info);
    if(rc!=MJPEG_OK){
        char eb[80];int ei=0;
        const char*p1="VID: ";int j=0;while(p1[j])eb[ei++]=p1[j++];
        const char*em=mjpeg_error_str(rc);
        j=0;while(em[j]&&ei<78)eb[ei++]=em[j++];
        eb[ei]=0;tprint(eb);
        return;
    }
    if(vid_info.width==0||vid_info.height==0||vid_info.frame_count==0||
       vid_info.width>JPEG_MAX_W||vid_info.height>JPEG_MAX_H){
        tprint("VID: invalid or empty clip");
        return;
    }

    media_kind=2;
    int max_w=(int)FB_W-60, max_h=(int)FB_H-TITLEBAR_H-60;
    int ww=(int)vid_info.width<max_w?(int)vid_info.width:max_w;
    int wh=(int)vid_info.height+TITLEBAR_H<max_h?(int)vid_info.height+TITLEBAR_H:max_h;

    if(media_win>=0 && media_win<win_count && wins[media_win].visible){
        wins[media_win].w=ww; wins[media_win].h=wh;
        wins[media_win].minimized=0;
        focused=media_win;
    } else {
        int i=wm_new(WIN_MEDIAPLAYER,180,90,ww,wh,"Media Player",PURPLE);
        if(i<0){tprint("VID: too many windows open");return;}
        media_win=i;
    }
    int j=0;while(shortname[j]&&j<39){wins[media_win].title[j]=shortname[j];j++;}
    wins[media_win].title[j]=0;
    media_ok=1;

    vid_start_tick=sys_ticks();
    vid_last_decoded_frame=0xFFFFFFFFu; /* force first-frame decode below */
    vid_paused=0;

    /* With sound the pictures follow what has been heard. Without a card, or with another program playing,
     * the clip plays silently, timed by the clock. */
    vid_has_audio=0;
    u32 rate=vid_info.audio_sample_rate;
    if(rate>=4000&&rate<=192000&&vid_info.audio_sample_count>0){
        va.total=(u32)((u64)vid_info.audio_sample_count*48000u/rate);
        if(vid_start_sound(0))vid_has_audio=1;
        else tprint("VID: no sound card, or another program is playing");
    }
}

static void draw_videoplayer_content(int wi){
    Win*w=&wins[wi];
    int x=w->x,y=w->y+TITLEBAR_H,cw=w->w,ch=w->h-TITLEBAR_H;
    rect(x,y,cw,ch,0x0D1117);

    /* A clip with sound shows the picture that belongs to what has been heard. A silent one is timed by the
     * clock, loops, and pauses by moving its start time (the click for that is handled in desktop.c). */
    u32 frame_idx;
    if(vid_has_audio){
        frame_idx=mjpeg_frame_for_elapsed(&vid_info,vid_pos()/48);
    } else if(!vid_paused){
        u64 now=sys_ticks();
        u32 elapsed_ms=(u32)((now-vid_start_tick)*10); /* 100Hz PIT -> 10ms/tick */
        u32 total_ms=vid_info.frame_count*vid_info.frame_duration_ms;
        if(total_ms>0) elapsed_ms%=total_ms;
        frame_idx=mjpeg_frame_for_elapsed(&vid_info,elapsed_ms);
    } else {
        frame_idx=vid_last_decoded_frame; /* paused: keep showing current frame */
    }

    if(frame_idx!=vid_last_decoded_frame){
        u32 flen;
        const u8* fdata=mjpeg_get_frame(&vid_info,frame_idx,&flen);
        if(fdata){
            jpeg_info_t jinfo=jpeg_decode(fdata,flen,vid_rgba,vid_scratch,sizeof(vid_scratch));
            if(jinfo.error==JPEG_OK) vid_last_decoded_frame=frame_idx;
        }
    }

    u32 drawn_w=(u32)cw<vid_info.width?(u32)cw:vid_info.width;
    u32 drawn_h=(u32)ch<vid_info.height?(u32)ch:vid_info.height;
    for(u32 iy=0;iy<drawn_h;iy++){
        const u8* row=vid_rgba+(u64)iy*vid_info.width*4;
        for(u32 ix=0;ix<drawn_w;ix++){
            const u8* p=row+ix*4;
            u32 color=((u32)p[0]<<16)|((u32)p[1]<<8)|(u32)p[2];
            px(x+(int)ix,y+(int)iy,color);
        }
    }

    /* Same rectangle in vid_tick() (with sound) and in desktop.c (silent). */
    int bx=x+6,by=y+ch-26,bw=52,bh=20;
    int bhov=in_box(mouse_x,mouse_y,bx,by,bw,bh);
    rect(bx,by,bw,bh,bhov?0x21262D:0x161B22);outline(bx,by,bw,bh,BORDER);
    text(bx+4,by+2,vid_has_audio&&vid_finished()?"Replay":vid_paused?"Play":"Pause",bhov?TEXT:DIM,bhov?0x21262D:0x161B22);
}

/* A sound: its name, where it is, and Play / Pause. The position is what has been heard. */
static int ap_put_time(char*o,int p,u32 ms){
    u32 sec=ms/1000;
    p=fmz_put_u64(o,p,sec/60);o[p++]=':';o[p++]=(char)('0'+sec%60/10);o[p++]=(char)('0'+sec%10);
    return p;
}
/* Keys for the media window (desktop.c sends them while it has the focus): Space plays and pauses; for a song,
 * Left / Right jump 5 seconds and Up / Down change the volume. */
#define HAVE_MEDIA_KEY
static void media_key(int ch,int shift,int ctrl){
    (void)shift;
    if(ctrl||!media_ok)return;
    if(media_kind==2){if(ch==' '&&vid_has_audio)vid_toggle();return;}
    if(media_kind!=3||!ap.file)return;
    if(ch==' ')ap_toggle();
    else if((ch==1003||ch==1004)&&ap.src->length_ms){
        u32 t=ap_time();
        ap_seek(ch==1004?t+5000:t>5000?t-5000:0);
    }else if(ch==1001||ch==1002){
        int v=audio_volume(-1);
        if(v>=0){v+=ch==1001?5:-5;audio_volume(v<0?0:v>100?100:v);}
    }
}

static void draw_media_audio_content(int wi){
    Win*w=&wins[wi];
    int x=w->x,y=w->y+TITLEBAR_H,cw=w->w,ch=w->h-TITLEBAR_H;
    rect(x,y,cw,ch,0x0D1117);
    text(x+16,y+16,media_filename,TEXT,0x0D1117);
    if(!ap.src)return;
    const char*status=!wav_playing?"Finished":ap.paused?"Paused":"Playing...";
    text(x+16,y+36,status,wav_playing?cfg_accent:DIM,0x0D1117);

    u32 len=ap.src->length_ms,ms=ap.drag==1?ap.drag_ms:ap_time();
    int bx=w->x+AP_BAR_X,bw=cw-2*AP_BAR_X,by=y+AP_BAR_Y;
    rect(bx,by,bw,AP_BAR_H,0x21262D);
    if(len){
        int at=(int)((u64)ms*(u64)bw/len);
        rect(bx,by,at,AP_BAR_H,cfg_accent);
        rect(bx+at-2,by-3,5,AP_BAR_H+6,TEXT);          /* the handle: it can be dragged */
    }
    char t[40];int p=ap_put_time(t,0,ms);
    if(len){t[p++]=' ';t[p++]='/';t[p++]=' ';p=ap_put_time(t,p,len);}
    t[p]=0;text(x+16,y+76,t,DIM,0x0D1117);

    int vol=audio_volume(-1);
    int vx=w->x+AP_VOL_X,vw=cw-AP_VOL_X-AP_VOL_RIGHT,vy=w->y+w->h-AP_BTN_UP;
    if(vol>=0&&vw>0){
        text(vx-60,vy+4,"Volume",DIM,0x0D1117);
        rect(vx,vy+9,vw,AP_BAR_H,0x21262D);
        int at=vol*vw/100;
        rect(vx,vy+9,at,AP_BAR_H,cfg_accent);
        rect(vx+at-2,vy+6,5,AP_BAR_H+6,TEXT);
        char n[8];int q=(int)fmz_put_u64(n,0,(u64)vol);n[q++]='%';n[q]=0;
        text(vx+vw+10,vy+4,n,DIM,0x0D1117);
    }

    int kx=w->x+AP_BTN_X,ky=w->y+w->h-AP_BTN_UP;
    int hov=in_box(mouse_x,mouse_y,kx,ky,AP_BTN_W,AP_BTN_H);
    rect(kx,ky,AP_BTN_W,AP_BTN_H,hov?0x21262D:0x161B22);outline(kx,ky,AP_BTN_W,AP_BTN_H,BORDER);
    text(kx+12,ky+4,!wav_playing?"Replay":ap.paused?"Play":"Pause",TEXT,hov?0x21262D:0x161B22);
}

static void draw_mediaplayer_content(int wi){
    if(media_kind==1) draw_imgview_content(wi);
    else if(media_kind==2) draw_videoplayer_content(wi);
    else if(media_kind==3) draw_media_audio_content(wi);
}

/* Single entry point for all media types — File Manager calls this
 * once instead of branching on extension itself and calling three+
 * different functions; the extension check lives here now. */
/* Opens a picture, a sound or a video. Matching ignores case (PHOTO.JPG opens like photo.jpg, as the File Manager's own
 * icons assume). Every attempt is timed and written to the serial log; when nothing opened, a notification says why --
 * the loaders' own messages go to the built-in terminal, which may not even be open, so a failure used to be silent. */
static void open_media_player(const char*path, const char*shortname){
    char ext[LIB_EXT_MAX+1];lib_extension(shortname,ext);
    int is_wav=fmv_pstreq(ext,"wav")||fmv_pstreq(ext,"mp3")||fmv_pstreq(ext,"flac"),is_png=fmv_pstreq(ext,"png"),is_jpeg=fmv_pstreq(ext,"jpg")||fmv_pstreq(ext,"jpeg"),is_ymjp=fmv_pstreq(ext,"ymjp"),is_gif=fmv_pstreq(ext,"gif"),is_webp=fmv_pstreq(ext,"webp");
    unsigned tp0=tprint_total;u64 t0=sys_ticks();media_ok=0;
    if(is_wav) play_wav_file(path,shortname);
    else if(is_png||is_jpeg||is_gif||is_webp) open_imgview(path,shortname);
    else if(is_ymjp) open_videoplayer(path,shortname);
    else tprint("unrecognized file type");
    u64 ms=(sys_ticks()-t0)*10;                          /* 100 ticks per second */
    char why[128];why[0]=0;
    if(!media_ok){                                       /* the last thing the loader said is the reason */
        const char*r=tprint_total>tp0&&trow>0?tlines[trow-1]:"nothing opened";
        int k=0;while(r[k]&&k<120){why[k]=r[k];k++;}why[k]=0;
    }
    char ln[200];int p=fmz_put_str(ln,0,"[media] ");p=fmz_put_str(ln,p,shortname);
    p=fmz_put_str(ln,p,media_ok?": opened in ":": FAILED (");
    if(!media_ok){p=fmz_put_str(ln,p,why);p=fmz_put_str(ln,p,") after ");}
    p=fmz_put_u64(ln,p,ms);p=fmz_put_str(ln,p," ms\n");ln[p]=0;sys_dbglog(ln,(u64)p);
    if(!media_ok){char t[40];int q=fmz_put_str(t,0,"Cannot open ");q+=u8_copy(t+q,40-q,shortname,39);notif_add(t,why);}
}

