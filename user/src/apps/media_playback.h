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

static short wav_full_buf[WAV_MAX_SAMPLES];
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
static void play_wav_file(const char*path, const char*shortname){
    tprint("WAV: play_wav_file called");
    if(wav_playing){tprint("WAV: already playing, ignored");return;}
    u64 fd=sys_open(path,0);
    if((s64)fd<0){tprint("WAV: sys_open failed");return;}
    tprint("WAV: file opened OK");

    u8 riff_hdr[12];
    if(sys_fread(fd,riff_hdr,12)!=12||riff_hdr[0]!='R'||riff_hdr[1]!='I'||riff_hdr[2]!='F'||riff_hdr[3]!='F'||
       riff_hdr[8]!='W'||riff_hdr[9]!='A'||riff_hdr[10]!='V'||riff_hdr[11]!='E'){tprint("WAV: bad RIFF header");sys_close(fd);return;}

    u16 channels=0,bits_per_sample=0;u32 sample_rate=0;
    int have_fmt=0;
    u32 data_size=0;
    int have_data=0;
    while(!have_data){
        u8 chdr[8];
        if(sys_fread(fd,chdr,8)!=8)break;
        u32 csize=(u32)chdr[4]|((u32)chdr[5]<<8)|((u32)chdr[6]<<16)|((u32)chdr[7]<<24);
        if(chdr[0]=='f'&&chdr[1]=='m'&&chdr[2]=='t'&&chdr[3]==' '){
            u8 fmt[16];
            u32 to_read=csize<16?csize:16;
            if(sys_fread(fd,fmt,to_read)!=(s64)to_read){sys_close(fd);return;}
            channels=(u16)fmt[2]|((u16)fmt[3]<<8);
            sample_rate=(u32)fmt[4]|((u32)fmt[5]<<8)|((u32)fmt[6]<<16)|((u32)fmt[7]<<24);
            bits_per_sample=(u16)fmt[14]|((u16)fmt[15]<<8);
            have_fmt=1;
            if(csize>16){u8 skip[64];u32 rem=csize-16;while(rem>0){u32 c=rem>64?64:rem;sys_fread(fd,skip,c);rem-=c;}}
        } else if(chdr[0]=='d'&&chdr[1]=='a'&&chdr[2]=='t'&&chdr[3]=='a'){
            data_size=csize;have_data=1;
        } else {
            u8 skip[64];u32 rem=csize;while(rem>0){u32 c=rem>64?64:rem;if(sys_fread(fd,skip,c)!=(s64)c){sys_close(fd);return;}rem-=c;}
        }
    }
    if(!have_fmt||!have_data||bits_per_sample!=16||channels<1||channels>2){tprint("WAV: format validation failed");sys_close(fd);return;}
    {
        char fb[64];int fi=0;
        const char*fp1="WAV: channels=";int fj=0;while(fp1[fj])fb[fi++]=fp1[fj++];
        fi=u32_append_dec(fb,fi,channels);
        const char*fp2=" rate=";fj=0;while(fp2[fj])fb[fi++]=fp2[fj++];
        fi=u32_append_dec(fb,fi,sample_rate);
        fb[fi]=0;tprint(fb);
    }

    u32 total_samples=data_size/2;
    if(total_samples>WAV_MAX_SAMPLES){
        tprint("WAV: file too large for static buffer, truncating");
        total_samples=WAV_MAX_SAMPLES;
    }
    u32 read_so_far=0;
    while(read_so_far<total_samples){
        u32 want=total_samples-read_so_far;
        s64 got=sys_fread(fd,wav_full_buf+read_so_far,(u64)want*2);
        if(got<=0)break;
        read_so_far+=(u32)got/2;
    }
    sys_close(fd);
    if(read_so_far==0){tprint("WAV: read failed, no data");return;}

    tprint("WAV: whole file read, starting stream playback");
    sys_ac97_debug(6); /* reset restart-position log for this playback */
    wav_channels=(u32)channels;
    wav_sample_rate=sample_rate;
    wav_samples_total=read_so_far;
    wav_playing=1;

    /* Audio finally gets a real window, instead of the previous pure
     * fire-and-forget playback — fixed-size (not content-sized like
     * image/video) since there's no visual content, just a filename
     * and a decorative "now playing" indicator (draw_media_audio_content). */
    media_kind=3;
    {
        int k=u8_copy(media_filename,40,shortname,39);
        media_filename[k]=0;
    }
    {
        int max_w=(int)FB_W-60, max_h=(int)FB_H-TITLEBAR_H-60;
        int aww=320<max_w?320:max_w;
        int awh=140+TITLEBAR_H<max_h?140+TITLEBAR_H:max_h;
        if(media_win>=0 && media_win<win_count && wins[media_win].visible){
            wins[media_win].w=aww; wins[media_win].h=awh;
            wins[media_win].minimized=0;
            focused=media_win;
        } else {
            int i=wm_new(WIN_MEDIAPLAYER,180,90,aww,awh,"Media Player",PURPLE);
            if(i>=0) media_win=i;
        }
        if(media_win>=0){
            int j=0;while(shortname[j]&&j<39){wins[media_win].title[j]=shortname[j];j++;}
            wins[media_win].title[j]=0;
        }
    }

    if(sys_play_stream(wav_full_buf,read_so_far,sample_rate,(u32)channels)!=0){
        tprint("WAV: sys_play_stream failed");
        wav_playing=0;
    } else media_ok=1;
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
static void wav_poll(void){
    imgview_tick();
    if(!wav_playing)return;
    if(sys_stream_active())return; /* kernel is still IRQ-feeding the ring */
    wav_playing=0;
    tprint("WAV: playback finished");
    {
        unsigned int pc=sys_ac97_debug(5);
        unsigned int restarts=pc>>16, fastpath=pc&0xFFFF;
        char buf[64];int bi=0;
        const char*lbl="WAV: restarts=";int li=0;while(lbl[li])buf[bi++]=lbl[li++];
        bi=u32_append_dec(buf,bi,restarts);
        const char*lbl2=" fastpath=";li=0;while(lbl2[li])buf[bi++]=lbl2[li++];
        bi=u32_append_dec(buf,bi,fastpath);
        buf[bi]=0;
        tprint(buf);
    }
}


