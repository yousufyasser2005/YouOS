static void draw_transfer_content(int i){
    Win*w=&wins[i];
    int x=w->x+16,y=w->y+TITLEBAR_H+14,cw=w->w-32;
    int st=ft_job.state;
    char ln[96];int k=0,j=0;
    int isdel=ft_job.kind==FTK_DELETE;
    const char*verb=st==FTJ_SCAN?"Preparing: ":st==FTJ_COPY?xfer_word("Copying: ","Deleting: ","Extracting: "):st==FTJ_DONE?"Finished: ":st==FTJ_ERROR?xfer_word("Copy failed: ","Delete failed: ","Extract failed: "):"Cancelled: ";
    while(verb[j]&&k<40)ln[k++]=verb[j++];
    k+=u8_copy(ln+k,48-k,xfer_name,47);
    ln[k]=0;
    text(x,y,ln,TEXT,0x0D1117);

    int pct=ft_job_percent();
    int by=y+28;
    rect_round(x,by,cw,16,8,0x21262D);
    int fw=cw*pct/100;if(pct>0&&fw<16)fw=16;
    if(isdel&&!ft_job.total_known&&ftj_active()){      /* too big to count: a block that sweeps back and forth */
        int seg=80,span=cw-seg,ph=(int)(ft_job.done_items*6%(unsigned)(2*span));if(ph>span)ph=2*span-ph;
        rect_round(x+ph,by,seg,16,8,ACCENT);
    } else
    if(fw>0)rect_round(x,by,fw,16,8,st==FTJ_ERROR?RED:ACCENT);
    outline_round(x,by,cw,16,8,BORDER);

    char a[24],b[24],num[24],l2[80];
    fmt_bytes(a,ft_job.done_bytes);fmt_bytes(b,ft_job.total_bytes);
    k=0;
    if(isdel&&!ft_job.total_known&&st!=FTJ_DONE){const char*m="working...  ";for(j=0;m[j];j++)l2[k++]=m[j];}
    else{int nl=fmt_u64(num,(u64)pct);for(int q=0;q<nl;q++)l2[k++]=num[q];l2[k++]='%';l2[k++]=' ';l2[k++]=' ';}
    if(st==FTJ_SCAN){const char*m="counting files...";for(j=0;m[j];j++)l2[k++]=m[j];}
    else if(isdel){int nl=fmt_u64(num,ft_job.done_items);for(int q=0;q<nl;q++)l2[k++]=num[q];
        const char*m=" items removed";for(j=0;m[j];j++)l2[k++]=m[j];}
    else{for(j=0;a[j];j++)l2[k++]=a[j];l2[k++]=' ';l2[k++]='o';l2[k++]='f';l2[k++]=' ';for(j=0;b[j];j++)l2[k++]=b[j];}
    l2[k]=0;
    text(x,by+26,l2,TEXT,0x0D1117);

    /* speed and time left (only once enough time has passed to be meaningful) */
    u64 el=ft_now_ms()-ft_job.t_start;               /* milliseconds, from the cycle counter */
    if(!isdel&&st==FTJ_COPY&&el>=500&&ft_job.done_bytes>0){
        u64 bps=ft_job.done_bytes*1000/el;
        char sp[24],sl[40];fmt_bytes(sp,bps);
        k=0;for(j=0;sp[j];j++)sl[k++]=sp[j];sl[k++]='/';sl[k++]='s';
        if(bps>0&&ft_job.total_bytes>ft_job.done_bytes){
            u64 left=(ft_job.total_bytes-ft_job.done_bytes)/bps;
            sl[k++]=' ';sl[k++]='-';sl[k++]=' ';
            if(left>=60){int nl=fmt_u64(num,left/60);for(int q=0;q<nl;q++)sl[k++]=num[q];sl[k++]='m';sl[k++]=' ';}
            {int nl=fmt_u64(num,left%60);for(int q=0;q<nl;q++)sl[k++]=num[q];sl[k++]='s';}
            sl[k++]=' ';sl[k++]='l';sl[k++]='e';sl[k++]='f';sl[k++]='t';
        }
        sl[k]=0;
        text(x+cw-k*8,by+26,sl,DIM,0x0D1117);
    }
    /* file count */
    if(!isdel){char fa[16],fb[16],fl[48];k=0;
     int n1=fmt_u64(fa,ft_job.done_files),n2=fmt_u64(fb,ft_job.total_files);
     const char*pf="Files: ";for(j=0;pf[j];j++)fl[k++]=pf[j];
     for(int q=0;q<n1;q++)fl[k++]=fa[q];fl[k++]=' ';fl[k++]='o';fl[k++]='f';fl[k++]=' ';for(int q=0;q<n2;q++)fl[k++]=fb[q];fl[k]=0;
     text(x,by+46,fl,DIM,0x0D1117);}
    if(st==FTJ_ERROR)text(x,by+66,ft_job.err,RED,0x0D1117);
    else if(ft_job.kind==FTK_COPY&&st==FTJ_COPY&&ft_job.last_chunk_ms>0){      /* small diagnostic: how the disk is doing */
        char dg[48];int q=0;const char*t1="step ";for(j=0;t1[j];j++)dg[q++]=t1[j];
        char cb[16];fmt_bytes(cb,(u64)ft_job.chunk_len);for(j=0;cb[j];j++)dg[q++]=cb[j];
        dg[q++]=' ';dg[q++]='/';dg[q++]=' ';{int nl=fmt_u64(num,ft_job.last_chunk_ms);for(int z=0;z<nl;z++)dg[q++]=num[z];}
        dg[q++]=' ';dg[q++]='m';dg[q++]='s';dg[q]=0;
        text(x,by+66,dg,0x484F58,0x0D1117);
    }

    /* Cancel while running, Close once it has ended */
    int bx=w->x+w->w-16-84,by2=w->y+w->h-14-28;
    int hov=in_box(mouse_x,mouse_y,bx,by2,84,28);
    rect_round(bx,by2,84,28,8,hov?0x2D333B:0x21262D);
    outline_round(bx,by2,84,28,8,hov?0x79C0FF:BORDER);
    text_center(bx+42,by2+6,ftj_active()?"Cancel":"Close",TEXT,hov?0x2D333B:0x21262D);
    text(x,by2+8,"build " YOUOS_BUILD,0x484F58,0x0D1117);   /* which binary is this? */
}

