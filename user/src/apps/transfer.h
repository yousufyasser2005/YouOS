/* ═══ FILE TRANSFER ═════════════════════════════════════════════════
 * Copy + Paste hands the work to the incremental job engine in fs_tree.h
 * (ft_job_*). xfer_pump() gives it a small slice of time every frame, so
 * the desktop keeps drawing, the clock keeps ticking and every other
 * window stays usable while files copy. The progress window can be
 * minimized like any other and a notification is posted when it finishes.
 * (Cut + Paste is a single rename and never needs a transfer window.) */
static int  xfer_win=-1;
static char xfer_name[40];

static int fmt_u64(char*o,u64 v){char t[24];int n=0;if(!v)t[n++]='0';while(v){t[n++]=(char)('0'+(int)(v%10));v/=10;}int k=0;while(n)o[k++]=t[--n];o[k]=0;return k;}
/* "512 B", "48.0 KB", "20.0 MB", "1.2 GB" */
static void fmt_bytes(char*o,u64 b){fmz_size(b,o);}      /* the transfer window uses the same size text (and unit choice) as the File Manager */
static void xfer_refresh_filemanagers(void){
    int sv=fm_current;
    for(int k=0;k<win_count;k++)if(wins[k].id==WIN_FILES&&wins[k].visible){fm_current=k;fm_load();}
    fm_current=sv;
}
static void xfer_hide_window(void){
    if(xfer_win<0)return;
    wins[xfer_win].visible=0;
    focused=-1;int bz=-1;
    for(int i=0;i<win_count;i++)if(wins[i].visible&&wins[i].z>bz){bz=wins[i].z;focused=i;}
}
static void xfer_notify(const char*head,const char*tail){
    char m[64];int k=0,j=0;
    while(head[j]&&k<40){m[k++]=head[j++];}
    k+=u8_copy(m+k,63-k,xfer_name,62);j=0;
    j=0;while(tail&&tail[j]&&k<62){m[k++]=tail[j++];}
    m[k]=0;
    notif_add("File transfer",m);
}
/* Start copying src -> dst (dst must not exist). 0 = started; -1 = refused,
 * with the reason in ft_err. */
static unsigned long long xfer_input_ms=0;   /* when the user last touched the mouse or keyboard */
static void xfer_open_window(const char*name,const char*title){
    u8_copy(xfer_name,40,name,39);
    int i=find_win(WIN_TRANSFER);
    int was=i>=0&&wins[i].visible;           /* between two items of a selection: no animation, no focus steal */
    if(i<0)i=wm_new(WIN_TRANSFER,(int)FB_W/2-210,(int)FB_H/2-110,420,190,title,GREEN);
    if(i>=0){
        wins[i].visible=1;wins[i].minimized=0;wins[i].w=420;wins[i].h=190;
        wins[i].min_w=420;wins[i].min_h=190;
        if(!was){wins[i].anim=ANIM_TICKS;wins[i].anim_type=1;}
        u8_copy(wins[i].title,31,title,30);
        if(!was)wm_focus(i);
    }
    xfer_win=i;
}
/* ---- background worker -------------------------------------------------------------------
 * Copies and deletes run in a separate process, `copyd` (see xfer_proto.h). ft_job below is then
 * only a MIRROR of the worker's job, refreshed from its progress messages, so the progress window
 * and notifications work as before. If the worker cannot be started, the job runs in this process
 * with the old paced engine instead. */
