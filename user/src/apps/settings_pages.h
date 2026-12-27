/* ===== Settings window =====================================================================================
 * Geometry, search, keys and scrolling are in setview.h (host-tested). Everything below is the drawing and the pages.
 * Pages are written ONCE as immediate-mode functions that run in three modes with the same code, so what is drawn and
 * what is clickable can never drift apart:  mode 0 = measure (only advance y: gives the page height for the
 * scrollbar), mode 1 = draw, mode 2 = click (controls report a hit at the mouse position). */
static char current_username[32];                 /* defined for real further down */
static void settings_choose_picture(void);
static SvState sv_st;
static int sv_inited=0,sv_drag=0,sv_drag_off=0;
static char sv_cpu_vendor[16],sv_cpu_brand[56],sv_hv_name[24];
static int sv_cpu_done=0;
static void sv_cpuid(u32 leaf,u32 sub,u32*a,u32*b,u32*c,u32*d){
    __asm__ volatile("cpuid":"=a"(*a),"=b"(*b),"=c"(*c),"=d"(*d):"a"(leaf),"c"(sub));
}
static void sv_put4(char*o,int at,u32 v){for(int i=0;i<4;i++)o[at+i]=(char)((v>>(8*i))&0xFF);}
/* Processor name and hypervisor, once, from CPUID (user mode may execute it; a hypervisor may answer it itself). */
static void sv_cpu_probe(void){
    if(sv_cpu_done)return;
    sv_cpu_done=1;
    u32 a,b,c,d;
    sv_cpuid(0,0,&a,&b,&c,&d);
    sv_put4(sv_cpu_vendor,0,b);sv_put4(sv_cpu_vendor,4,d);sv_put4(sv_cpu_vendor,8,c);sv_cpu_vendor[12]=0;
    sv_cpu_brand[0]=0;
    sv_cpuid(0x80000000u,0,&a,&b,&c,&d);
    if(a>=0x80000004u){
        char raw[49];
        for(u32 l=0;l<3;l++){sv_cpuid(0x80000002u+l,0,&a,&b,&c,&d);sv_put4(raw,(int)l*16,a);sv_put4(raw,(int)l*16+4,b);sv_put4(raw,(int)l*16+8,c);sv_put4(raw,(int)l*16+12,d);}
        raw[48]=0;
        int s0=0,e=47;while(raw[s0]==' ')s0++;while(e>s0&&(raw[e]==' '||raw[e]==0))e--;
        int n=0;for(int i=s0;i<=e&&n<55;i++){char ch=raw[i];sv_cpu_brand[n++]=(ch>=32&&ch<127)?ch:'?';}
        sv_cpu_brand[n]=0;
    }
    if(!sv_cpu_brand[0]){int n=0;while(sv_cpu_vendor[n]&&n<55){sv_cpu_brand[n]=sv_cpu_vendor[n];n++;}sv_cpu_brand[n]=0;}
    sv_cpuid(1,0,&a,&b,&c,&d);
    if(c&(1u<<31)){
        char v[13];
        sv_cpuid(0x40000000u,0,&a,&b,&c,&d);
        sv_put4(v,0,b);sv_put4(v,4,c);sv_put4(v,8,d);v[12]=0;
        int is_kvm=v[0]=='K'&&v[1]=='V'&&v[2]=='M',is_tcg=v[0]=='T'&&v[1]=='C'&&v[2]=='G';
        int p=0;
        if(is_kvm)p=fmz_put_str(sv_hv_name,0,"KVM");
        else if(is_tcg)p=fmz_put_str(sv_hv_name,0,"QEMU (TCG)");
        else{for(int i=0;v[i]&&i<20;i++)sv_hv_name[p++]=(v[i]>=32&&v[i]<127)?v[i]:'?';}
        sv_hv_name[p]=0;
    } else fmz_put_str(sv_hv_name,0,"none (real hardware)");
}

typedef struct{int mode,x,w,y,oy,mx,my,top,bot,clicked;}SetUI;
#define SU_CARD 0x161B22
#define SU_SIDE 0x0B0F14
static int su_in_body(const SetUI*u){return u->my>=u->top&&u->my<u->bot;}
static int su_hit(const SetUI*u,int sx,int sy,int w,int h){return u->mode==2&&!u->clicked&&su_in_body(u)&&in_box(u->mx,u->my,sx,sy,w,h);}
static int su_hover(const SetUI*u,int sx,int sy,int w,int h){return su_in_body(u)&&in_box(u->mx,u->my,sx,sy,w,h);}
/* A card: rounded panel with a bold title and a one-line description. The caller adds controls inside and then
 * advances u->y by su_end(). */
