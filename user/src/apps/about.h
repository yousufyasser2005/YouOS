/* ═══ ABOUT ═════════════════════════════════════════════════════ */
static void draw_about_content(int i){
    Win*w=&wins[i];int cx=w->x+w->w/2,y=w->y+TITLEBAR_H+20;
    text_center(cx,y,"YouOS",ACCENT,0x0D1117);y+=24;
    text_center(cx,y,"Version 0.3.0",TEXT,0x0D1117);y+=20;
    hline(w->x+20,y,w->w-40,BORDER);y+=12;
    text_center(cx,y,"Architecture: x86_64",DIM,0x0D1117);y+=18;
    text_center(cx,y,"Bootloader:   GRUB2+Multiboot2",DIM,0x0D1117);y+=18;
    text_center(cx,y,"Filesystem:   FAT16+initrd",DIM,0x0D1117);y+=18;
    {
        char reslbl[48];const char*pfx="Display:      ";int pi=0;
        while(pfx[pi]){reslbl[pi]=pfx[pi];pi++;}
        u64 v=FB_W;char tmp[24];int t=0;
        if(!v)tmp[t++]='0';else{char rv[24];int rr=0;while(v){rv[rr++]='0'+(int)(v%10);v/=10;}while(rr>0)tmp[t++]=rv[--rr];}
        for(int k=0;k<t;k++)reslbl[pi++]=tmp[k];
        reslbl[pi++]='x';
        v=FB_H;t=0;
        if(!v)tmp[t++]='0';else{char rv[24];int rr=0;while(v){rv[rr++]='0'+(int)(v%10);v/=10;}while(rr>0)tmp[t++]=rv[--rr];}
        for(int k=0;k<t;k++)reslbl[pi++]=tmp[k];
        const char*suf="x32bpp";int si=0;while(suf[si])reslbl[pi++]=suf[si++];
        reslbl[pi]=0;
        text_center(cx,y,reslbl,DIM,0x0D1117);
    }y+=18;
    text_center(cx,y,"Syscalls:     19",DIM,0x0D1117);y+=18;
    hline(w->x+20,y,w->w-40,BORDER);y+=12;
    text_center(cx,y,"Built from scratch in C+NASM",GREEN,0x0D1117);
}