static int     xfer_remote=0;          /* 1 from starting a worker until it has been reaped */
static int64_t xfer_worker_pid=-1;
static int     xfer_ui_done=0;         /* the end-of-job notification has been shown */
static int     xfer_cancelling=0;      /* the user cancelled; the worker is cleaning up */
static char    xfer_err_store[40];
static int xfer_worker_ok=-1;          /* -1 = not checked yet, 0 = no, 1 = yes */
static int xfer_remote_start(int kind,int is_dir,const char*src,const char*dst){
    if(xfer_remote)return -1;
    if(xfer_worker_ok<0){
        /* A separate process only helps if waiting for the disk puts a process to sleep. When the
         * driver is still polling, the wait would freeze the desktop anyway -- and without the
         * pacing of the in-process engine it would feel worse. So then: keep the old engine. */
        xfer_worker_ok=(sys_ioinfo()&1)?1:0;
        const char*m=xfer_worker_ok?"[xfer] background worker: enabled (disk waits sleep)\n":"[xfer] background worker: not used (disk waits still poll); in-process paced copy\n";
        int n=0;while(m[n])n++;sys_dbglog(m,(uint64_t)n);
    }
    if(!xfer_worker_ok)return -1;
    if(xr_send_job(kind,is_dir,src,dst)!=0)return -1;
    int64_t pid=sys_spawn_arg("copyd","");
    if(pid<0){xr_drain(XFER_Q_DN);return -1;}
    xfer_worker_pid=pid;xfer_remote=1;xfer_ui_done=0;xfer_cancelling=0;
    FtJob*j=&ft_job;
    j->state=FTJ_SCAN;j->kind=kind;j->root_is_dir=is_dir;j->depth=-1;j->fd=-1;
    j->total_bytes=j->done_bytes=0;j->total_files=j->done_files=0;j->total_items=j->done_items=0;
    j->total_known=(kind==FTK_DELETE)?0:1;
    j->cur_name[0]=0;j->chunk_len=0;j->rate_bpms=0;j->last_chunk_ms=0;j->max_step_bytes=0;
    xfer_err_store[0]=0;j->err=xfer_err_store;
    j->t_start=ft_now_ms();
    return 0;
}
/* A multi-selection is worked through one item at a time by fm_queue_pump(): kind FTK_COPY or FTK_DELETE. */
static int g_qn=0,g_qi=0,g_qkind=0;
static int xfer_begin(const char*src,const char*dst,int is_dir,const char*name){
    ft_tsc_calibrate();
    xfer_input_ms=ft_now_ms();
    if(xfer_remote){ft_err="the previous transfer is still finishing";return -1;}
    if(xfer_remote_start(FTK_COPY,is_dir,src,dst)!=0){
        if(ft_job_start(src,dst,is_dir)!=0)return -1;       /* no worker: do it here, paced, as before */
    }
    xfer_open_window(name,"Copying");
    return 0;
}
/* Unpack a ZIP into the not-yet-existing folder dst. */
static int xfer_begin_unzip(const char*src,const char*dst,const char*name){
    ft_tsc_calibrate();
    xfer_input_ms=ft_now_ms();
    if(xfer_remote){ft_err="the previous transfer is still finishing";return -1;}
    if(ftj_active()){ft_err="a transfer is already running";return -1;}
    if(xfer_remote_start(FTK_UNZIP,0,src,dst)!=0){
        if(ft_job_start_unzip(src,dst)!=0)return -1;
    }
    xfer_open_window(name,"Extracting");
    return 0;
}
/* Delete a folder (and everything in it) without freezing the desktop. */
static int xfer_begin_delete(const char*path,int is_dir,const char*name){
    ft_tsc_calibrate();
    xfer_input_ms=ft_now_ms();
    if(xfer_remote){ft_err="the previous transfer is still finishing";return -1;}
    if(xfer_remote_start(FTK_DELETE,is_dir,path,"")!=0){
        if(ft_job_start_delete(path,is_dir)!=0)return -1;
    }
    xfer_open_window(name,"Deleting");
    return 0;
}
static void xfer_set_title(const char*prefix,int pct){
    if(xfer_win<0)return;
    char*t=wins[xfer_win].title;int k=0,j=0;
    while(prefix[j]&&k<30)t[k++]=prefix[j++];
    if(pct>=0){t[k++]=' ';char nb[8];int nl=fmt_u64(nb,(u64)pct);for(int q=0;q<nl;q++)t[k++]=nb[q];t[k++]='%';}
    t[k]=0;
}
/* Called once per frame, before drawing.
 *
 * Pacing. Every disk operation runs with interrupts off and can take tens of
 * milliseconds, so how much of each frame the job may use decides how the
 * desktop feels:
 *   - while the user is active (mouse moved/clicked, key pressed in the last
 *     600 ms) a job gets ONE short slice, and only when at least three times
 *     the last slice has passed since it ended -- at most ~25% of the time --
 *     so dragging windows and clicking stay smooth;
 *   - when nobody is touching the machine it gets up to 70 ms per frame and
 *     finishes as fast as the disk allows.
 * Once a second it prints one timing line to the serial console. */