static void su_card(SetUI*u,int h,const char*title,const char*desc){
    if(u->mode!=1)return;
    int sy=u->oy+u->y;
    rect_round(u->x,sy,u->w,h,8,SU_CARD);outline_round(u->x,sy,u->w,h,8,BORDER);
    text_bold(u->x+16,sy+12,title,TEXT,SU_CARD);
    if(desc&&desc[0]){                                   /* one line; a longer description ends in "..." instead of leaving the card */
        TwOut tw;tw_wrap(&tw,desc,(u->w-32)/8,1);
        text(u->x+16,sy+32,tw.line[0],DIM,SU_CARD);
    }
}
static void su_end(SetUI*u,int h){u->y+=h+12;}
/* style: 0 normal, 1 primary (accent), 2 disabled. Returns 1 when clicked (click mode). */
static int su_button(SetUI*u,int sx,int sy,int w,int h,const char*label,int style){
    if(u->mode==1){
        int hov=style!=2&&su_hover(u,sx,sy,w,h);
        u32 bg=style==1?(hov?ablend(cfg_accent,0xFFFFFF,50):cfg_accent):(hov?0x2A313A:0x21262D);
        u32 fg=style==1?BG:(style==2?0x565D66:TEXT);
        rect_round(sx,sy,w,h,6,bg);
        if(style!=1)outline_round(sx,sy,w,h,6,BORDER);
        text_center(sx+w/2,sy+(h-16)/2,label,fg,bg);
    }
    if(style!=2&&su_hit(u,sx,sy,w,h)){u->clicked=1;return 1;}
    return 0;
}
/* A row of n equal buttons, one selected (accent). Returns the clicked index or -1. */
static int su_segment(SetUI*u,int sx,int sy,int bw,int h,const char*const*labels,int n,int sel){
    int got=-1;
    for(int i=0;i<n;i++){
        int bx=sx+i*(bw+4);
        if(u->mode==1){
            int hov=su_hover(u,bx,sy,bw,h);
            u32 bg=i==sel?cfg_accent:(hov?0x2A313A:0x21262D);
            rect_round(bx,sy,bw,h,6,bg);
            if(i!=sel)outline_round(bx,sy,bw,h,6,BORDER);
            text_center(bx+bw/2,sy+(h-16)/2,labels[i],i==sel?BG:TEXT,bg);
        }
        if(su_hit(u,bx,sy,bw,h)){u->clicked=1;got=i;}
    }
    return got;
}
/* Wrapped text; returns its height in pixels. */
static int su_note(SetUI*u,int sx,int sy,int wpx,const char*s,u32 col,int maxlines){
    TwOut tw;tw_wrap(&tw,s,wpx/8,maxlines);
    if(u->mode==1)for(int i=0;i<tw.n;i++)text(sx,sy+i*16,tw.line[i],col,SU_CARD);
    return tw.n*16;
}
/* label on the left, wrapped value on the right; returns the row height */
static int su_row(SetUI*u,int sx,int sy,const char*label,const char*val){
    if(u->mode==1)text(sx,sy,label,DIM,SU_CARD);
    int h=su_note(u,sx+150,sy,u->w-32-150,val,TEXT,2);
    return h+6;
}
static void su_put2(char*o,int*p,int v){o[(*p)++]=(char)('0'+(v/10)%10);o[(*p)++]=(char)('0'+v%10);}

