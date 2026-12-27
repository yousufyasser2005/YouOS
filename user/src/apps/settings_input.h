/* ---- Settings: actions and input (placed here because they need the account and File Manager code above) ---- */
static void settings_account_setup(void){
    if(current_uid!=0&&!session_elevated){youdo_open=1;youdo_pw_len=0;youdo_pw[0]=0;youdo_err[0]=0;youdo_show=0;}
    else acct_setup_run(0);
}
/* Settings -> Personalization -> Choose picture...: the picture chooser (a File Manager window in chooser mode). */
static void settings_choose_picture(void){open_picture_chooser();}
static void settings_layout(const Win*w,SvLayout*L){sv_layout(w->w,w->h-TITLEBAR_H,L);}
static void settings_click(Win*w){
    if(!sv_inited){sv_init(&sv_st);sv_inited=1;}
    SvLayout L;settings_layout(w,&L);
    int x=w->x,y=w->y+TITLEBAR_H,rx=mouse_x-x,ry=mouse_y-y;
    int ph=settings_page_height(w,&L,sv_st.page);
    int ch2=sv_cur_content_h(&sv_st,ph);
    SvHit h=sv_hit(&L,&sv_st,ph,rx,ry);
    if(h.kind==SV_H_THUMB){SvRect t;sv_thumb(&L,ch2,sv_cur_scroll(&sv_st),&t);sv_drag=1;sv_drag_off=ry-t.y;return;}
    if(h.kind==SV_H_SEARCH){
        sv_click(&sv_st,&L,ph,rx,ry);                                   /* focus */
        le_click(&sv_st.q,le_col_at(&sv_st.q,rx-(L.search.x+32),15),click_shift());
        return;
    }
    if(h.kind==SV_H_BODY&&!sv_searching(&sv_st)){
        sv_st.q_focus=0;
        SetUI u;settings_ui_init(&u,w,&L,2,sv_cur_scroll(&sv_st));
        settings_page(&u,sv_st.page);
        return;
    }
    sv_click(&sv_st,&L,ph,rx,ry);
}
static void settings_key(int wi,int ch,int shift,int ctrl){
    if(!sv_inited){sv_init(&sv_st);sv_inited=1;}
    SvLayout L;settings_layout(&wins[wi],&L);
    sv_key(&sv_st,&L,ch,shift,ctrl);
}
static void settings_wheel(int wi,int delta){
    if(!sv_inited)return;
    Win*w=&wins[wi];SvLayout L;settings_layout(w,&L);
    int ph=settings_page_height(w,&L,sv_st.page);
    sv_wheel(&sv_st,&L,ph,-delta);                                      /* the wheel reports + for "up" */
}
static void settings_drag_update(int held){
    if(!sv_drag)return;
    if(!held||settings_win_idx<0){sv_drag=0;return;}
    Win*w=&wins[settings_win_idx];SvLayout L;settings_layout(w,&L);
    int ph=settings_page_height(w,&L,sv_st.page),ch2=sv_cur_content_h(&sv_st,ph);
    SvRect t;sv_thumb(&L,ch2,sv_cur_scroll(&sv_st),&t);
    int ry=mouse_y-(w->y+TITLEBAR_H);
    sv_set_scroll(&sv_st,sv_scroll_from_y(&L,ch2,ry-sv_drag_off+t.h/2));
}