static unsigned long long xfer_slice_end=0,xfer_slice_ms=0;
static unsigned long long xfer_dbg_t=0,xfer_dbg_last=0,xfer_dbg_copy=0,xfer_dbg_maxf=0;
static unsigned xfer_dbg_frames=0;
static void xfer_dbg_print(int idle){
    char b[160];int k=0;
    const char*t="[xfer] ";for(int j=0;t[j];j++)b[k++]=t[j];
    unsigned long long span=xfer_dbg_last-xfer_dbg_t;if(!span)span=1;
    unsigned long long f=xfer_dbg_frames?xfer_dbg_frames:1;
    char nb[24];
    #define PUTS(str) {const char*q_=str;for(int j_=0;q_[j_];j_++)b[k++]=q_[j_];}
    #define PUTN(v) {int nl_=fmt_u64(nb,(u64)(v));for(int j_=0;j_<nl_;j_++)b[k++]=nb[j_];}
    PUTS("frames=");PUTN(xfer_dbg_frames);
    PUTS(" avg=");PUTN(span/f);PUTS("ms max=");PUTN(xfer_dbg_maxf);PUTS("ms");
    PUTS(" copy=");PUTN(xfer_dbg_copy/f);PUTS("ms/frame");
    PUTS(idle?" idle":" busy");
    if(ft_job.kind==FTK_DELETE){PUTS(" items=");PUTN(ft_job.done_items);PUTS("/");PUTN(ft_job.total_items);}
    else{PUTS(" chunk=");PUTN(ft_job.chunk_len/1024);PUTS("KB last=");PUTN(ft_job.last_chunk_ms);PUTS("ms");
         PUTS(" rate=");PUTN(ft_job.rate_bpms);PUTS("KB/s");}
    b[k++]='\n';b[k]=0;
    #undef PUTS
    #undef PUTN
    sys_dbglog(b,(u64)k);
}
/* The words for each kind of job. */
static const char* xfer_word(const char*copy,const char*del,const char*unzip){
    return ft_job.kind==FTK_DELETE?del:ft_job.kind==FTK_UNZIP?unzip:copy;
}
static void xfer_job_ended_ui(void){
    if(ft_job.state==FTJ_ERROR)g_qn=0;             /* a failure stops the rest of a selection */
    if(ft_job.state==FTJ_DONE&&g_qn&&g_qi<g_qn){}    /* more to do: the window stays, one notification at the end */
    else if(ft_job.state==FTJ_DONE){
        xfer_hide_window();
        xfer_notify(xfer_word("Copied ","Deleted ","Extracted "),0);
    } else if(ft_job.state==FTJ_ERROR){
        xfer_set_title(xfer_word("Copy failed","Delete failed","Extract failed"),-1);
        if(xfer_win>=0&&!wins[xfer_win].visible){wins[xfer_win].visible=1;wins[xfer_win].minimized=0;wm_focus(xfer_win);}
        xfer_notify(xfer_word("Copy failed: ","Delete failed: ","Extract failed: "),0);
    }
    xfer_refresh_filemanagers();
}
/* Remote jobs: take the worker's progress, notice when it ends (or dies). No pacing: the worker
 * is a separate process and the scheduler shares the CPU. */