static void sp_personal(SetUI*u){
    int sy,cx=u->x+16;
    /* accent colour */
    su_card(u,124,"Accent color","Highlights, buttons and the active window");
    sy=u->oy+u->y;
    for(int i=0;i<N_SW;i++){
        int bx=cx+i*56,by=sy+54;
        if(u->mode==1){
            int sel=sw_col[i]==cfg_accent,hov=su_hover(u,bx,by,40,40);
            if(sel)rect_round(bx-3,by-3,46,46,8,0xFFFFFF);else if(hov)rect_round(bx-2,by-2,44,44,8,DIM);
            rect_round(bx,by,40,40,6,sw_col[i]);
            text_center(bx+20,by+44,sw_lbl[i],DIM,SU_CARD);
        }
        if(su_hit(u,bx,by,40,40)){u->clicked=1;cfg_set_accent(sw_col[i]);}
    }
    su_end(u,124);
    /* wallpaper */
    su_card(u,224,"Wallpaper","The picture behind the windows");
    sy=u->oy+u->y;
    {
        int px0=cx,py0=sy+54,pw=192,ph=108;
        if(u->mode==1){
            if(wallpaper_loaded){
                for(int yy=0;yy<ph;yy++){int sr=yy*(int)FB_H/ph;for(int xx=0;xx<pw;xx++)px(px0+xx,py0+yy,wallpaper_pixels[sr*(int)FB_W+xx*(int)FB_W/pw]);}
            } else {
                for(int yy=0;yy<ph;yy++)hline(px0,py0+yy,pw,ablend(0x0D1117,0x1F6FEB,yy*70/ph));
                text_center(px0+pw/2,py0+ph/2-8,"Built-in",DIM,ablend(0x0D1117,0x1F6FEB,35));
            }
            outline_round(px0,py0,pw,ph,4,BORDER);
        }
        int rx=cx+208,rw=u->w-16-208-16;
        const char*bn=wall_path;for(int k=0;wall_path[k];k++)if(wall_path[k]=='/')bn=wall_path+k+1;
        if(u->mode==1){
            char nm[40];int q=0;
            if(wall_path[0])q=u8_copy(nm,(int)sizeof nm,bn,rw/8);else q=fmz_put_str(nm,0,"Default");
            nm[q]=0;
            text_bold(rx,sy+54,nm,TEXT,SU_CARD);
            if(wall_path[0]){
                char pth[256];int cols=rw/8,pl=u8_chars(wall_path),bytes=slen(wall_path);
                if(pl<=cols)u8_copy(pth,(int)sizeof pth,wall_path,cols);
                else{int pq=fmz_put_str(pth,0,"...");u8_copy(pth+pq,(int)sizeof pth-pq,wall_path+u8_skip(wall_path,bytes,0,pl-(cols-3)),cols-3);}
                text(rx,sy+74,pth,DIM,SU_CARD);
                if(!wallpaper_loaded)text(rx,sy+92,"Could not load",RED,SU_CARD);
            } else text(rx,sy+74,"Built-in picture",DIM,SU_CARD);
        }
        /* the buttons sit under the preview so the card also fits the minimum window width */
        if(su_button(u,cx,sy+172,150,30,"Choose picture...",1))settings_choose_picture();
        if(su_button(u,cx+158,sy+172,100,30,"Use default",wall_path[0]?0:2))wall_clear();
        su_note(u,rx,sy+112,rw,"BMP, PNG or JPEG, up to 1920x1080 pixels and 6 MiB.",DIM,3);
    }
    su_end(u,224);
    su_card(u,92,"Fonts","");
    sy=u->oy+u->y;
    su_note(u,cx,sy+34,u->w-32,"The built-in 8x16 bitmap font is the only font for now. More fonts arrive together with Unicode support.",DIM,3);
    su_end(u,92);
}
static void sp_display(SetUI*u){
    int sy,cx=u->x+16;
    su_card(u,152,"Screen","Set by the boot loader (GRUB)");
    sy=u->oy+u->y;
    char s[64];int p;
    p=fmz_put_u64(s,0,(u64)FB_W);p=fmz_put_str(s,p," x ");p=fmz_put_u64(s,p,(u64)FB_H);p=fmz_put_str(s,p,", 32-bit color");s[p]=0;
    int yy=sy+56;yy+=su_row(u,cx,yy,"Resolution",s);
    p=fmz_put_u64(s,0,(u64)UIS);p=fmz_put_str(s,p,"%");s[p]=0;
    yy+=su_row(u,cx,yy,"Interface scale",s);
    su_note(u,cx,yy+4,u->w-32,"Changing the resolution while running is not supported yet.",DIM,2);
    su_end(u,152);
}
static void sp_sound(SetUI*u){
    int sy,cx=u->x+16;
    su_card(u,96,"Output and volume","Audio devices and loudness");
    sy=u->oy+u->y;
    su_note(u,cx,sy+54,u->w-32,"Sound settings are not implemented yet. The Music player can play WAV files through the AC97 driver.",DIM,3);
    su_end(u,96);
}
static void sp_network(SetUI*u){
    static const char*const names[4]={"Wi-Fi","Bluetooth","Ethernet (LAN)","VPN"};
    static const char*const errs[4]={"Cannot find Wi-Fi hardware","Cannot find Bluetooth hardware","Cannot find LAN hardware","Cannot find VPN hardware"};
    static const char*const sub[4]={"Wireless networks","Wireless devices","Wired network","Private network tunnels"};
    for(int i=0;i<4;i++){
        su_card(u,i==2?124:84,names[i],sub[i]);
        int sy=u->oy+u->y,cx=u->x+16;
        if(u->mode==1){
            rect_round(cx,sy+56,6,16,2,RED);
            text(cx+16,sy+56,errs[i],RED,SU_CARD);
        }
        if(i==2)su_note(u,cx,sy+78,u->w-32,"The kernel has a network driver, but there is no settings interface for it yet.",DIM,2);
        su_end(u,i==2?124:84);
    }
}
/* Choose a time zone: the clock is re-read at once (g_rtc_polled) and the choice is saved with the other settings. */
static void tz_pick(int m){
    if(!tz_valid(m)||m==cfg_tz_min)return;
    cfg_tz_min=m;g_rtc_polled=0;cfg_save();
}
static ClockEdit g_ce;                 /* the "Set date and time" editor */
static void clock_apply(void){
    if(sys_rtcset(ce_utc_packed(&g_ce,cfg_tz_min))!=0){g_ce.failed=1;return;}
    g_ce.open=0;g_rtc_polled=0;          /* the next frame re-reads the clock */
}
static void sp_datetime(SetUI*u){
    int sy,cx=u->x+16;
    su_card(u,92,"Current date and time","Hardware clock plus your time zone");
    sy=u->oy+u->y;
    if(u->mode==1){
        char s[40];int p=0;
        p=fmz_put_u64(s,p,(u64)g_yr);s[p++]='-';su_put2(s,&p,g_mo);s[p++]='-';su_put2(s,&p,g_dy);s[p++]=' ';s[p++]=' ';
        su_put2(s,&p,g_hh);s[p++]=':';su_put2(s,&p,g_mi);s[p++]=':';su_put2(s,&p,g_ss);s[p]=0;
        text_big(cx,sy+54,s,TEXT,SU_CARD);
    }
    su_end(u,92);
    su_card(u,92,"Clock format","Taskbar and clock widget");
    sy=u->oy+u->y;
    { static const char*const l[2]={"24-hour","12-hour"};
      int g=su_segment(u,cx,sy+52,110,28,l,2,cfg_24h?0:1);
      if(g>=0){cfg_24h=g==0;cfg_save();} }
    su_end(u,92);
    su_card(u,92,"Show seconds","In the taskbar and the clock widget");
    sy=u->oy+u->y;
    { static const char*const l[2]={"Show","Hide"};
      int g=su_segment(u,cx,sy+52,110,28,l,2,cfg_showsecs?0:1);
      if(g>=0){cfg_showsecs=g==0;cfg_save();} }
    su_end(u,92);
    { int h=g_ce.open?220:92;
      su_card(u,h,"Set date and time","Change the clock by hand");
      sy=u->oy+u->y;
      if(!g_ce.open){
          if(su_button(u,cx,sy+52,120,28,"Change...",g_rtc_ok?0:2))ce_open(&g_ce,g_yr,g_mo,g_dy,g_hh,g_mi);
      }else{
          static const char*const nm[CE_FIELDS]={"Year","Month","Day","Hour","Min"};
          for(int f=0;f<CE_FIELDS;f++){
              int fx=cx+f*60;char t[8];int p=0;
              if(f==CE_YEAR)p=fmz_put_u64(t,0,(u64)g_ce.v[f]);else su_put2(t,&p,g_ce.v[f]);
              t[p]=0;
              if(u->mode==1)text_center(fx+24,sy+52,nm[f],DIM,SU_CARD);
              if(su_button(u,fx,sy+72,48,24,"+",0))ce_step(&g_ce,f,1);
              if(u->mode==1)text_center(fx+24,sy+102,t,TEXT,SU_CARD);
              if(su_button(u,fx,sy+124,48,24,"-",0))ce_step(&g_ce,f,-1);
          }
          if(su_button(u,cx,sy+158,80,28,"Set",1))clock_apply();
          if(su_button(u,cx+88,sy+158,80,28,"Cancel",0))g_ce.open=0;
          if(u->mode==1){
              if(g_ce.failed)text(cx+180,sy+164,"Refused",RED,SU_CARD);
              text(cx,sy+194,"Local time, 24-hour.",DIM,SU_CARD);
          }
      }
      su_end(u,h); }
    su_card(u,92,"Set time automatically","From a network time server");
    sy=u->oy+u->y;
    su_note(u,cx,sy+54,u->w-32,"Needs a network time source, which YouOS does not have yet.",DIM,2);
    su_end(u,92);
    su_card(u,150,"Time zone","The hardware clock keeps UTC");
    sy=u->oy+u->y;
    { int dn=tz_can_step(cfg_tz_min,-1),up=tz_can_step(cfg_tz_min,1);
      char lb[TZ_LABEL_MAX];tz_label(lb,cfg_tz_min);
      const char*wh=tz_where(cfg_tz_min);
      if(su_button(u,cx,sy+50,44,28,"-",dn?0:2))tz_pick(tz_step(cfg_tz_min,-1));
      if(u->mode==1)text_center(cx+96,sy+50+6,lb,TEXT,SU_CARD);
      if(su_button(u,cx+148,sy+50,44,28,"+",up?0:2))tz_pick(tz_step(cfg_tz_min,1));
      if(u->mode==1)text(cx,sy+90,wh[0]?wh:"Custom offset (from yos.conf)",DIM,SU_CARD); }
    su_note(u,cx,sy+110,u->w-32,"Daylight saving is not automatic: in summer choose the next offset up.",DIM,2);
    su_end(u,150);
}
static void sp_language(SetUI*u){
    int sy,cx=u->x+16;
    su_card(u,96,"System language","Language of menus and messages");
    if(u->mode==1)text(cx,u->oy+u->y+56,"English",TEXT,SU_CARD);
    su_end(u,96);
    su_card(u,92,"Keyboard layout","The English layout, whatever the host computer uses");
    sy=u->oy+u->y;
    { static const char*const l[2]={"US","UK"};
      int g=su_segment(u,cx,sy+52,110,28,l,2,cfg_kbd_gb);
      if(g>=0){cfg_kbd_gb=g==1;cfg_save();} }
    su_end(u,92);
    su_card(u,116,"Input languages","Languages you can type in");
    sy=u->oy+u->y;
    if(u->mode==1){text(cx,sy+56,"English",TEXT,SU_CARD);text(cx+96,sy+56,"العربية (Arabic 101)",TEXT,SU_CARD);}
    su_note(u,cx,sy+82,u->w-32,"Switch with Alt+Shift or the button on the taskbar.",DIM,2);
    su_end(u,116);
}
static void settings_account_setup(void);
static void sp_users(SetUI*u){
    int sy,cx=u->x+16;
    su_card(u,116,"Account","The user signed in on this computer");
    sy=u->oy+u->y;
    if(u->mode==1){
        char s[64];int p=fmz_put_str(s,0,"Signed in as ");
        if(current_username[0])p=fmz_put_str(s,p,current_username);else p=fmz_put_str(s,p,"(unknown)");
        s[p]=0;text(cx,sy+54,s,TEXT,SU_CARD);
    }
    if(su_button(u,cx,sy+78,150,28,"Account setup...",1))settings_account_setup();
    su_end(u,116);
}
/* Storage: how full the YouOS disk (/ycfs) is, asked from the kernel (SYS_FSSTAT: no lock, no disk access, so it is asked
 * on every draw and the numbers move while a copy runs). The bar turns amber from 90% and red from 97%. */
