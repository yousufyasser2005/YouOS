static void draw_settings_content(int wi){
    Win*w=&wins[wi];int x=w->x,y=w->y+TITLEBAR_H,cw=w->w,ch=w->h-TITLEBAR_H;
    if(!sv_inited){sv_init(&sv_st);sv_inited=1;}
    SvLayout L;sv_layout(cw,ch,&L);
    int searching=sv_searching(&sv_st);
    if(searching||sv_st.page!=SV_P_DATETIME)g_ce.open=0;   /* leaving the page cancels the clock editor */
    int ph=settings_page_height(w,&L,sv_st.page);
    int content_h=sv_cur_content_h(&sv_st,ph);
    sv_set_scroll(&sv_st,sv_clamp_scroll(&L,content_h,sv_cur_scroll(&sv_st)));
    int scroll=sv_cur_scroll(&sv_st);
    rect(x,y,cw,ch,BG);
    /* sidebar */
    rect(x,y,L.side.w,ch,SU_SIDE);vline(x+L.side.w-1,y,ch,BORDER);
    sv_draw_search(x,y,&L);
    for(int i=0;i<SV_P_COUNT;i++){
        SvRect r=sv_page_rect(&L,i);int rx=x+r.x,ry=y+r.y;
        int sel=!searching&&i==sv_st.page,hov=in_box(mouse_x,mouse_y,rx,ry,r.w,r.h);
        if(sel){rect_round(rx,ry,r.w,r.h,6,ablend(SU_SIDE,cfg_accent,50));rect_round(rx,ry+7,3,r.h-14,1,cfg_accent);}
        else if(hov)rect_round(rx,ry,r.w,r.h,6,SU_CARD);
        u32 rowbg=sel?ablend(SU_SIDE,cfg_accent,50):(hov?SU_CARD:SU_SIDE);
        rect_round(rx+10,ry+4,22,22,5,sv_page_col[i]);
        { char ini[2];ini[0]=sv_page_label(i)[0];ini[1]=0;text_bold(rx+10+7,ry+4+3,ini,BG,sv_page_col[i]); }
        text(rx+42,ry+(r.h-16)/2,sv_page_label(i),sel?TEXT:ablend(TEXT,DIM,60),rowbg);
    }
    /* header */
    rect(x+L.head.x,y+L.head.y,L.head.w,L.head.h,BG);
    if(searching){
        text_big(x+L.head.x+24,y+6,"Search results",TEXT,BG);
        char s[80];int p=fmz_put_u64(s,0,(u64)sv_st.nres);p=fmz_put_str(s,p,sv_st.nres==1?" setting matches \"":" settings match \"");
        for(int k=0;sv_st.qbuf[k]&&p<70;k++)s[p++]=sv_st.qbuf[k];
        s[p++]='"';s[p]=0;text(x+L.head.x+24,y+42,s,DIM,BG);
    } else {
        text_big(x+L.head.x+24,y+6,sv_page_label(sv_st.page),TEXT,BG);
        text(x+L.head.x+24,y+42,sv_page_blurb(sv_st.page),DIM,BG);
    }
    hline(x+L.head.x,y+L.head.h-1,L.head.w,BORDER);
    /* body, clipped so scrolled content cannot spill over the header, the sidebar or the desktop */
    clip_set(x+L.body.x,y+L.body.y,L.body.w+SV_SCROLL_W,L.body.h);
    if(searching){
        if(sv_st.nres==0){
            text_center(x+L.body.x+L.body.w/2,y+L.body.y+48,"No settings match your search",DIM,BG);
            text_center(x+L.body.x+L.body.w/2,y+L.body.y+72,"Try a different word, for example \"wallpaper\" or \"clock\"",DIM,BG);
        }
        for(int i=0;i<sv_st.nres;i++){
            SvRect r=sv_result_rect(&L,i,scroll);int rx=x+r.x,ry=y+r.y;
            int hov=in_box(mouse_x,mouse_y,rx,ry,r.w,r.h)&&mouse_y>=y+L.body.y;
            int sel=i==sv_st.sel_res;
            u32 bg=sel?ablend(SU_CARD,cfg_accent,40):(hov?0x1C2128:SU_CARD);
            rect_round(rx,ry,r.w,r.h,8,bg);outline_round(rx,ry,r.w,r.h,8,sel?cfg_accent:BORDER);
            int pg=sv_st.res[i].page;
            rect_round(rx+12,ry+13,22,22,5,sv_page_col[pg]);
            { char ini[2];ini[0]=sv_page_label(pg)[0];ini[1]=0;text_bold(rx+12+7,ry+13+3,ini,BG,sv_page_col[pg]); }
            text_bold(rx+48,ry+7,SV_ITEMS[sv_st.res[i].item].title,TEXT,bg);
            text(rx+48,ry+26,sv_page_label(pg),DIM,bg);
        }
    } else {
        SetUI u;settings_ui_init(&u,w,&L,1,scroll);
        settings_page(&u,sv_st.page);
    }
    clip_reset();
    /* scrollbar */
    { SvRect t;
      if(sv_thumb(&L,content_h,scroll,&t)){
          int hov=in_box(mouse_x,mouse_y,x+t.x,y+t.y,t.w,t.h)||sv_drag;
          rect_round(x+t.x+2,y+t.y,t.w-4,t.h,3,hov?DIM:BORDER);
      } }
    if(youdo_open)draw_youdo_overlay(x,y,cw,ch);
}

static void open_settings(void){
    int i=find_win(WIN_SETTINGS);
    if(i>=0){wins[i].visible=1;wins[i].minimized=0;wm_focus(i);settings_win_idx=i;}
    else{
        settings_win_idx=wm_new(WIN_SETTINGS,160,90,SV_DEF_W,SV_DEF_H+TITLEBAR_H,"Settings",0x58A6FF);
        if(settings_win_idx>=0){wins[settings_win_idx].min_w=SV_MIN_W;wins[settings_win_idx].min_h=SV_MIN_H+TITLEBAR_H;}
    }
}
/* ═══ SHA-256 ═══════════════════════════════════════════════════ */
