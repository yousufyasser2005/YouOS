/* ═══ IMAGE VIEWER (PNG/JPEG) ═══════════════════════════════════════
 * Single active image buffer, like WAV's single active playback —
 * a full RGBA buffer is large (~3MB at the max supported size), so
 * per-window copies for all 12 possible windows would be prohibitive.
 * Opening a new image reuses the existing viewer window if one's
 * already open, rather than creating a second one. Format (PNG vs
 * JPEG) is picked by file extension in open_imgview(); both decoders
 * write into the same img_rgba/img_scratch buffers and share this
 * one draw routine, since draw_imgview_content() only cares about
 * RGBA pixels + dimensions, not where they came from. */
static u8  img_file_buf[2*1024*1024]; /* raw file bytes, read whole */
static u8  img_rgba[PNG_MAX_W*PNG_MAX_H*4];
/* Sized for whichever decoder needs more: JPEG's chroma-upsampling
 * scratch (JPEG_SCRATCH_BYTES, ~3.75MB worst case) exceeds PNG's
 * inflate scratch (~3.00MB) at these same PNG_MAX_W/H==JPEG_MAX_W/H
 * dimensions, so this sizes to the larger of the two. */
static u8  img_scratch[JPEG_SCRATCH_BYTES > (PNG_MAX_W*PNG_MAX_H*4+PNG_MAX_H) ? JPEG_SCRATCH_BYTES : (PNG_MAX_W*PNG_MAX_H*4+PNG_MAX_H)];
static u32 imgview_w=0, imgview_h=0;

static void open_imgview(const char*path, const char*shortname){
    u64 fd=sys_open(path,0);
    if((s64)fd<0){tprint("IMG: open failed");return;}
    u32 got=0;
    for(;;){
        if(got>=sizeof(img_file_buf))break;
        u64 want=sizeof(img_file_buf)-got;
        s64 r=sys_fread(fd,img_file_buf+got,want);
        if(r<=0)break;
        got+=(u32)r;
    }
    sys_close(fd);
    if(got==0){tprint("IMG: read failed, no data");return;}

    int nl=slen(shortname);
    int is_jpeg=(nl>4&&shortname[nl-4]=='.'&&shortname[nl-3]=='j'&&shortname[nl-2]=='p'&&shortname[nl-1]=='g')
              ||(nl>5&&shortname[nl-5]=='.'&&shortname[nl-4]=='j'&&shortname[nl-3]=='p'&&shortname[nl-2]=='e'&&shortname[nl-1]=='g');

    u32 iw=0,ih=0; u8 ierr=0; const char* errmsg=0;
    if(is_jpeg){
        jpeg_info_t info=jpeg_decode(img_file_buf,got,img_rgba,img_scratch,sizeof(img_scratch));
        iw=info.width; ih=info.height; ierr=info.error;
        if(ierr!=JPEG_OK) errmsg=jpeg_error_str(ierr);
    } else {
        png_info_t info=png_decode(img_file_buf,got,img_rgba,img_scratch,sizeof(img_scratch));
        iw=info.width; ih=info.height; ierr=info.error;
        if(ierr!=PNG_OK) errmsg=png_error_str(ierr);
    }
    if(errmsg){
        char eb[80];int ei=0;
        const char*p1="IMG: ";int j=0;while(p1[j])eb[ei++]=p1[j++];
        j=0;while(errmsg[j]&&ei<78)eb[ei++]=errmsg[j++];
        eb[ei]=0;tprint(eb);
        return;
    }

    imgview_w=iw; imgview_h=ih;
    media_kind=1;

    /* Window size = image size, clamped to fit the screen with room
     * for the titlebar/margins. Larger images display cropped
     * top-left for now — real scrolling not implemented in this
     * first version, matching "get it working, iterate later". */
    int max_w=(int)FB_W-60, max_h=(int)FB_H-TITLEBAR_H-60;
    int ww=(int)imgview_w<max_w?(int)imgview_w:max_w;
    int wh=(int)imgview_h+TITLEBAR_H<max_h?(int)imgview_h+TITLEBAR_H:max_h;

    if(media_win>=0 && media_win<win_count && wins[media_win].visible){
        wins[media_win].w=ww; wins[media_win].h=wh;
        wins[media_win].minimized=0;
        focused=media_win;
    } else {
        int i=wm_new(WIN_MEDIAPLAYER,180,90,ww,wh,"Media Player",PURPLE);
        if(i<0){tprint("PNG: too many windows open");return;}
        media_win=i;
    }
    int j=0;while(shortname[j]&&j<39){wins[media_win].title[j]=shortname[j];j++;}
    wins[media_win].title[j]=0;
    media_ok=1;
}