static void xfer_pump_remote(void){
    if(xfer_cancelling)xr_drain(XFER_Q_UP);                 /* stopped by the user: ignore further progress */
    else xr_pump(&ft_job,xfer_err_store);
    int dead=0;
    if(xfer_worker_pid>=0&&sys_wait_nonblock(xfer_worker_pid)!=-2){xfer_worker_pid=-1;dead=1;}
    if(dead&&!xfer_cancelling){
        xr_pump(&ft_job,xfer_err_store);                   /* its last words, posted just before it exited */
        if(ftj_active()){                                   /* it vanished mid-job */
            const char*m="transfer process stopped unexpectedly";int k=0;
            while(m[k]&&k<39){xfer_err_store[k]=m[k];k++;}xfer_err_store[k]=0;
            ft_job.state=FTJ_ERROR;ft_job.err=xfer_err_store;
        }
    }
    if(!xfer_cancelling&&ftj_active()){
        int isdel=ft_job.kind==FTK_DELETE;
        xfer_set_title(isdel?"Deleting":(ft_job.state==FTJ_SCAN?"Preparing":xfer_word("Copying","Deleting","Extracting")),ft_job.state==FTJ_SCAN||(isdel&&!ft_job.total_known)?-1:ft_job_percent());
    } else if(!xfer_cancelling&&!xfer_ui_done){
        xfer_ui_done=1;xfer_dbg_t=0;
        xfer_job_ended_ui();
    }
    if(dead){                                               /* the worker is gone: its cleanup (if cancelled) is finished too */
        xfer_remote=0;
        if(xfer_cancelling){xfer_cancelling=0;xfer_refresh_filemanagers();}
    }
}
static void xfer_pump(void){
    if(!ftj_active()&&!xfer_remote)return;
    unsigned long long now=ft_now_ms();
    static int pmx=-1,pmy=-1,pbtn=0;
    if(mouse_x!=pmx||mouse_y!=pmy||mouse_btn!=pbtn){xfer_input_ms=now;pmx=mouse_x;pmy=mouse_y;pbtn=mouse_btn;}
    int idle=(now-xfer_input_ms)>600;

    /* frame statistics for the once-a-second serial line */
    if(!xfer_dbg_t){xfer_dbg_t=now;xfer_dbg_last=now;xfer_dbg_frames=0;xfer_dbg_copy=0;xfer_dbg_maxf=0;}
    else{unsigned long long fm=now-xfer_dbg_last;if(fm>xfer_dbg_maxf)xfer_dbg_maxf=fm;}
    xfer_dbg_last=now;xfer_dbg_frames++;

    if(xfer_remote){
        if(now-xfer_dbg_t>=1000){xfer_dbg_print(idle);xfer_dbg_t=0;}
        xfer_pump_remote();
        return;
    }
    int run=1;
    if(!idle&&xfer_slice_ms&&now-xfer_slice_end<3*xfer_slice_ms)run=0;     /* let the desktop have the next few frames */
    if(run){
        ft_job.target_ms=idle?300:100;                                     /* longest allowed round trip: short while the user is active */
        unsigned long long t0=ft_now_ms();
        ft_job_step_n(idle?100:1,idle?4:1);                  /* time budget AND a hard iteration cap: idle frames stay ~150 ms so the progress keeps moving */
        unsigned long long t1=ft_now_ms();
        xfer_slice_ms=t1-t0;xfer_slice_end=t1;xfer_dbg_copy+=xfer_slice_ms;
    }
    if(now-xfer_dbg_t>=1000){xfer_dbg_print(idle);xfer_dbg_t=0;}

    if(ftj_active()){
        int isdel=ft_job.kind==FTK_DELETE;
        xfer_set_title(isdel?"Deleting":(ft_job.state==FTJ_SCAN?"Preparing":xfer_word("Copying","Deleting","Extracting")),ft_job.state==FTJ_SCAN||(isdel&&!ft_job.total_known)?-1:ft_job_percent());
        return;
    }
    xfer_dbg_t=0;
    xfer_job_ended_ui();                                   /* the job just ended */
}
static void xfer_cancel(void){
    if(!ftj_active()){if(g_qn){g_qn=0;xfer_hide_window();xfer_refresh_filemanagers();}return;}
    g_qn=0;
    if(xfer_remote){xr_cancel();xfer_cancelling=1;ft_job.state=FTJ_CANCELLED;}   /* the worker removes what it wrote, then exits */
    else ft_job_cancel();
    xfer_hide_window();
    xfer_notify(xfer_word("Cancelled copying ","Stopped deleting ","Cancelled extracting "),0);
    xfer_refresh_filemanagers();
}
/* A killed process may not be gone yet: if it was in the middle of a disk operation the kernel lets it
 * finish that (so the filesystem lock is never left held) and it dies a moment later. Processes
 * whose reap did not succeed immediately are remembered here and retried every frame. */
#define REAP_MAX 32