static void sp_storage(SetUI*u){
    int sy,cx=u->x+16;
    FsStat fs;zero_bytes(&fs,sizeof fs);
    int have=(sys_fsstat(&fs)==0&&fss_valid(&fs));
    if(!have){
        su_card(u,96,"Disk usage","How full the disk is");
        sy=u->oy+u->y;
        su_note(u,cx,sy+54,u->w-32,"Disk usage is not available: the system did not report it.",DIM,3);
        su_end(u,96);
        return;
    }
    su_card(u,160,"Disk usage","How full the YouOS disk (/ycfs) is");
    sy=u->oy+u->y;
    if(u->mode==1){
        char a[32],b[32],t[96];int p;
        int pm=fss_used_permille(&fs);
        fmz_size(fss_used_bytes(&fs),a);fmz_size(fss_total_bytes(&fs),b);
        p=fmz_put_str(t,0,a);p=fmz_put_str(t,p," used of ");p=fmz_put_str(t,p,b);t[p]=0;
        text(cx,sy+54,t,TEXT,SU_CARD);
        { char pc[24];int pl=fss_fmt_percent(pc,pm);pl=fmz_put_str(pc,pl," used");pc[pl]=0;
          text(u->x+u->w-16-pl*8,sy+54,pc,DIM,SU_CARD); }
        int bw=u->w-32,by=sy+80,bh=14,fill=fss_bar_px(pm,bw);
        u32 col=fss_level(pm)==2?RED:(fss_level(pm)==1?0xD29922:cfg_accent);
        rect_round(cx,by,bw,bh,7,0x21262D);
        if(fill>0)rect_round(cx,by,fill,bh,fill<bh?fill/2:7,col);
        fmz_size(fss_free_bytes(&fs),a);p=fmz_put_str(t,0,a);p=fmz_put_str(t,p," free");t[p]=0;
        text(cx,sy+102,t,TEXT,SU_CARD);
        p=fmz_put_str(t,0,"Files and folders: ");p=fmz_put_u64(t,p,fss_items(&fs));t[p]=0;
        text(u->x+u->w-16-p*8,sy+102,t,DIM,SU_CARD);
    }
    su_note(u,cx,sy+124,u->w-32,"Sizes follow the unit chosen under Files.",DIM,2);
    su_end(u,160);
}
static void sp_files(SetUI*u){
    int sy,cx=u->x+16;
    su_card(u,132,"File size units","How the File Manager shows sizes");
    sy=u->oy+u->y;
    { static const char*const l[2]={"Decimal (KB = 1000)","Binary (KiB = 1024)"};
      int bw=(u->w-36)/2;if(bw>184)bw=184;                /* two buttons side by side; they shrink in a narrow window */
      int g=su_segment(u,cx,sy+52,bw,28,l,2,fmz_is_binary()?1:0);
      if(g>=0)units_set(g==1,1); }
    su_note(u,cx,sy+92,u->w-32,"A 20,000,000-byte file is 20.0 MB in decimal and 19.0 MiB in binary.",DIM,2);
    su_end(u,132);
}
static void sp_updates(SetUI*u){
    int sy,cx=u->x+16;
    su_card(u,124,"YouOS updates","You are running YouOS v0.3.0");
    sy=u->oy+u->y;
    if(u->mode==1){char s[64];int p=fmz_put_str(s,0,"Build ");p=fmz_put_str(s,p,__DATE__);s[p++]=' ';p=fmz_put_str(s,p,__TIME__);s[p]=0;text(cx,sy+54,s,DIM,SU_CARD);}
    if(su_button(u,cx,sy+80,170,28,"Check for updates",1))notif_add("YouOS updates","No update server is available yet");
    su_end(u,124);
    su_card(u,108,"Driver updates","Drivers for your hardware");
    sy=u->oy+u->y;
    if(su_button(u,cx,sy+56,170,28,"Check for drivers",0))notif_add("Driver updates","No update server is available yet");
    su_end(u,108);
}
static void sp_info(SetUI*u){
    int sy,cx=u->x+16;
    sv_cpu_probe();
    su_card(u,156,"About this device","");
    sy=u->oy+u->y;
    char s[96];int p;
    int yy=sy+40;
    yy+=su_row(u,cx,yy,"System","YouOS");
    yy+=su_row(u,cx,yy,"Version","v0.3.0");
    p=fmz_put_str(s,0,__DATE__);s[p++]=' ';p=fmz_put_str(s,p,__TIME__);s[p]=0;
    yy+=su_row(u,cx,yy,"Build",s);
    p=fmz_put_u64(s,0,(u64)FB_W);p=fmz_put_str(s,p," x ");p=fmz_put_u64(s,p,(u64)FB_H);s[p]=0;
    yy+=su_row(u,cx,yy,"Display",s);
    { u64 tot=sys_mem_total()*4/1024,fr=sys_meminfo()*4/1024;
      p=fmz_put_u64(s,0,tot);p=fmz_put_str(s,p," MB, ");p=fmz_put_u64(s,p,fr);p=fmz_put_str(s,p," MB free");s[p]=0; }
    yy+=su_row(u,cx,yy,"Memory",s);
    su_end(u,156);
    su_card(u,128,"Processor","From CPUID");
    sy=u->oy+u->y;
    yy=sy+56;
    yy+=su_row(u,cx,yy,"Model",sv_cpu_brand);
    yy+=su_row(u,cx,yy,"Vendor",sv_cpu_vendor);
    su_end(u,128);
    su_card(u,84,"Virtual machine","");
    sy=u->oy+u->y;
    su_row(u,cx,sy+40,"Hypervisor",sv_hv_name);
    su_end(u,84);
}
/* Runs a page in the given mode (see above). Afterwards u->y is the page's content height. */
static void settings_page(SetUI*u,int page){
    u->y=16;
    switch(page){
        case SV_P_PERSONAL:sp_personal(u);break;
        case SV_P_DISPLAY:sp_display(u);break;
        case SV_P_SOUND:sp_sound(u);break;
        case SV_P_NETWORK:sp_network(u);break;
        case SV_P_DATETIME:sp_datetime(u);break;
        case SV_P_LANGUAGE:sp_language(u);break;
        case SV_P_USERS:sp_users(u);break;
        case SV_P_STORAGE:sp_storage(u);break;
        case SV_P_FILES:sp_files(u);break;
        case SV_P_UPDATES:sp_updates(u);break;
        case SV_P_INFO:sp_info(u);break;
        default:break;
    }
    u->y+=8;
}
static void settings_ui_init(SetUI*u,const Win*w,const SvLayout*L,int mode,int scroll){
    int x=w->x,y=w->y+TITLEBAR_H;
    u->mode=mode;u->x=x+L->body.x+24;u->w=L->body.w-48;u->y=0;
    u->oy=y+L->body.y-scroll;u->mx=mouse_x;u->my=mouse_y;
    u->top=y+L->body.y;u->bot=y+L->body.y+L->body.h;u->clicked=0;
}
static int settings_page_height(const Win*w,const SvLayout*L,int page){
    SetUI u;settings_ui_init(&u,w,L,0,0);
    settings_page(&u,page);
    return u.y;
}
static const u32 sv_page_col[SV_P_COUNT]={0xBC8CFF,0x58A6FF,0xF78166,0x3FB950,0xD29922,0x39C5CF,0xF85149,0x8B949E,0xDB61A2,0x2EA043,0x79C0FF};
static void sv_draw_search(int x,int y,const SvLayout*L){
    const SvRect*s=&L->search;int sx=x+s->x,sy=y+s->y;
    rect_round(sx,sy,s->w,s->h,8,SU_CARD);
    outline_round(sx,sy,s->w,s->h,8,sv_st.q_focus?cfg_accent:BORDER);
    circle(sx+17,sy+13,6,DIM);circle(sx+17,sy+13,4,SU_CARD);          /* magnifier */
    for(int k=0;k<5;k++){px(sx+21+k,sy+17+k,DIM);px(sx+22+k,sy+17+k,DIM);}
    int tx=sx+32;
    int qcx=-1;
    if(sv_st.q.len==0){if(!sv_st.q_focus)text(tx,sy+7,"Search settings",DIM,SU_CARD);}
    else if(!fld_bidi(&sv_st.q,tx,sy+7,15,TEXT,SU_CARD,BG,cfg_accent,&qcx)){
        int vs=le_first(&sv_st.q,15);
        int a,b;le_sel(&sv_st.q,&a,&b);
        for(int i=vs,col=0;i<sv_st.q.len&&col<15;i=u8_next(sv_st.qbuf,sv_st.q.len,i),col++){
            int hl=i>=a&&i<b;
            glyph(tx+col*8,sy+7,le_display_char(&sv_st.q,i),hl?BG:TEXT,hl?cfg_accent:SU_CARD);
        }
    }
    if(sv_st.q_focus&&((g_now_ticks/50)&1)==0){int cxp=qcx>=0?qcx:tx+u8_count(sv_st.qbuf,sv_st.q.len,le_first(&sv_st.q,15),sv_st.q.cursor)*8;vline(cxp,sy+6,18,TEXT);}
    if(sv_st.q.len>0){
        const SvRect*c=&L->clear;int hov=in_box(mouse_x,mouse_y,x+c->x,y+c->y,c->w,c->h);
        text_center(x+c->x+c->w/2,y+c->y+(c->h-16)/2,"x",hov?TEXT:DIM,SU_CARD);
    }
}