static void draw_imgview_content(int wi){
    Win*w=&wins[wi];
    int x=w->x,y=w->y+TITLEBAR_H,cw=w->w,ch=w->h-TITLEBAR_H;
    rect(x,y,cw,ch,0x0D1117);
    u32 drawn_w=(u32)cw<imgview_w?(u32)cw:imgview_w;
    u32 drawn_h=(u32)ch<imgview_h?(u32)ch:imgview_h;
    for(u32 iy=0;iy<drawn_h;iy++){
        const u8* row=img_rgba+(u64)iy*imgview_w*4;
        for(u32 ix=0;ix<drawn_w;ix++){
            const u8* p=row+ix*4;
            u32 color=((u32)p[0]<<16)|((u32)p[1]<<8)|(u32)p[2]; /* alpha ignored, no blending yet */
            px(x+(int)ix,y+(int)iy,color);
        }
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
static int vid_has_audio=0; /* true only if THIS clip has an embedded
                              * audio track AND sys_play_stream()
                              * succeeded — audio-sync mode: frame
                              * timing derives from actual audio
                              * position, no pause (see comments in
                              * draw_videoplayer_content). */

static void open_videoplayer(const char*path, const char*shortname){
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

    /* Audio-sync mode: start playback via the same sys_play_stream()
     * play_wav_file() already relies on (proven reliable), then drive
     * video frame timing off the actual played-sample position
     * instead of sys_ticks(). No pause for these clips — see the
     * comment on vid_has_audio. If audio fails to start (e.g. clip
     * somehow exceeds the AC97 cap despite mkmjpeg.py's pack-time
     * check, or no AC97 hardware), falls back to silent tick-based
     * playback rather than failing to open the clip at all. */
    vid_has_audio=0;
    if(vid_info.audio_sample_rate>0 && vid_info.audio_sample_count>0){
        int prc=sys_play_stream((const short*)vid_info.audio_data,
                                 vid_info.audio_sample_count,
                                 vid_info.audio_sample_rate,1);
        if(prc==0) vid_has_audio=1;
        else tprint("VID: audio start failed, playing silently");
    }
}

static void draw_videoplayer_content(int wi){
    Win*w=&wins[wi];
    int x=w->x,y=w->y+TITLEBAR_H,cw=w->w,ch=w->h-TITLEBAR_H;
    rect(x,y,cw,ch,0x0D1117);

    /* Two pacing modes. Clips with an embedded audio track derive the
     * target frame directly from actual audio playback position
     * (sys_stream_played_samples() — a read-only AC97 register query,
     * see mjpeg_frame_for_played_samples()), so video can't drift
     * relative to audio the way two independent clocks could. These
     * play start-to-finish with no pause: pausing would mean pausing
     * AC97 mid-stream, which caused a real hang and then real audio
     * data loss in two separate attempts, and was deliberately
     * dropped from scope rather than kept fragile. Silent clips keep
     * the original tick-based pacing, with looping (elapsed_ms modulo
     * total duration) and pause freezing elapsed-time accounting
     * (vid_start_tick shifts forward by the paused duration on
     * resume, so resuming doesn't jump ahead) exactly as before. */
    u32 frame_idx;
    if(vid_has_audio){
        frame_idx=mjpeg_frame_for_played_samples(&vid_info,sys_stream_played_samples());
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

    /* play/pause button: only for clips without audio-sync (see
     * comment above). Rect must match the click-handling check near
     * the rbtn_down FM context-menu block exactly — same manual
     * draw/click coordinate duplication the File Manager's Reload/Up
     * buttons already use. */
    if(!vid_has_audio){
        int bx=x+6,by=y+ch-26,bw=52,bh=20;
        int bhov=in_box(mouse_x,mouse_y,bx,by,bw,bh);
        rect(bx,by,bw,bh,bhov?0x21262D:0x161B22);outline(bx,by,bw,bh,BORDER);
        text(bx+4,by+2,vid_paused?"Play":"Pause",bhov?TEXT:DIM,bhov?0x21262D:0x161B22);
    }
}

/* Audio has no visual content, just a filename and a status line, plus
 * a decorative "now playing" bar animation — NOT audio-reactive (no
 * easy access to sample amplitudes from userspace here), purely a
 * pleasant idle animation confirming the window is alive, same spirit
 * as most "now playing" UI conventions where visualizers are often
 * decorative anyway. */
static void draw_media_audio_content(int wi){
    Win*w=&wins[wi];
    int x=w->x,y=w->y+TITLEBAR_H,cw=w->w,ch=w->h-TITLEBAR_H;
    rect(x,y,cw,ch,0x0D1117);

    text(x+16,y+16,media_filename,TEXT,0x0D1117);
    const char*status=wav_playing?"Playing...":"Finished";
    text(x+16,y+36,status,wav_playing?cfg_accent:DIM,0x0D1117);

    if(wav_playing){
        int bars=12,bw2=8,gap=6;
        int base_x=x+16,base_y=y+ch-24;
        for(int b=0;b<bars&&base_x+b*(bw2+gap)+bw2<x+cw;b++){
            int h=6+(int)((sys_ticks()/3+(u64)b*5)%18);
            rect(base_x+b*(bw2+gap),base_y-h,bw2,h,cfg_accent);
        }
    }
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
    int is_wav=fmv_pstreq(ext,"wav"),is_png=fmv_pstreq(ext,"png"),is_jpeg=fmv_pstreq(ext,"jpg")||fmv_pstreq(ext,"jpeg"),is_ymjp=fmv_pstreq(ext,"ymjp");
    unsigned tp0=tprint_total;u64 t0=sys_ticks();media_ok=0;
    if(is_wav) play_wav_file(path,shortname);
    else if(is_png||is_jpeg) open_imgview(path,shortname);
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

