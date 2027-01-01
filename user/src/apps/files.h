/* forward declarations for things defined further down */
static int xfer_begin(const char*src,const char*dst,int is_dir,const char*name);
static int xfer_begin_delete(const char*path,int is_dir,const char*name);
#include "trash.h"
static unsigned char g_fm_side_menu[MAX_WINDOWS];  /* the open menu belongs to the sidebar's Trash row */
static unsigned char g_fm_forever[MAX_WINDOWS];   /* the open Delete dialog skips the Trash */
static char g_tr_msg1[96],g_tr_msg2[96];          /* dialog 5: why something was not done */
static unsigned long long g_tr_sizes[MS_MAX];
static FsEnt fm_perm[FM_MAX];
static unsigned short fm_org_tmp[FM_MAX],fm_ord[FM_MAX],fm_ord_tmp[FM_MAX],fm_hit[LI_MAX_FILES];
static unsigned fm_lib_count[LIB_COUNT];
static unsigned long long fm_counts_stamp=~0ULL;

static void fm_ecopy(FsEnt*d,const FsEnt*s){
    for(int k=0;k<32;k++)d->name[k]=s->name[k];
    d->size=s->size;d->mtime=s->mtime;d->ctime=s->ctime;d->is_dir=s->is_dir;
    for(int k=0;k<7;k++)d->pad[k]=0;
}
static void fm_key_fsent(const void*base,int idx,FmKey*o){
    const FsEnt*e=(const FsEnt*)base;
    o->name=e[idx].name;o->size=e[idx].size;o->mtime=e[idx].mtime;o->ctime=e[idx].ctime;o->is_dir=e[idx].is_dir;
}
static int fm_search_active(void){return fm_query_active(FV.sbuf);}
static int fm_in_trash(void){return FV.mode==FMV_TRASH;}
static int fm_result_mode(void){return FV.mode==FMV_LIBRARY||FV.mode==FMV_TRASH||fm_search_active();}
static unsigned long long fm_index_stamp(void){return ((unsigned long long)g_li.walks<<40)^((unsigned long long)g_li.nfiles<<8)^(unsigned long long)g_li.state;}

/* The window's layout for its current size and view. The details panel opens when you first select something and then
 * stays (so the grid does not reflow under the pointer on every click) until the (i) button closes it. */
static void fm_layout(int wi,FmLayout*L){
    Win*w=&wins[wi];
    int ch=w->h-TITLEBAR_H;if(fm_states[wi].chooser!=CH_F_NONE)ch=ch_body_h(ch);          /* the chooser footer takes the bottom rows */
    fmv_layout(L,w->w,ch,fmv_states[wi].view,fmv_states[wi].details);
}

/* ---- paths: every file operation asks these two, never builds a path itself ---- */
/* The folder (relative to /ycfs, "" = the disk) that entry i lives in. */
static void fm_entry_rel_dir(int i,char*out,int cap){
    if(!fm_result_mode()){fmv_pcopy(out,fm_path,cap);return;}
    if(fm_in_trash()){                                  /* where the item really is: .trash/<id> */
        int k=(i>=0&&i<fm_count)?(int)fm_origin[i]:-1;
        if(k<0||k>=g_tr_n){out[0]=0;return;}
        int p=fmz_put_str(out,0,".trash/");p=fmz_put_u64(out,p,g_tr[k].id);out[p]=0;return;
    }
    int f=(i>=0&&i<fm_count)?(int)fm_origin[i]:-1;
    if(f<0||f>=g_li.nfiles){out[0]=0;return;}
    char p[220];li_path(&g_li,g_li.files[f].parent,p,(int)sizeof p);fmv_rel(p,out,cap);
}
/* The folder to SHOW for entry i: for something in the Trash, where it came from. */
static void fm_entry_shown_dir(int i,char*out,int cap){
    if(fm_in_trash()&&i>=0&&i<fm_count&&(int)fm_origin[i]<g_tr_n){fmv_pcopy(out,g_tr[fm_origin[i]].from,cap);return;}
    fm_entry_rel_dir(i,out,cap);
}
static void fm_entry_full(int i,char*out,int cap){char rel[220];fm_entry_rel_dir(i,rel,(int)sizeof rel);fm_build_path(out,cap,rel,fm_entries[i].name);}
/* A new name next to entry i (same folder): used by Rename. */
static void fm_entry_sibling(int i,const char*name,char*out,int cap){char rel[220];fm_entry_rel_dir(i,rel,(int)sizeof rel);fm_build_path(out,cap,rel,name);}
/* What identifies entry i across a reload: its name in a folder, its full path in results. */
static void fm_entry_key(int i,char*out){if(fm_result_mode())fm_entry_full(i,out,200);else fmv_pcopy(out,fm_entries[i].name,200);}

/* ---- loading ---- */
static void fm_sort_current(void){
    int n=fm_count;if(n<2)return;
    FmSort s={FV.sort_key,FV.sort_desc,1};
    for(int i=0;i<n;i++)fm_ord[i]=(unsigned short)i;
    fm_sort(fm_entries,fm_key_fsent,fm_ord,n,s,fm_ord_tmp);
    for(int i=0;i<n;i++){fm_ecopy(&fm_perm[i],&fm_entries[fm_ord[i]]);fm_org_tmp[i]=fm_origin[fm_ord[i]];}
    for(int i=0;i<n;i++){fm_ecopy(&fm_entries[i],&fm_perm[i]);fm_origin[i]=fm_org_tmp[i];}
}
/* A chooser lists folders and the files its filter accepts; everything else is dropped right after loading (so sorting,
 * the scrollbar, the status line and keyboard navigation all see only what can be seen). */
static void fm_filter_chooser(void){
    int f=fm_chooser;if(f==CH_F_NONE)return;
    int c=0;
    for(int i=0;i<fm_count;i++){
        if(!ch_keep(f,fm_entries[i].is_dir,fm_entries[i].name))continue;
        if(c!=i){fm_ecopy(&fm_entries[c],&fm_entries[i]);fm_origin[c]=fm_origin[i];}
        c++;
    }
    fm_count=c;
}
static void fm_load_folder(void){
    char full[220];fm_build_path(full,sizeof(full),fm_path,"");
    int fl=slen(full);if(fl>0&&full[fl-1]=='/')full[fl-1]=0;
    long n=sys_readdir3(full,fm_entries,FM_MAX,0);
    if(n<0){                                           /* not /ycfs (or the extended listing is unavailable): the old listing */
        static Dirent old[MAX_FILES];
        long m=sys_readdir2(full,old,MAX_FILES);if(m<0)m=0;
        for(long i=0;i<m;i++){
            for(int k=0;k<32;k++)fm_entries[i].name[k]=old[i].name[k];
            fm_entries[i].size=old[i].size;fm_entries[i].mtime=0;fm_entries[i].ctime=0;fm_entries[i].is_dir=old[i].is_dir;
        }
        n=m;
    }
    fm_count=(int)n;FV.trunc=(n>=FM_MAX);
    if(!fm_path_len){                                   /* the Trash has its own place in the sidebar */
        int c=0;
        for(int i=0;i<fm_count;i++){
            if(fmv_pstreq(fm_entries[i].name,".trash"))continue;
            if(c!=i)fm_ecopy(&fm_entries[c],&fm_entries[i]);
            c++;
        }
        fm_count=c;
    }
    for(int i=0;i<fm_count;i++)fm_origin[i]=0;
    fm_filter_chooser();
}
static void fm_load_trash(void){
    tr_scan();
    int c=0;
    for(int k=0;k<g_tr_n&&c<FM_MAX;k++,c++){
        for(int q=0;q<32;q++)fm_entries[c].name[q]=g_tr[k].name[q];
        fm_entries[c].size=g_tr[k].size;fm_entries[c].mtime=g_tr[k].mtime;fm_entries[c].ctime=g_tr[k].ctime;
        fm_entries[c].is_dir=g_tr[k].is_dir;fm_origin[c]=(unsigned short)k;
    }
    fm_count=c;FV.trunc=0;FV.seq=sys_fsseq();
}
static void fm_load_results(void){
    if(fm_in_trash()){fm_load_trash();return;}
    int lib=FV.mode==FMV_LIBRARY?FV.lib:LIB_RECENT,scoped=(FV.mode==FMV_FOLDER);
    int total=li_query(&g_li,lib,FV.sbuf,fm_hit,LI_MAX_FILES),n=total<LI_MAX_FILES?total:LI_MAX_FILES;
    char prefix[220];int pl=0;
    if(scoped){fm_build_path(prefix,sizeof(prefix),fm_path,"");pl=slen(prefix);}   /* "/ycfs/" or "/ycfs/a/b/" */
    int c=0;
    for(int k=0;k<n&&c<FM_MAX;k++){
        int f=fm_hit[k];
        if(scoped){                                    /* a search inside a folder only keeps files below it */
            char fp[220];li_file_path(&g_li,f,fp,(int)sizeof fp);
            int ok=1;for(int q=0;q<pl;q++)if(fp[q]!=prefix[q]){ok=0;break;}
            if(!ok)continue;
        }
        for(int q=0;q<32;q++)fm_entries[c].name[q]=g_li.files[f].name[q];
        fm_entries[c].size=g_li.files[f].size;fm_entries[c].mtime=g_li.files[f].mtime;fm_entries[c].ctime=g_li.files[f].ctime;
        fm_entries[c].is_dir=0;fm_origin[c]=(unsigned short)f;c++;
    }
    fm_count=c;FV.trunc=(!scoped&&total>c);
    fm_filter_chooser();
}
/* Rebuilds the list. keep_view = the user did not navigate (an index update, a change on disk, a re-sort): the
 * selection and the scroll position are kept. */
static void fm_fill(int keep_view){
    char key[200];int had=0;key[0]=0;
    if(keep_view&&fm_selected>=0&&fm_selected<fm_count){fm_entry_key(fm_selected,key);had=1;}
    else if(FV.has_sel_key){fmv_pcopy(key,FV.sel_key,200);had=1;}
    FV.has_sel_key=0;
    /* A reload nobody asked for (files changing during a copy) must not forget the first half of a double-click.
     * The entry is found again by its key, as its row may change. */
    char clicked[200];int had_click=0;
    if(keep_view&&fm_last_fi>=0&&fm_last_fi<fm_count){fm_entry_key(fm_last_fi,clicked);had_click=1;}
    int old_scroll=fm_scroll;
    if(fm_result_mode())fm_load_results();else fm_load_folder();
    fm_sort_current();
    fm_selected=-1;
    if(had)for(int i=0;i<fm_count;i++){char k2[200];fm_entry_key(i,k2);if(fmv_pstreq(k2,key)){fm_selected=i;break;}}
    fm_last_fi=-1;
    if(had_click)for(int i=0;i<fm_count;i++){char k2[200];fm_entry_key(i,k2);if(fmv_pstreq(k2,clicked)){fm_last_fi=i;break;}}
    if(fm_last_fi<0)fm_last_tick=0;
    FmLayout L;fm_layout(fm_current,&L);
    fm_scroll=keep_view?fmv_scroll_clamp(&L,fm_count,old_scroll):0;
    if(fm_selected>=0){fm_layout(fm_current,&L);fm_scroll=fmv_reveal(&L,fm_count,fm_scroll,fm_selected);}
    FV.stamp=fm_index_stamp();
}
static void fm_load(void){
    fm_paste_err[0]=0;
    if(!fm_loaded&&fm_chooser==CH_F_NONE)                       /* a new window opens in the view last chosen */
        FV.view=cs_get_int(&g_cfg,"fm_view",FMV_LIST,0,1)==FMV_GRID?FMV_GRID:FMV_LIST;
    fm_fill(0);
    fm_del_confirm=0;fm_ctx_open=0;fm_dialog=0;fm_dlg_has_err=0;fm_loaded=1;
}
/* Once per frame: drives the library index and rebuilds any window whose results or folder changed. */
static void fm_index_frame(void){
    int any=0;
    for(int k=0;k<win_count;k++)if(wins[k].id==WIN_FILES&&wins[k].visible&&!wins[k].minimized){any=1;break;}
    if(!any)return;
    {static unsigned long long seen=~0ULL;static u64 next;      /* not during a transfer: the disk changes all the time */
     if(g_now_ticks>=next&&!ftj_active()&&!xfer_remote){
        unsigned long long s=sys_fsseq();
        if(s!=seen){seen=s;next=g_now_ticks+50;tr_summary();}
     }
    }
    li_poll(&g_li,sys_fsseq(),g_now_ticks,xfer_remote);
    for(int k=0;k<3&&g_li.state==LI_SCANNING;k++)li_step(&g_li,li_sys_list,0);
    unsigned long long st=fm_index_stamp();
    if(st!=fm_counts_stamp){
        fm_counts_stamp=st;
        for(int l=0;l<LIB_COUNT;l++)fm_lib_count[l]=0;
        for(int f=0;f<g_li.nfiles;f++){fm_lib_count[LIB_RECENT]++;for(int l=0;l<LIB_KINDS;l++)if((g_li.files[f].mask>>l)&1)fm_lib_count[l]++;}
    }
    int sv=fm_current;
    for(int k=0;k<win_count;k++){
        if(wins[k].id!=WIN_FILES||!wins[k].visible||!fml_states[k].loaded)continue;
        fm_current=k;
        if(fm_in_trash()){
            if(sys_fsseq()!=FV.seq&&!fm_dialog&&!fm_ctx_open&&!FV.sb_drag)fm_fill(1);
        }else if(fm_result_mode()){
            if(FV.stamp!=st&&!fm_dialog)fm_fill(1);
        /* a plain folder: look for changes on disk at most every 0.3 s -- every 2 s during a transfer, when the
         * disk changes all the time and each listing waits behind its writes */
        }else if(g_now_ticks-FV.seq_tick>=((ftj_active()||xfer_remote)?200u:30u)){
            FV.seq_tick=g_now_ticks;
            unsigned long long s=sys_fsseq();
            if(s!=FV.seq){FV.seq=s;if(!fm_dialog&&!fm_ctx_open&&!FV.sb_drag)fm_fill(1);}
        }
    }
    fm_current=sv;
}

/* ---- navigation ---- */
static void fm_goto(int mode,int lib,const char*path,int record){
    FV.mode=mode;FV.lib=lib;
    fmv_pcopy(fm_path,mode==FMV_FOLDER?path:"",200);fm_path_len=slen(fm_path);
    le_init(&FV.le,FV.sbuf,(int)sizeof FV.sbuf,0);FV.search_focus=0;
    if(record){FmPlace p;fmv_place_set(&p,mode,lib,fm_path);fmh_push(&FV.hist,&p);}
    fm_load();
}
static void fm_go_up(void){
    char par[200];
    if(FV.mode!=FMV_FOLDER&&!fm_search_active())return;
    if(FV.mode==FMV_FOLDER&&fm_search_active()){fm_goto(FMV_FOLDER,0,fm_path,0);return;}      /* leave the search results first */
    if(fmv_parent(fm_path,par,(int)sizeof par))fm_goto(FMV_FOLDER,0,par,1);
}
static void fm_go_back(void){const FmPlace*p=fmh_back(&FV.hist);if(p)fm_goto(p->mode,p->lib,p->path,0);}
static void fm_go_fwd(void){const FmPlace*p=fmh_fwd(&FV.hist);if(p)fm_goto(p->mode,p->lib,p->path,0);}
static void fm_set_view(int view){
    if(FV.view==view)return;
    FV.view=view;
    if(fm_chooser==CH_F_NONE){cs_set_int(&g_cfg,"fm_view",view);cfg_save();}   /* the next window, and next boot */
    FmLayout L;fm_layout(fm_current,&L);
    fm_scroll=fmv_reveal(&L,fm_count,0,fm_selected);
}
static void fm_set_sort(int key){
    if(FV.sort_key==key)FV.sort_desc=!FV.sort_desc;else{FV.sort_key=key;FV.sort_desc=(key==FMS_MODIFIED||key==FMS_CREATED||key==FMS_SIZE);}   /* dates and sizes start newest / biggest first */
    fm_fill(1);
}

/* ---- opening things ---- */
static int fm_name_has_ext(const char*n,const char*ext){
    char e[LIB_EXT_MAX+1];if(lib_extension(n,e)==0)return 0;
    return fmv_pstreq(e,ext);
}
static int fm_is_text_name(const char*n){
    static const char*const t[]={"txt","md","log","c","h","cpp","hpp","py","js","json","xml","html","htm","css","ini","cfg","conf","csv","tsv","yaml","yml","sh","asm","s","mk","meson","toml","sql",0};
    for(int i=0;t[i];i++)if(fm_name_has_ext(n,t[i]))return 1;
    return 0;
}
static int fm_is_zip_name(const char*n){return fm_name_has_ext(n,"zip");}
static int fm_is_media_name(const char*n){
    return fm_name_has_ext(n,"wav")||fm_name_has_ext(n,"mp3")||fm_name_has_ext(n,"flac")||fm_name_has_ext(n,"png")||fm_name_has_ext(n,"jpg")||fm_name_has_ext(n,"jpeg")||fm_name_has_ext(n,"ymjp")||fm_name_has_ext(n,"gif")||fm_name_has_ext(n,"webp");
}
static int fm_is_image_name(const char*n){return ch_is_image_name(n);}
/* The right-click menu for the current selection (a picture also gets "Set as wallpaper"). */
/* ---- multi-selection (msel.h) ---- */
static MSel g_msel[MAX_WINDOWS];
typedef struct { char path[220]; u8 is_dir; } PathItem;
static PathItem g_q[MS_MAX];                       /* the running queue */
static PathItem g_pick[MS_MAX];static int g_npick=0;   /* what the Delete dialog asks about */
static PathItem g_clips[MS_MAX];static int g_nclips=0; /* copied / cut selection (0: the single-item clipboard) */
static char g_qdst[220];
static unsigned long long fm_hash_at(int i){char p[220];fm_entry_full(i,p,(int)sizeof p);return ms_hash(p);}
/* Is there a selection of its own (the primary item is a member)? */
static int fm_multi(void){
    MSel*m=&g_msel[fm_current];
    if(!m->n)return 0;
    if(fm_selected<0||fm_selected>=fm_count||!ms_has(m,fm_hash_at(fm_selected))){ms_clear(m);return 0;}
    return 1;
}
static int fm_is_sel(int i){return i==fm_selected||(fm_multi()&&ms_has(&g_msel[fm_current],fm_hash_at(i)));}
static int fm_sel_list(PathItem*out){              /* the selected entries, in listing order */
    int n=0,multi=fm_multi();
    for(int i=0;i<fm_count&&n<MS_MAX;i++){
        if(!(i==fm_selected||(multi&&ms_has(&g_msel[fm_current],fm_hash_at(i)))))continue;
        fm_entry_full(i,out[n].path,(int)sizeof out[n].path);out[n].is_dir=fm_entries[i].is_dir;n++;
    }
    return n;
}
static int fm_sel_count(void){
    if(!fm_multi())return fm_selected>=0&&fm_selected<fm_count?1:0;
    int n=0;for(int i=0;i<fm_count;i++)n+=fm_is_sel(i);
    return n;
}
static void fm_select_one(int i){ms_clear(&g_msel[fm_current]);fm_selected=i;}
static void fm_seed(void){                         /* start a set from the single selection */
    MSel*m=&g_msel[fm_current];
    if(!fm_multi()){ms_clear(m);if(fm_selected>=0&&fm_selected<fm_count){m->anchor=fm_hash_at(fm_selected);ms_add(m,m->anchor);}}
}
static void fm_toggle(int i){                      /* Ctrl+click */
    fm_seed();
    MSel*m=&g_msel[fm_current];unsigned long long h=fm_hash_at(i);
    if(ms_has(m,h)){
        ms_remove(m,h);
        if(fm_selected==i){fm_selected=-1;for(int k=0;k<fm_count;k++)if(ms_has(m,fm_hash_at(k))){fm_selected=k;break;}}
    }else{ms_add(m,h);fm_selected=i;}
    m->anchor=h;
}
static void fm_range(int i,int add){               /* Shift+click / Shift+arrows: anchor .. i */
    fm_seed();
    MSel*m=&g_msel[fm_current];int a=-1;
    for(int k=0;m->n&&k<fm_count;k++)if(fm_hash_at(k)==m->anchor){a=k;break;}
    if(a<0){a=i;m->anchor=fm_hash_at(i);}
    if(!add)ms_clear(m);
    for(int k=a<i?a:i;k<=(a<i?i:a);k++)ms_add(m,fm_hash_at(k));
    fm_selected=i;
}
static void fm_select_all(void){
    MSel*m=&g_msel[fm_current];
    if(!fm_count)return;
    ms_clear(m);for(int i=0;i<fm_count;i++)ms_add(m,fm_hash_at(i));
    if(fm_selected<0||fm_selected>=fm_count)fm_selected=0;
    m->anchor=fm_hash_at(fm_selected);
}
static const char* fm_base(const char*p){const char*b=p;for(;*p;p++)if(*p=='/')b=p+1;return b;}
static void fm_q_error(const char*why){notif_add("File transfer",why);}
static void fm_queue_start(int kind,const PathItem*src,int n,const char*dstdir){
    for(int i=0;i<n;i++)g_q[i]=src[i];
    fmv_pcopy(g_qdst,dstdir,(int)sizeof g_qdst);
    g_qkind=kind;g_qi=0;g_qn=n;
}
/* Once per frame: when no transfer is running, take the next item (or a run of up to 32 files to delete). */
/* Trash moves and restores are renames, so they need no transfer job: one a frame, so a big selection cannot freeze. */
enum { FMQ_TRASH = 100, FMQ_RESTORE = 101 };
static int g_q_failed;
static void fm_trash_step(void){
    if(g_qi<g_qn){
        PathItem*it=&g_q[g_qi];
        if(g_qkind==FMQ_TRASH){
            if(ft_exists(it->path)&&tr_put(it->path,g_tr_sizes[g_qi])!=0)g_q_failed++;
        }else{
            unsigned id=tr_id_of(it->path);
            if(id&&tr_restore(id)!=0)g_q_failed++;
        }
        g_qi++;
    }
    if(g_qi>=g_qn){
        g_qn=0;xfer_refresh_filemanagers();
        if(g_q_failed)notif_add("Trash",g_qkind==FMQ_TRASH?"Some items could not be moved to Trash"
                                :"Not restored: the name is taken, or no access");
    }
}
/* Queues what is in the Trash (the folder, then its note) for deletion for good. */
static int fm_trash_queue(int n,unsigned id){
    if(n+2>MS_MAX)return n;
    tr_path(g_q[n].path,id,"");g_q[n].is_dir=1;n++;
    tr_path(g_q[n].path,id,".i");g_q[n].is_dir=0;n++;
    return n;
}
static void fm_trash_run(int n){
    if(!n)return;
    fmv_pcopy(g_qdst,"",(int)sizeof g_qdst);g_qkind=FTK_DELETE;g_qi=0;g_qn=n;
}
/* Once a minute: what has been in the Trash longer than the chosen number of days goes. */
static u64 g_tr_next;
static void fm_trash_expire(void){
    if(g_now_ticks<g_tr_next||g_qn||ftj_active()||xfer_remote)return;
    g_tr_next=g_now_ticks+6000;
    int on,days;tr_auto_get(&on,&days);
    unsigned long long now=tr_now();
    if(!on||now<1700000000ULL)return;                  /* a clock that is not set deletes nothing */
    tr_scan();
    int n=0;
    for(int k=0;k<g_tr_n;k++)
        if(g_tr[k].at+(unsigned long long)days*86400ULL<=now)n=fm_trash_queue(n,g_tr[k].id);
    fm_trash_run(n);
    if(n)notif_add("Trash","Removing items older than the auto-delete limit");
}
static void fm_queue_pump(void){
    fm_trash_expire();
    if(g_qn&&(g_qkind==FMQ_TRASH||g_qkind==FMQ_RESTORE)){fm_trash_step();return;}
    if(!g_qn||ftj_active()||xfer_remote)return;
    if(g_qi>=g_qn){
        g_qn=0;xfer_hide_window();xfer_refresh_filemanagers();
        notif_add("File transfer",g_qkind==FTK_DELETE?"Selected items deleted":"Selected items copied");
        return;
    }
    PathItem*it=&g_q[g_qi];
    if(g_qkind==FTK_DELETE){
        if(!ft_exists(it->path)){g_qi++;return;}                  /* already gone with a selected parent */
        if(it->is_dir){
            g_qi++;
            if(xfer_begin_delete(it->path,1,fm_base(it->path))!=0){g_qn=0;fm_q_error(ft_err);xfer_refresh_filemanagers();}
            return;
        }
        const char*list[UNLINKV_MAX_PATHS];static char pack[UNLINKV_MAX_BYTES];int k=0,len=0;
        while(g_qi+k<g_qn&&k<UNLINKV_MAX_PATHS){
            PathItem*f=&g_q[g_qi+k];int l=slen(f->path)+1;
            if(f->is_dir||len+l>UNLINKV_MAX_BYTES||!ft_exists(f->path))break;
            list[k]=pack+len;for(int q=0;q<l;q++)pack[len+q]=f->path[q];
            len+=l;k++;
        }
        long done=(long)sys_unlink_many(pack,(unsigned long)len,k);
        if(done<0){done=0;while(done<k&&(long)sys_unlink(list[done])==0)done++;}
        g_qi+=(int)done;
        if(done<k){g_qn=0;fm_q_error("could not delete every item");xfer_refresh_filemanagers();}
        else xfer_refresh_filemanagers();
        return;
    }
    g_qi++;
    const char*name=fm_base(it->path);char dname[40],dpath[220];int di=0;
    fm_build_path(dpath,sizeof dpath,g_qdst,name);
    if(ft_exists(dpath)){const char*c="copy_";while(*c)dname[di++]=*c++;}
    di+=u8_copy(dname+di,39-di,name,38);
    fm_build_path(dpath,sizeof dpath,g_qdst,dname);
    const char*why=0;
    if(!ft_exists(it->path))why="source no longer exists";
    else if(ft_exists(dpath))why="copy_ name already exists here";
    else if(xfer_begin(it->path,dpath,it->is_dir,dname)!=0)why=ft_err;
    if(why){g_qn=0;fm_q_error(why);xfer_hide_window();xfer_refresh_filemanagers();}
}
static int fm_menu_build(FmMenuItem*mi,int result,int sel){
    if(g_fm_side_menu[fm_current]||fm_in_trash()){      /* the Trash's menus: on an item, or about the Trash itself */
        int item=!g_fm_side_menu[fm_current]&&sel>=0;
        mi[0].id=item?FMX_RESTORE:FMX_EMPTY;mi[0].enabled=item?1:g_tr_side_n>0;
        mi[1].id=item?FMX_DELETE:FMX_AUTODEL;mi[1].enabled=1;
        return 2;
    }
    int img=sel>=0&&sel<fm_count&&!fm_entries[sel].is_dir&&fm_is_image_name(fm_entries[sel].name);
    int n=fmv_menu_build_ex(mi,result,sel>=0,fm_has_clip,img);
    if(sel>=0&&sel<fm_count&&!fm_entries[sel].is_dir&&fm_is_zip_name(fm_entries[sel].name)&&n<FMV_MENU_MAX){
        for(int q=n;q>1;q--)mi[q]=mi[q-1];                          /* right under Open */
        mi[1].id=FMX_EXTRACT;mi[1].enabled=1;n++;
    }
    if(sel>=0&&fm_sel_count()>1)for(int q=0;q<n;q++){int id=mi[q].id;if(id==FMX_OPEN||id==FMX_OPENLOC||id==FMX_WALLPAPER||id==FMX_EXTRACT||id==FMX_RENAME||id==FMX_PROPS)mi[q].enabled=0;}
    return n;
}
/* "Extract here": into a new folder beside the archive, named after it ("photos.zip" -> "photos", then "photos 2" ...). */
static void fm_extract(int i){
    if(i<0||i>=fm_count||fm_entries[i].is_dir||!fm_is_zip_name(fm_entries[i].name))return;
    if(g_qn){fm_q_error("the previous transfer is still finishing");return;}
    char src[220],dst[220],stem[32],name[32];
    fm_entry_full(i,src,(int)sizeof src);
    int sl=slen(fm_entries[i].name)-4;if(sl>27)sl=27;               /* room for " 99" within 31 bytes */
    while(sl>0&&((unsigned char)fm_entries[i].name[sl]&0xC0)==0x80)sl--; /* not inside a UTF-8 character */
    for(int k=0;k<sl;k++)stem[k]=fm_entries[i].name[k];
    stem[sl]=0;
    for(int n=1;;n++){
        int p=fmz_put_str(name,0,stem);
        if(n>1){name[p++]=' ';p=fmz_put_u64(name,p,(u64)n);}
        name[p]=0;
        fm_entry_sibling(i,name,dst,(int)sizeof dst);
        if(!ft_exists(dst))break;
        if(n>=99){fm_q_error("too many folders with this name");return;}
    }
    if(xfer_begin_unzip(src,dst,fm_entries[i].name)!=0)fm_q_error(ft_err);
    fm_fill(1);
}
static void fm_open_item(int i){
    if(i<0||i>=fm_count)return;
    char*n=fm_entries[i].name;
    if(fm_entries[i].is_dir){
        char np[200];int ni=0;
        for(int k=0;fm_path[k]&&ni<190;k++)np[ni++]=fm_path[k];
        if(ni>0)np[ni++]='/';
        for(int k=0;n[k]&&ni<199;k++)np[ni++]=n[k];
        np[ni]=0;fm_goto(FMV_FOLDER,0,np,1);return;
    }
    char full[220];fm_entry_full(i,full,(int)sizeof full);
    if(fm_is_text_name(n))open_notepad_p(n,full);
    else if(fm_is_media_name(n))open_media_player(full,n);
    else if(fm_is_zip_name(n))notif_add("ZIP archive","Right-click it and choose Extract here.");
    else{char t[40];int q=fmz_put_str(t,0,"Cannot open ");q+=u8_copy(t+q,40-q,n,39);notif_add(t,"No program can open this kind of file yet.");}
}
/* ---- chooser: what Select, Enter and a double-click do ---- */
static int fm_chooser_can_pick(void){
    int sel=fm_selected,has=(sel>=0&&sel<fm_count);
    return ch_can_pick(fm_chooser,has,has?fm_entries[sel].is_dir:0,has?fm_entries[sel].name:"");
}
/* Applies the selected picture as the wallpaper. The window closes only when that worked: a refused picture (too big,
 * an unsupported type) leaves the chooser open with the reason shown as a notification, so another one can be tried. */
static void fm_chooser_pick(int wi){
    fm_current=wi;
    if(!fm_chooser_can_pick())return;
    char full[220];fm_entry_full(fm_selected,full,(int)sizeof full);
    if(wall_set(full))wm_close(wi);
}
/* Open the entry: in a chooser a double-click / Enter picks a picture, in a normal window it opens the file or folder. */
static void fm_message(const char*a,const char*b){
    fmv_pcopy(g_tr_msg1,a,(int)sizeof g_tr_msg1);fmv_pcopy(g_tr_msg2,b,(int)sizeof g_tr_msg2);
    fm_dialog=5;
}
static void fm_activate(int i){
    if(fm_in_trash()&&i>=0){fm_message("This item is in the Trash.","Restore it first to open it.");return;}
    if(fm_chooser!=CH_F_NONE){
        if(i<0||i>=fm_count)return;
        if(fm_entries[i].is_dir){fm_open_item(i);return;}
        fm_selected=i;
        if(ch_dblclick(fm_chooser,fm_chooser_can_pick())==CH_A_PICK)fm_chooser_pick(fm_current);
        return;                                           /* never hand a file to the viewer from a chooser */
    }
    fm_open_item(i);
}
/* "Open file location": go to the folder the entry lives in, with the file selected. */
static void fm_open_location(int i){
    if(i<0||i>=fm_count)return;
    char rel[220],nm[40];fm_entry_rel_dir(i,rel,(int)sizeof rel);fmv_pcopy(nm,fm_entries[i].name,40);
    fmv_pcopy(FV.sel_key,nm,200);FV.has_sel_key=1;
    fm_goto(FMV_FOLDER,0,rel,1);
}

/* ---- the actions behind the menu and the keyboard (the bodies are the v28 ones, only the paths changed) ---- */
/* Delete, confirmed: check the Trash has room for all of it, then move; nothing moves if any of it does not fit. */
static void fm_to_trash(const PathItem*src,int n){
    unsigned long long cap=tr_cap(),sum=0;
    if(!cap){fm_message("The disk size cannot be read.","Shift+Delete removes it for good.");return;}
    tr_scan();
    if(g_tr_n+n>TR_MAX){fm_message("The Trash holds too many items.","Empty it, or press Shift+Delete.");return;}
    for(int i=0;i<n;i++){
        unsigned long long sz;
        if(!tr_measure(src[i].path,src[i].is_dir,&sz,cap)){
            fm_message("Could not work out how big it is.","Nothing was deleted.");return;}
        if(sz>cap){
            char a[96],b[96],c[24];int p=0;a[p++]='"';p=fmz_put_str(a,p,fm_base(src[i].path));p=fmz_put_str(a,p,"\" is too big.");a[p]=0;
            fmz_size(cap,c);p=fmz_put_str(b,0,"Trash limit: ");p=fmz_put_str(b,p,c);b[p]=0;
            fm_message(a,b);return;
        }
        g_tr_sizes[i]=sz;sum+=sz;
    }
    if(g_tr_used+sum>cap){fm_message("Trash does not have enough space.","Empty it, or press Shift+Delete.");return;}
    fm_queue_start(FMQ_TRASH,src,n,"");g_q_failed=0;
    fm_trash_step();                                   /* one item is done at once */
}
/* Disk bytes a copy of `path` would take: whole blocks for each file, one for each folder. Stops counting once
 * past `stop`. 0 = could not look. */
static int fm_blocks(char*path,int len,int is_dir,int depth,u64 bs,u64*sum,u64 stop){
    if(!is_dir){
        int fd=sys_open(path,0);if(fd<0)return 0;
        long long n=sys_fsize(fd);sys_close(fd);
        if(n<0)return 0;
        *sum+=((u64)n+bs-1)/bs*bs;return 1;
    }
    if(depth>=24)return 0;
    *sum+=bs;
    FsEnt page[4];
    for(long skip=0;;){
        long n=sys_readdir3(path,page,4,skip);if(n<0)return 0;
        for(long i=0;i<n&&*sum<=stop;i++){
            if(!page[i].is_dir){*sum+=((u64)page[i].size+bs-1)/bs*bs;continue;}
            int p=len;path[p++]='/';
            for(int k=0;page[i].name[k]&&p<218;k++)path[p++]=page[i].name[k];
            path[p]=0;
            if(!fm_blocks(path,p,1,depth+1,bs,sum,stop))return 0;
            path[len]=0;
        }
        skip+=n;if(n<4||*sum>stop)return 1;
    }
}
/* Before a copy starts: will all of it fit? Says so and returns 0 if not. When the sizes cannot be read the copy is
 * allowed, and fails later as it would have. */
static int fm_copy_fits(const PathItem*src,int n){
    FsStat fs;zero_bytes(&fs,sizeof fs);
    if(sys_fsstat(&fs)!=0||!fss_valid(&fs))return 1;
    u64 free=fss_free_bytes(&fs),bs=fs.block_size,need=0;
    for(int i=0;i<n&&need<=free;i++){
        char p[220];fmv_pcopy(p,src[i].path,(int)sizeof p);
        if(!fm_blocks(p,slen(p),src[i].is_dir,0,bs,&need,free))return 1;
    }
    need+=need/512+8*bs;                                  /* and the disk's own bookkeeping */
    if(need<=free)return 1;
    char b[96],c[24];int p=0;
    int all=need-need/512-8*bs<=free;                     /* over only by the margin, so the count was complete */
    p=fmz_put_str(b,p,all?"It needs about ":"It needs more than ");
    fmz_size(all?need:free,c);p=fmz_put_str(b,p,c);
    p=fmz_put_str(b,p,"; free: ");fmz_size(free,c);p=fmz_put_str(b,p,c);b[p]=0;
    fm_message("Not enough disk space to copy.",b);
    return 0;
}
static void fm_do_action(int id){
    int sel=fm_selected;
    if(id==FMX_AUTODEL){fm_dialog=6;return;}
    if(id==FMX_EMPTY){tr_scan();if(g_tr_n)fm_dialog=7;return;}
    if(fm_in_trash()){
        if(sel<0)return;
        if(id==FMX_OPEN){fm_message("This item is in the Trash.","Restore it first to open it.");return;}
        if(id==FMX_RESTORE){
            if(g_qn){fm_q_error("the previous transfer is still finishing");return;}
            int n=fm_sel_count()>1?fm_sel_list(g_pick):0;
            if(!n){fm_entry_full(sel,g_pick[0].path,(int)sizeof g_pick[0].path);g_pick[0].is_dir=fm_entries[sel].is_dir;n=1;}
            fm_queue_start(FMQ_RESTORE,g_pick,n,"");g_q_failed=0;fm_selected=-1;
            fm_trash_step();
            return;
        }
        if(id==FMX_DELETE){g_fm_forever[fm_current]=1;fm_dialog=1;}
        return;                                         /* nothing else changes what is in the Trash */
    }
    if(id==FMX_OPEN){fm_open_item(sel);return;}
    if(id==FMX_OPENLOC){fm_open_location(sel);return;}
    if(id==FMX_WALLPAPER){
        if(sel>=0&&sel<fm_count&&!fm_entries[sel].is_dir&&fm_is_image_name(fm_entries[sel].name)){
            char full[220];fm_entry_full(sel,full,(int)sizeof full);wall_set(full);
        }
        return;
    }
    if(id==FMX_NEWFOLDER){if(!fm_result_mode()){le_init(&fm_dlg_le,fm_dlg_buf,FM_NAME_CAP,0);fm_dialog=3;fm_dlg_has_err=0;}return;}
    int multi=sel>=0&&fm_sel_count()>1;
    if(multi&&(id==FMX_OPEN||id==FMX_OPENLOC||id==FMX_WALLPAPER||id==FMX_EXTRACT||id==FMX_RENAME||id==FMX_PROPS))return;
    if(id==FMX_EXTRACT){fm_extract(sel);return;}
    if((id==FMX_COPY||id==FMX_CUT)&&multi){
        g_nclips=fm_sel_list(g_clips);
        int p=fmz_put_u64(fm_clip,0,(u64)g_nclips);p=fmz_put_str(fm_clip,p," items");fm_clip[p]=0;
        fm_has_clip=1;fm_clip_cut=(id==FMX_CUT);
        return;
    }
    if((id==FMX_COPY||id==FMX_CUT)&&sel>=0){
        g_nclips=0;
        int ci=0;while(fm_entries[sel].name[ci]&&ci<31){fm_clip[ci]=fm_entries[sel].name[ci];ci++;}fm_clip[ci]=0;
        fm_has_clip=1;fm_clip_cut=(id==FMX_CUT);fm_clip_is_dir=fm_entries[sel].is_dir;
        fm_entry_rel_dir(sel,fm_clip_path,(int)sizeof fm_clip_path);
        return;
    }
    if(id==FMX_PASTE&&fm_has_clip&&!fm_result_mode()){
        if(g_qn){fm_q_error("the previous transfer is still finishing");return;}
        if(g_nclips){
            if(!fm_clip_cut){if(fm_copy_fits(g_clips,g_nclips))fm_queue_start(FTK_COPY,g_clips,g_nclips,fm_path);return;}
            int failed=0;                                    /* move: one rename each */
            for(int i=0;i<g_nclips;i++){
                char to[220];fm_build_path(to,sizeof to,fm_path,fm_base(g_clips[i].path));
                if(fmv_pstreq(to,g_clips[i].path))continue;  /* already here */
                if(ft_exists(to)||sys_rename(g_clips[i].path,to)!=0)failed++;
            }
            fm_has_clip=0;g_nclips=0;
            fm_fill(1);
            if(failed)fm_q_error("some items could not be moved");
            return;
        }
        char spath[220];
        fm_build_path(spath,sizeof(spath),fm_clip_path,fm_clip);
        char dpath_probe[220];
        fm_build_path(dpath_probe,sizeof(dpath_probe),fm_path,fm_clip);
        int name_collision=ft_exists(dpath_probe);
        ft_err="";
        int rc=0;
        if(!ft_exists(spath)){
            ft_err="source no longer exists";rc=-1;
        } else if(fm_clip_cut){
            /* Cut + Paste = MOVE. One rename: instant, no size limit, and a folder keeps everything inside it. */
            int same=1;{int q=0;while(fm_clip_path[q]||fm_path[q]){if(fm_clip_path[q]!=fm_path[q]){same=0;break;}q++;}}
            if(same){ /* pasted back where it came from: nothing to move */ }
            else if(name_collision){ft_err="an item with that name exists here";rc=-1;}
            else if(sys_rename(spath,dpath_probe)!=0){ft_err="move failed (into itself, or no access)";rc=-1;}
            if(rc==0)fm_has_clip=0;
        } else {
            static PathItem one;                             /* too big for the stack */
            fmv_pcopy(one.path,spath,(int)sizeof one.path);one.is_dir=fm_clip_is_dir;
            if(!fm_copy_fits(&one,1))return;
            /* Copy keeps the original name unless that name is taken at the destination, then it gets a "copy_" prefix. */
            char dname[40];int di=0;
            if(name_collision){dname[di++]='c';dname[di++]='o';dname[di++]='p';dname[di++]='y';dname[di++]='_';}
            di+=u8_copy(dname+di,39-di,fm_clip,38);
            char dpath[220];
            fm_build_path(dpath,sizeof(dpath),fm_path,dname);
            if(name_collision&&ft_exists(dpath)){ft_err="copy_ name already exists here";rc=-1;}
            else rc=xfer_begin(spath,dpath,fm_clip_is_dir,dname);   /* non-blocking: progress window */
        }
        fm_fill(1);
        if(rc!=0){int ei=0;while(ft_err[ei]&&ei<47){fm_paste_err[ei]=ft_err[ei];ei++;}fm_paste_err[ei]=0;}
        return;
    }
    if(id==FMX_RENAME&&sel>=0){le_init(&fm_dlg_le,fm_dlg_buf,FM_NAME_CAP,0);le_set(&fm_dlg_le,fm_entries[sel].name);le_select_all(&fm_dlg_le);fm_dialog=2;fm_dlg_has_err=0;return;}   /* the current name, selected: typing replaces it */
    if(id==FMX_DELETE&&sel>=0){g_fm_forever[fm_current]=0;fm_dialog=1;return;}
    if(id==FMX_PROPS&&sel>=0){
        char ppath[220];
        fm_entry_full(sel,ppath,sizeof(ppath));
        unsigned int puid=0,pgid=0;unsigned short pperm=0;
        if(sys_fileinfo(ppath,&puid,&pgid,&pperm)==0){
            fm_prop_uid=puid;fm_prop_gid=pgid;fm_prop_perm=pperm;
            UserTable ptab;le_init(&fm_prop_le,fm_prop_owner_buf,(int)sizeof fm_prop_owner_buf,0);
            if(auth_table_load(AUTH_PATH,&ptab)){
                for(int pu=0;pu<(int)ptab.count;pu++){
                    if(ptab.users[pu].uid==puid){
                        le_set(&fm_prop_le,ptab.users[pu].username);
                        break;
                    }
                }
            }
            {char pd[4];pd[0]=(char)('0'+((pperm>>6)&7));pd[1]=(char)('0'+((pperm>>3)&7));pd[2]=(char)('0'+(pperm&7));pd[3]=0;
             le_init(&fm_dlg_le,fm_dlg_buf,4,0);le_set(&fm_dlg_le,pd);}                  /* three octal digits: the field holds no more */
            fm_prop_field=0;fm_dlg_has_err=0;fm_dialog=4;
        }
    }
}
/* ---- small drawing helpers ---- */
static void fm_tint(int x,int y,int w,int h,u32 c,int a){for(int yy=y;yy<y+h;yy++)for(int xx=x;xx<x+w;xx++)px_alpha(xx,yy,c,a);}
static void fm_line(int x0,int y0,int x1,int y1,u32 c,int t){
    int dx=x1>x0?x1-x0:x0-x1,dy=y1>y0?y0-y1:y1-y0,sx=x0<x1?1:-1,sy=y0<y1?1:-1,err=dx+dy;
    for(;;){
        rect(x0,y0,t,t,c);
        if(x0==x1&&y0==y1)break;
        int e2=2*err;
        if(e2>=dy){err+=dy;x0+=sx;}
        if(e2<=dx){err+=dx;y0+=sy;}
    }
}
static void fm_tri(int x0,int y0,int x1,int y1,int x2,int y2,u32 c){
    int mnx=x0<x1?x0:x1,mxx=x0>x1?x0:x1,mny=y0<y1?y0:y1,mxy=y0>y1?y0:y1;
    if(x2<mnx)mnx=x2;if(x2>mxx)mxx=x2;if(y2<mny)mny=y2;if(y2>mxy)mxy=y2;
    for(int y=mny;y<=mxy;y++)for(int x=mnx;x<=mxx;x++){
        int d0=(x1-x0)*(y-y0)-(y1-y0)*(x-x0),d1=(x2-x1)*(y-y1)-(y2-y1)*(x-x1),d2=(x0-x2)*(y-y2)-(y0-y2)*(x-x2);
        if((d0>=0&&d1>=0&&d2>=0)||(d0<=0&&d1<=0&&d2<=0))px(x,y,c);
    }
}
/* Put the ~ of a cut name at t[k] (4 spare bytes needed). After an Arabic letter a right-to-left mark follows it, so
 * that the sign shows on the left, where the Arabic text ends. */
static void cut_sign(char*t,int k){
    int rtl=0;
    for(int i=k;i>0;){i=u8_prev(t,k,i);u32 c=u8_decode(t,k,i);if(!bd_is_mark(c)){int ty=bd_type(c);rtl=ty==BD_R||ty==BD_AL;break;}}
    t[k++]='~';if(rtl){t[k++]=(char)0xE2;t[k++]=(char)0x80;t[k++]=(char)0x8F;}
    t[k]=0;
}
/* text that is cut with a ~ when it does not fit into maxpx pixels */
static void fm_text_fit(int x,int y,const char*s,int maxpx,u32 fg,u32 bg){
    int maxc=maxpx/8;if(maxc<=0)return;
    int n=u8_chars(s);
    if(n<=maxc){text(x,y,s,fg,bg);return;}
    char t[80];int k=u8_copy(t,70,s,maxc-1);
    cut_sign(t,k);text(x,y,t,fg,bg);
}
static void fm_text_right(int rx,int y,const char*s,u32 fg,u32 bg){text(rx-bd_cells(s)*8,y,s,fg,bg);}

/* ---- icons: drawn from rectangles, so they scale (16 in lists, 48 in the grid, 64 in the details panel) ---- */
#define FM_ICON_DISK  100
#define FM_ICON_CLOCK 101
static void fm_page(int x,int y,int s,u32 body){
    int pw=s*2/3,ph=s*5/6,px0=x+(s-pw)/2,py0=y+s/12,f=s/4;if(f<3)f=3;
    rect(px0,py0,pw,ph,body);
    fm_tri(px0+pw-f,py0,px0+pw,py0+f,px0+pw-f,py0+f,0x9AA5B1);          /* the folded corner */
}
static void fm_icon(int kind,int x,int y,int s){
    int t=s>=32?2:1;
    switch(kind){
    case FMI_FOLDER:
        rect(x,y+s/8,s*2/5,s/4,0xC08F18);rect(x,y+s/4,s,s*5/8,0xD6A21E);rect(x,y+s*3/8,s,s*1/2+s/16,0xF2C14B);
        break;
    case FMI_PICTURE:{
        int fx=x,fy=y+s/6,fw=s,fh=s*2/3,bot=fy+fh-t-1;
        rect(fx,fy,fw,fh,0xE6EDF3);rect(fx+t,fy+t,fw-2*t,fh-2*t,0x5BA4E6);
        circle(fx+fw*3/4,fy+fh*3/10+t,s/10>0?s/10:1,0xFFD866);
        fm_tri(fx+fw/8,bot,fx+fw*3/8,fy+fh*2/5,fx+fw*5/8,bot,0x3FA34D);
        fm_tri(fx+fw*3/8,bot,fx+fw*5/8,fy+fh*3/10,fx+fw*7/8,bot,0x2E8B3D);
        break;}
    case FMI_MUSIC:{
        circle(x+s/2,y+s/2,s*7/16,0x8957E5);
        int sw=s/10>0?s/10:1;
        rect(x+s/2+s/12,y+s/4,sw+(s>=32?1:0),s/2-s/12,WHITE);
        circle(x+s/2-s/16,y+s*5/8,s/8>0?s/8:1,WHITE);
        rect(x+s/2+s/12,y+s/4,s/6,sw+1,WHITE);
        break;}
    case FMI_VIDEO:
        rect(x,y+s/5,s,s*3/5,0x2D333B);outline(x,y+s/5,s,s*3/5,0x6E7681);
        fm_tri(x+s*5/12,y+s*3/10,x+s*5/12,y+s*7/10,x+s*2/3,y+s/2,WHITE);
        break;
    case FMI_ARCHIVE:{
        fm_page(x,y,s,0xE0A458);
        int zx=x+s/2-(s>=32?2:1),k=0;
        for(int zy=y+s/12+2;zy<y+s*11/12-2;zy+=(s>=32?6:4),k++)rect(zx+((k&1)?(s>=32?2:1):0),zy,s>=32?3:2,s>=32?4:2,0x7A5A1E);
        break;}
    case FMI_DOC:{
        fm_page(x,y,s,0xDDE3EA);
        int lx=x+s/6+s/10,lw=s*2/3-s/5,ly=y+s*3/10;
        for(int k=0;k<3;k++)rect(lx,ly+k*(s>=32?7:4),k==2?lw*2/3:lw,s>=32?3:1,0x5A7BB5);
        break;}
    case FMI_CODE:{
        fm_page(x,y,s,0x2B3340);
        int cy=y+s/2+s/16,a=s/6>2?s/6:2,cx1=x+s*3/8,cx2=x+s*5/8;
        fm_line(cx1,cy-a,cx1-a,cy,0x3FB950,t);fm_line(cx1-a,cy,cx1,cy+a,0x3FB950,t);
        fm_line(cx2,cy-a,cx2+a,cy,0x3FB950,t);fm_line(cx2+a,cy,cx2,cy+a,0x3FB950,t);
        break;}
    case FM_ICON_DISK:
        rect(x,y+s/4,s,s/2,0x6E7681);rect(x+t,y+s/4+t,s-2*t,s/2-2*t,0x8B949E);
        rect(x+s/8,y+s*5/8-t,s/2,t,0x30363D);circle(x+s*7/8-s/8,y+s*5/8-t/2,s>=32?2:1,0x3FB950);
        break;
    case FM_ICON_CLOCK:
        circle_outline(x+s/2,y+s/2,s*7/16,0x8B949E);
        fm_line(x+s/2,y+s/2,x+s/2,y+s/5,0x8B949E,t);fm_line(x+s/2,y+s/2,x+s*7/10,y+s*11/16,0x8B949E,t);
        break;
    default: fm_page(x,y,s,0xDDE3EA);break;
    }
}
static int fm_lib_icon(int lib){
    switch(lib){case LIB_PICTURES:return FMI_PICTURE;case LIB_MUSIC:return FMI_MUSIC;case LIB_VIDEOS:return FMI_VIDEO;
                case LIB_DOCUMENTS:return FMI_DOC;case LIB_ARCHIVES:return FMI_ARCHIVE;case LIB_CODE:return FMI_CODE;default:return FM_ICON_CLOCK;}
}
/* toolbar glyphs, centred on (cx, cy) */
static void fm_glyph_chev(int cx,int cy,int dir,u32 c){
    if(dir==0){fm_line(cx+3,cy-6,cx-3,cy,c,2);fm_line(cx-3,cy,cx+3,cy+6,c,2);}
    else if(dir==1){fm_line(cx-3,cy-6,cx+3,cy,c,2);fm_line(cx+3,cy,cx-3,cy+6,c,2);}
    else{fm_line(cx-6,cy+3,cx,cy-3,c,2);fm_line(cx,cy-3,cx+6,cy+3,c,2);}
}
static void fm_glyph_reload(int cx,int cy,u32 c){
    for(int yy=-8;yy<=8;yy++)for(int xx=-8;xx<=8;xx++){
        int d=xx*xx+yy*yy;if(d>64||d<42)continue;
        if(xx>0&&yy<0&&xx>=-yy)continue;                  /* the gap the arrow head sits in */
        px(cx+xx,cy+yy,c);
    }
    fm_tri(cx+1,cy-9,cx+8,cy-9,cx+7,cy-2,c);
}
static void fm_glyph_list(int cx,int cy,u32 c){rect(cx-6,cy-5,12,2,c);rect(cx-6,cy-1,12,2,c);rect(cx-6,cy+3,12,2,c);}
static void fm_glyph_grid(int cx,int cy,u32 c){rect(cx-6,cy-6,5,5,c);rect(cx+1,cy-6,5,5,c);rect(cx-6,cy+1,5,5,c);rect(cx+1,cy+1,5,5,c);}
static void fm_glyph_info(int cx,int cy,u32 c){circle_outline(cx,cy,7,c);rect(cx-1,cy-4,2,2,c);rect(cx-1,cy-1,2,6,c);}
static void fm_glyph_search(int cx,int cy,u32 c){circle_outline(cx-1,cy-1,4,c);fm_line(cx+2,cy+2,cx+5,cy+5,c,2);}

/* a toolbar button; returns whether the pointer is over it */
static int fm_tbtn(int ox,int oy,const FmRect*r,int enabled,int active){
    int hot=enabled&&in_box(mouse_x,mouse_y,ox+r->x,oy+r->y,r->w,r->h);
    u32 bg=active?0x1F3A5F:(hot?0x21262D:0x161B22);
    rect(ox+r->x,oy+r->y,r->w,r->h,bg);
    if(hot||active)outline(ox+r->x,oy+r->y,r->w,r->h,active?cfg_accent:BORDER);
    return hot;
}

/* ---- the size of a folder (side panel and Properties), measured in the background by foldersize.h ---- */
static FolderSize g_fsz;                         /* the walk in progress, or the last result (zero = idle) */
static char g_fsz_want[FSZ_PATH];                /* the folder the screen asked for most recently */
static unsigned long long g_fsz_want_tick;       /* ... and when */
#define FSZ_WANT_TTL 30                          /* a request older than this many ticks is forgotten (the panel closed): a walk in progress is dropped */
/* Every size on screen comes from one cache (dircache.h) that the one walker fills. */
static DirCache g_dc;
static void fm_fsz_value(const DcEnt*d,char*val,int vcap){
    char t[24];const char*s=t;int k=0;
    if(d->state==FSZ_ERROR)s="unavailable";
    else{fmz_size(d->bytes,t);if(d->truncated&&k+1<vcap)val[k++]='>';}
    for(int q=0;s[q]&&k+1<vcap;q++)val[k++]=s[q];
    val[k]=0;
}
/* Called while DRAWING the side panel or Properties: remembers the request (it goes first) and fills in the two text
 * lines: the size itself and "N files, M folders" / progress. */
static void fm_fsz_show(const char*path,char*val,int vcap,char*det,int dcap){
    u64 now=sys_ticks();
    if(fsz_copy(g_fsz_want,path,FSZ_PATH)!=0)g_fsz_want[0]=0;
    g_fsz_want_tick=now;
    det[0]=0;
    DcEnt*d=dc_request(&g_dc,path,now);
    if(d&&d->state){
        static FolderSize v;                      /* only its counts are used, for the wording */
        v.state=d->state;v.truncated=d->truncated;v.files=d->files;v.dirs=d->dirs;
        fm_fsz_value(d,val,vcap);fsz_detail(&v,det,dcap);
    }else if(fsz_matches(&g_fsz,path)&&g_fsz.state==FSZ_RUN){
        const char*t="Calculating...";int k=0;while(t[k]&&k+1<vcap){val[k]=t[k];k++;}val[k]=0;
        fsz_detail(&g_fsz,det,dcap);
    }else{val[0]='.';val[1]='.';val[2]='.';val[3]=0;}
}
/* The Size column of a folder row. */
static void fm_fsz_column(const char*path,char*val,int vcap){
    DcEnt*d=dc_request(&g_dc,path,sys_ticks());
    if(d&&d->state==FSZ_DONE)fm_fsz_value(d,val,vcap);
    else{const char*t=(d&&d->state==FSZ_ERROR)?"-":"...";int k=0;while(t[k]&&k+1<vcap){val[k]=t[k];k++;}val[k]=0;}
}
/* Once per frame: start / advance / drop walks (2 listing calls per frame, so the desktop never stalls). */
static void fm_fsz_update(void){
    u64 now=sys_ticks(),seq=sys_fsseq();
    DcEnt*p=g_fsz_want[0]?dc_find(&g_dc,g_fsz_want):0;
    int urgent=p&&dc_wanted(p,now,FSZ_WANT_TTL)&&dc_needs(p,seq,now);
    if(g_fsz.state==FSZ_RUN){
        DcEnt*r=dc_find(&g_dc,g_fsz.root);
        if(!r||!dc_wanted(r,now,FSZ_WANT_TTL)||(urgent&&r!=p))fsz_cancel(&g_fsz);
    }
    int budget=2;
    for(int k=0;k<8&&budget>0;k++){
        if(g_fsz.state!=FSZ_RUN){
            DcEnt*n=(p&&dc_wanted(p,now,FSZ_WANT_TTL)&&dc_needs(p,seq,now))?p:dc_pick(&g_dc,seq,now,FSZ_WANT_TTL);
            if(!n)break;
            fsz_start(&g_fsz,n->path,seq,now);
        }
        unsigned long c0=g_fsz.calls;
        fsz_run(&g_fsz,(unsigned long)budget,now);
        budget-=(int)(g_fsz.calls-c0);
        if(g_fsz.state==FSZ_RUN)break;
        dc_store(&g_dc,&g_fsz);
    }
}
/* ---- thumbnails of the grid view (thumbs.h): at most one picture is decoded per frame ---- */
static ThumbCache g_th;
#define TH_WANT_TTL 30
#define TH_MAX_FILE WALL_MAX_FILE
/* The picture at d->path, small enough for th_store(), in buf[]. BMP keeps its own reader (desktop.c). */
static int fm_thumb_decode(const ThEnt*d,int*w,int*h){
    if(d->size<8||d->size>TH_MAX_FILE)return 0;
    u64 fd=sys_open(d->path,0);
    if((s64)fd<0)return 0;
    u8*file=(u8*)malloc((size_t)d->size);
    u64 got=0;
    while(file&&got<d->size){s64 r=sys_fread(fd,file+got,d->size-got);if(r<=0)break;got+=(u64)r;}
    sys_close(fd);
    int ok=0;
    if(file&&got>=8){
        if(file[0]=='B'&&file[1]=='M')ok=!wall_load(d->path,w,h);
        else ok=!wall_decode_any(file,(u32)got,buf,TH_W*4,TH_H*4,w,h);
    }
    free(file);
    return ok;
}
static void fm_thumb_update(void){
    if(mouse_btn&1)return;                        /* never stall a drag */
    ThEnt*d=th_pick(&g_th,sys_ticks(),TH_WANT_TTL);
    if(!d)return;
    int w,h;                                      /* decoded into buf[], which the next draw repaints */
    static u64 last;                              /* [thumb] path: decode time, and the wait since the one before */
    u64 t0=sys_ticks();
    int ok=fm_thumb_decode(d,&w,&h);
    if(ok)th_store(d,buf,w,h);else d->state=TH_FAILED;
    u64 t1=sys_ticks();
    char ln[320];int p=fmz_put_str(ln,0,"[thumb] "),k=0;
    while(d->path[k]&&k<223)ln[p++]=d->path[k++];
    p=fmz_put_str(ln,p,ok?": ":": FAILED, ");p=fmz_put_u64(ln,p,(t1-t0)*10);p=fmz_put_str(ln,p," ms, ");
    p=fmz_put_u64(ln,p,(u64)d->size/1024);p=fmz_put_str(ln,p," KB, ");
    p=fmz_put_u64(ln,p,last?(t0-last)*10:0);p=fmz_put_str(ln,p," ms after the last\n");ln[p]=0;
    sys_dbglog(ln,(u64)p);
    last=t1;
}
/* ---- the sidebar's heading text, the details panel's rows ---- */
static void fm_detail_row(int x,int y,int w,const char*label,const char*value,u32 bg){
    text(x,y,label,DIM,bg);fm_text_fit(x,y+16,value,w,TEXT,bg);
}
static void fm_draw_details(int wi,const FmLayout*L,int ox,int oy){
    if(!L->det_on)return;
    int i=fml_states[wi].selected;
    int dx=ox+L->det.x,dy=oy+L->det.y,dw=L->det.w,dh=L->det.h;u32 bg=0x10151C;
    rect(dx,dy,dw,dh,bg);vline(dx,dy,dh,BORDER);
    if(i<0||i>=fml_states[wi].count){
        fm_icon(FMI_FILE,dx+(dw-64)/2,dy+dh/3-40,64);
        text_center(dx+dw/2,dy+dh/3+44,"Select a file or folder",DIM,bg);text_center(dx+dw/2,dy+dh/3+62,"to see its details",DIM,bg);
        return;
    }
    const FsEnt*e=&fml_states[wi].entries[i];
    fm_icon(fmv_icon_kind(e->name,e->is_dir),dx+(dw-64)/2,dy+18,64);
    int ny=dy+96,maxc=(dw-24)/8,nl=u8_chars(e->name);
    char l1[128],l2[128];
    int k=u8_copy(l1,(int)sizeof l1,e->name,maxc<38?maxc:38);
    int k2=u8_copy(l2,(int)sizeof l2-4,e->name+k,maxc<38?maxc:38);
    if(nl>maxc*2&&k2>0)cut_sign(l2,u8_prev(l2,k2,k2));
    text_center(dx+dw/2,ny,l1,TEXT,bg);if(l2[0])text_center(dx+dw/2,ny+16,l2,TEXT,bg);
    int ry=ny+(l2[0]?44:28),rw=dw-32,rx=dx+16;
    hline(dx+16,ry-8,dw-32,BORDER);
    char kind[40],sz[24],ex[44],d1[24],d2[24],rel[220],loc[224];
    fmv_kind_label(e->name,e->is_dir,kind,(int)sizeof kind);
    fm_detail_row(rx,ry,rw,"Type",kind,bg);ry+=40;
    if(!e->is_dir){
        fmz_size(e->size,sz);fmz_size_exact(e->size,ex);
        fm_detail_row(rx,ry,rw,"Size",sz,bg);
        fm_text_fit(rx,ry+34,ex,rw,DIM,bg);ry+=58;                  /* the exact byte count on its own line under the size */
    }else{                                                          /* a folder: the total of everything inside, measured in the background */
        char fp[220],fv[28],fd[48];
        fm_current=wi;fm_entry_full(i,fp,sizeof fp);
        fm_fsz_show(fp,fv,sizeof fv,fd,sizeof fd);
        fm_detail_row(rx,ry,rw,"Size",fv,bg);
        fm_text_fit(rx,ry+34,fd,rw,DIM,bg);ry+=58;                  /* "220 files, 12 folders" (or the progress) under it */
    }
    fmz_date_full(tz_file_time(fmz_created_or_modified(e->ctime,e->mtime)),d1);fmz_date_full(tz_file_time(e->mtime),d2);
    fm_detail_row(rx,ry,rw,"Created",d1,bg);ry+=40;
    fm_detail_row(rx,ry,rw,"Modified",d2,bg);ry+=40;
    {int cf=fm_current;fm_current=wi;fm_entry_shown_dir(i,rel,(int)sizeof rel);fm_current=cf;}
    loc[0]='/';loc[1]=0;{int p=1;if(rel[0]){int q=0;while(rel[q]&&p<222)loc[p++]=rel[q++];}loc[p]=0;}
    if(!rel[0]){loc[0]='D';loc[1]='i';loc[2]='s';loc[3]='k';loc[4]=0;}
    fm_detail_row(rx,ry,rw,"Location",loc,bg);
}

static void fm_chooser_footer(int x,int y,int cw,int ch){
    ChLayout CL;ch_layout(cw,ch,&CL);
    int fy=y+CL.footer.y;
    rect(x,fy,cw,CL.footer.h,0x161B22);hline(x,fy,cw,BORDER);
    int sel=fm_selected,has=(sel>=0&&sel<fm_count);
    const char*nm=has?fm_entries[sel].name:"";
    int can=fm_chooser_can_pick();
    char lb[CH_LABEL_MAX+1];ch_label(lb,(int)sizeof lb,fm_chooser,has,has?fm_entries[sel].is_dir:0,nm,CL.label_cols);
    text(x+CL.label.x,fy+(CH_FOOTER_H-16)/2,lb,can?TEXT:DIM,0x161B22);
    int px=x+CL.pick.x,py=y+CL.pick.y,hp=in_box(mouse_x,mouse_y,px,py,CL.pick.w,CL.pick.h);
    u32 pbg=can?(hp?0x79B8FF:cfg_accent):0x21262D;
    rect(px,py,CL.pick.w,CL.pick.h,pbg);
    text_center(px+CL.pick.w/2,py+(CL.pick.h-16)/2,"Select",can?BG:0x484F58,pbg);
    int qx=x+CL.cancel.x,qy=y+CL.cancel.y,hq=in_box(mouse_x,mouse_y,qx,qy,CL.cancel.w,CL.cancel.h);
    u32 qbg=hq?0x30363D:0x21262D;
    rect(qx,qy,CL.cancel.w,CL.cancel.h,qbg);outline(qx,qy,CL.cancel.w,CL.cancel.h,BORDER);
    text_center(qx+CL.cancel.w/2,qy+(CL.cancel.h-16)/2,"Cancel",TEXT,qbg);
}
/* A single-line text field (a LineEdit): box, text with the selection highlighted, blinking cursor. 20 px high, text 4 px in. */
/* Draw the text of a field that needs layout (le_bidi) at tx; *cx gets the cursor's x. 0: an ordinary field. */
static int fld_bidi(const LineEdit*e,int tx,int y,int maxc,u32 fg,u32 bg,u32 selfg,u32 selbg,int*cx){
    int shift,rtl,n=le_bidi(e,maxc,&shift,&rtl);
    if(n<0)return 0;
    int a,b;le_sel(e,&a,&b);
    for(int i=0;i<n;i++){
        int x=i*8+shift,sel=le_cells[i].off>=a&&le_cells[i].off<b;
        if(x>=0&&x<maxc*8)glyph(tx+x,y,bd_glyph(&le_cells[i],i),sel?selfg:fg,sel?selbg:bg);
    }
    int c=bd_cursor_x(le_cells,n,e->cursor)+shift;
    *cx=tx+(c<0?0:c>maxc*8?maxc*8:c);
    return 1;
}
static void fld_draw(int x,int y,int w,const LineEdit*e,int focus){
    rect(x,y,w,20,0x0D1117);outline(x,y,w,20,focus?cfg_accent:BORDER);
    int maxc=(w-8)/8,first=le_first(e,maxc),a,b;le_sel(e,&a,&b);
    int cx;
    if(!fld_bidi(e,x+4,y+2,maxc,TEXT,0x0D1117,TEXT,0x1F4E8C,&cx)){
        for(int k=first,col=0;k<e->len&&col<maxc;k=u8_next(e->buf,e->len,k),col++)glyph(x+4+col*8,y+2,le_display_char(e,k),TEXT,(k>=a&&k<b)?0x1F4E8C:0x0D1117);
        cx=x+4+u8_count(e->buf,e->len,first,e->cursor)*8;
    }
    if(focus&&cursor_blink<50)rect(cx,y+2,2,16,cfg_accent);
}
/* Rename edits the name where the item is: the box is the field of dialog 2, and drawing and clicking both ask here.
 * 0 = the item is not on screen. */
static int fm_rn_box(int wi,FmRect*r){
    FmLayout L;fm_layout(wi,&L);
    FmRect it;int sel=fml_states[wi].selected;
    if(sel<0||!fmv_item_rect(&L,fml_states[wi].count,fml_states[wi].scroll,sel,&it))return 0;
    /* as wide as the name being typed (and the cursor), growing with it; longer than 304 px it scrolls */
    int w=(u8_chars(fm_dlg_le.buf)+1)*8+8;
    if(w<40)w=40;
    if(w>304)w=304;
    int x=L.list_mode?it.x+28:it.x+it.w/2-w/2,y=L.list_mode?it.y+(it.h-20)/2:it.y+66;   /* on the name */
    if(w>L.body.w-8)w=L.body.w-8;
    if(x+w>L.body.x+L.body.w-4)x=L.body.x+L.body.w-4-w;
    if(x<L.body.x+4)x=L.body.x+4;
    r->x=wins[wi].x+x;r->y=wins[wi].y+TITLEBAR_H+y;r->w=w;r->h=20;
    return 1;
}
/* The Trash's dialogs (5 message, 6 auto-delete, 7 empty): one place for where their buttons are, so drawing and
 * clicking cannot disagree. */
typedef struct { int x,y,w,h,n; FmRect b[6]; } FmTrDlg;
static void fm_tr_dlg(const Win*w,int kind,FmTrDlg*d){
    d->w=340;d->h=kind==6?136:112;
    d->x=w->x+(w->w-d->w)/2;d->y=w->y+TITLEBAR_H+(w->h-TITLEBAR_H-d->h)/2;
    d->n=0;
#define FM_B(bx,by,bw) do{d->b[d->n].x=d->x+(bx);d->b[d->n].y=d->y+(by);d->b[d->n].w=(bw);d->b[d->n].h=22;d->n++;}while(0)
    if(kind==5)FM_B(d->w/2-40,d->h-30,80);
    else if(kind==7){FM_B(40,d->h-30,90);FM_B(d->w-130,d->h-30,90);}
    else{FM_B(d->w-68,32,56);for(int k=0;k<4;k++)FM_B(140+k*48,64,44);FM_B(d->w/2-40,d->h-30,80);}
#undef FM_B
}
static void fm_tr_dlg_click(Win*w){
    FmTrDlg d;fm_tr_dlg(w,fm_dialog,&d);
    int hit=-1;
    for(int b=0;b<d.n;b++)if(in_box(mouse_x,mouse_y,d.b[b].x,d.b[b].y,d.b[b].w,d.b[b].h))hit=b;
    if(fm_dialog==5){if(hit==0)fm_dialog=0;return;}
    if(fm_dialog==7){
        if(hit==0){
            if(g_qn){fm_q_error("the previous transfer is still finishing");}
            else{tr_scan();int n=0;for(int k=0;k<g_tr_n;k++)n=fm_trash_queue(n,g_tr[k].id);fm_trash_run(n);fm_selected=-1;}
        }
        fm_dialog=0;return;
    }
    if(hit==5){fm_dialog=0;return;}
    if(hit<0)return;
    static const int step[4]={-10,-1,1,10};
    int on,days;tr_auto_get(&on,&days);
    if(hit==0)on=!on;else days+=step[hit-1];
    days=days<1?1:days>3650?3650:days;
    tr_auto_set(on,days);g_tr_next=0;                   /* look again with the new limit */
}
static void draw_files_content(int wi){
    Win*w=&wins[wi];
    int x=w->x,y=w->y+TITLEBAR_H,cw=w->w,ch=w->h-TITLEBAR_H;
    FMView*v=&fmv_states[wi];
    FmLayout L;fm_layout(wi,&L);
    int result=fm_result_mode();
    rect(x,y,cw,ch,0x0D1117);
    if(fm_chooser!=CH_F_NONE)fm_chooser_footer(x,y,cw,ch);

    /* ---- toolbar ---- */
    rect(x,y,cw,FMV_TOOLBAR_H,0x161B22);hline(x,y+FMV_TOOLBAR_H-1,cw,BORDER);
    int can_up=(!result&&fm_path_len>0)||(v->mode==FMV_FOLDER&&fm_search_active());
    u32 ic;
    fm_tbtn(x,y,&L.back,fmh_can_back(&v->hist),0);ic=fmh_can_back(&v->hist)?TEXT:0x484F58;fm_glyph_chev(x+L.back.x+14,y+L.back.y+14,0,ic);
    fm_tbtn(x,y,&L.fwd,fmh_can_fwd(&v->hist),0);ic=fmh_can_fwd(&v->hist)?TEXT:0x484F58;fm_glyph_chev(x+L.fwd.x+14,y+L.fwd.y+14,1,ic);
    fm_tbtn(x,y,&L.up,can_up,0);ic=can_up?TEXT:0x484F58;fm_glyph_chev(x+L.up.x+14,y+L.up.y+14,2,ic);
    fm_tbtn(x,y,&L.reload,1,0);fm_glyph_reload(x+L.reload.x+14,y+L.reload.y+14,TEXT);
    /* address bar */
    {
        int ax=x+L.addr.x,ay=y+L.addr.y,aw=L.addr.w;
        rect(ax,ay,aw,L.addr.h,0x0D1117);outline(ax,ay,aw,L.addr.h,BORDER);
        if(result){
            char t[96];int p=0;
            if(v->mode==FMV_TRASH){const char*a="Trash";while(*a)t[p++]=*a++;}
            else if(v->mode==FMV_LIBRARY){const char*a="Libraries  >  ";while(*a)t[p++]=*a++;const char*n=lib_name(v->lib);while(*n&&p<90)t[p++]=*n++;}
            else{const char*a="Search results in  ";while(*a)t[p++]=*a++;const char*n=fm_path_len?fm_path:"Disk";while(*n&&p<90)t[p++]=*n++;}
            t[p]=0;fm_text_fit(ax+10,ay+6,t,aw-20,TEXT,0x0D1117);
        }else{
            FmCrumb cr[FMV_CRUMB_MAX];int cn=fmv_crumbs(fm_path,aw-8,cr,FMV_CRUMB_MAX);
            for(int c=0;c<cn;c++){
                int cx=ax+4+cr[c].x,hot=in_box(mouse_x,mouse_y,cx,ay+2,cr[c].w,L.addr.h-4);
                if(hot)rect(cx,ay+2,cr[c].w,L.addr.h-4,0x21262D);
                text(cx+FMV_CRUMB_PAD,ay+6,cr[c].label,c==cn-1?TEXT:DIM,hot?0x21262D:0x0D1117);
                if(c<cn-1)text(cx+cr[c].w+4,ay+6,">",BORDER,0x0D1117);
            }
        }
    }
    /* search box; the Trash has its Empty button there instead */
    if(L.search.w>0&&v->mode==FMV_TRASH){
        int sx=x+L.search.x,sy=y+L.search.y,sh=L.search.h,full=fml_states[wi].count>0;
        int hot=full&&in_box(mouse_x,mouse_y,sx,sy,104,sh);
        rect(sx,sy,104,sh,hot?0x6B1010:0x0D1117);outline(sx,sy,104,sh,full?RED:BORDER);
        text_center(sx+52,sy+4,"Empty Trash",full?TEXT:0x484F58,hot?0x6B1010:0x0D1117);
    }else if(L.search.w>0){
        int sx=x+L.search.x,sy=y+L.search.y,sw=L.search.w;
        rect(sx,sy,sw,L.search.h,0x0D1117);outline(sx,sy,sw,L.search.h,v->search_focus?cfg_accent:BORDER);
        fm_glyph_search(sx+13,sy+12,DIM);
        int tx=sx+26,maxc=(sw-26-22)/8;
        if(v->le.len==0&&!v->search_focus)text(tx,sy+4,"Search",0x6E7681,0x0D1117);
        else{
            int first=le_first(&v->le,maxc);
            int a,b;le_sel(&v->le,&a,&b);
            int cx;
            if(!fld_bidi(&v->le,tx,sy+4,maxc,TEXT,0x0D1117,TEXT,0x1F4E8C,&cx)){
            for(int k=first,col=0;k<v->le.len&&col<maxc;k=u8_next(v->le.buf,v->le.len,k),col++)glyph(tx+col*8,sy+4,le_display_char(&v->le,k),TEXT,(k>=a&&k<b)?0x1F4E8C:0x0D1117);
            cx=tx+u8_count(v->le.buf,v->le.len,first,v->le.cursor)*8;
            }
            if(v->search_focus&&cursor_blink<50)rect(cx,sy+4,2,16,cfg_accent);
            if(v->le.len>0){int hot=in_box(mouse_x,mouse_y,sx+sw-20,sy+4,16,16);fm_line(sx+sw-16,sy+8,sx+sw-8,sy+16,hot?TEXT:DIM,2);fm_line(sx+sw-8,sy+8,sx+sw-16,sy+16,hot?TEXT:DIM,2);}
        }
    }
    fm_tbtn(x,y,&L.viewlist,1,v->view==FMV_LIST);fm_glyph_list(x+L.viewlist.x+14,y+L.viewlist.y+14,v->view==FMV_LIST?cfg_accent:TEXT);
    fm_tbtn(x,y,&L.viewgrid,1,v->view==FMV_GRID);fm_glyph_grid(x+L.viewgrid.x+14,y+L.viewgrid.y+14,v->view==FMV_GRID?cfg_accent:TEXT);
    fm_tbtn(x,y,&L.detbtn,1,v->details);fm_glyph_info(x+L.detbtn.x+14,y+L.detbtn.y+14,v->details?cfg_accent:TEXT);

    /* ---- sidebar ---- */
    if(L.side_on){
        rect(x,y+L.side.y,L.side.w,L.side.h,0x10151C);vline(x+L.side.w-1,y+L.side.y,L.side.h,BORDER);
        text(x+14,y+fmv_side_hdr_y(&L,0)+3,"PLACES",0x6E7681,0x10151C);
        text(x+14,y+fmv_side_hdr_y(&L,1)+3,"LIBRARIES",0x6E7681,0x10151C);
        for(int id=0;id<=FMV_SIDE_TRASH;id++){
            FmRect r;fmv_side_rect(&L,id,&r);
            if(id==FMV_SIDE_TRASH&&(fm_chooser!=CH_F_NONE||r.y+r.h>L.side.y+L.side.h))continue;
            int cur=(id==FMV_SIDE_DISK)?(v->mode==FMV_FOLDER):id==FMV_SIDE_TRASH?(v->mode==FMV_TRASH):(v->mode==FMV_LIBRARY&&v->lib==id-1);
            int hot=in_box(mouse_x,mouse_y,x+r.x,y+r.y,r.w,r.h);
            u32 rb=0x10151C;
            if(cur){fm_tint(x+r.x,y+r.y,r.w,r.h,cfg_accent,50);rect(x+r.x,y+r.y+4,3,r.h-8,cfg_accent);rb=0x1B2B40;}
            else if(hot){rect(x+r.x,y+r.y,r.w,r.h,0x1B222B);rb=0x1B222B;}
            if(id==FMV_SIDE_DISK){fm_icon(FM_ICON_DISK,x+r.x+10,y+r.y+6,16);text(x+r.x+34,y+r.y+6,"Disk",cur?TEXT:0xC9D1D9,rb);}
            else if(id==FMV_SIDE_TRASH){               /* a small bin */
                int ix=x+r.x+10,iy=y+r.y+6;
                rect(ix+2,iy+3,12,2,DIM);rect(ix+6,iy+1,4,2,DIM);outline(ix+3,iy+5,10,10,DIM);
                vline(ix+6,iy+7,6,DIM);vline(ix+9,iy+7,6,DIM);
                text(x+r.x+34,y+r.y+6,"Trash",cur?TEXT:0xC9D1D9,rb);
                char nb[16];fmt_u64(nb,(u64)g_tr_side_n);
                fm_text_right(x+r.x+r.w-8,y+r.y+6,nb,DIM,rb);
                unsigned long long cap=tr_cap();               /* how full, along the bottom edge */
                if(cap){
                    int pc=g_tr_side_used>=cap?100:(int)(g_tr_side_used*100/cap);
                    int fill=(int)((unsigned long long)r.w*(unsigned)pc/100);
                    if(g_tr_side_used&&fill<3)fill=3;
                    rect(x+r.x,y+r.y+r.h,r.w,4,0x30363D);
                    rect(x+r.x,y+r.y+r.h,fill,4,pc>=90?RED:pc>=75?0xD29922:0x3FB950);
                }
            }
            else{
                int l=id-1;fm_icon(fm_lib_icon(l),x+r.x+10,y+r.y+6,16);
                text(x+r.x+34,y+r.y+6,lib_name(l),cur?TEXT:0xC9D1D9,rb);
                char nb[16];int nn=fmt_u64(nb,fm_lib_count[l]);(void)nn;
                fm_text_right(x+r.x+r.w-8,y+r.y+6,nb,DIM,rb);
            }
        }
    }

    /* ---- list or grid ---- */
    int cnt=fml_states[wi].count,scroll=fml_states[wi].scroll,sel=fml_states[wi].selected,hov=fml_states[wi].hovered;
    int bx=x+L.body.x,by=y+L.body.y,bw=L.body.w,bh=L.body.h;
    FmCol cols[8];int ncol=fmv_columns(L.body.w,result,cols);
    if(L.list_mode){
        int hx=x+L.head.x,hy=y+L.head.y;
        rect(hx,hy,L.head.w,FMV_HEAD_H,0x13161B);hline(hx,hy+FMV_HEAD_H-1,L.head.w,BORDER);
        for(int c=0;c<ncol;c++){
            int cx=hx+cols[c].x,key=fmv_col_sort_key(cols[c].id);
            int hot=key>=0&&in_box(mouse_x,mouse_y,cx,hy,cols[c].w,FMV_HEAD_H);
            if(hot)rect(cx,hy,cols[c].w,FMV_HEAD_H-1,0x1B222B);
            int tx=cols[c].id==FMC_SIZE?cx+cols[c].w-8-slen(fmv_col_title(cols[c].id))*8:cx+(cols[c].id==FMC_NAME?32:4);
            text(tx,hy+4,fmv_col_title(cols[c].id),key==v->sort_key?TEXT:DIM,hot?0x1B222B:0x13161B);
            if(key>=0&&key==v->sort_key){
                int ax=tx+slen(fmv_col_title(cols[c].id))*8+(cols[c].id==FMC_SIZE?-slen(fmv_col_title(cols[c].id))*8-12:6),ay=hy+9;
                if(v->sort_desc)fm_tri(ax,ay,ax+8,ay,ax+4,ay+5,cfg_accent);else fm_tri(ax,ay+5,ax+8,ay+5,ax+4,ay,cfg_accent);
            }
            if(c>0)vline(cx,hy+3,FMV_HEAD_H-6,BORDER);
        }
        int vis=fmv_list_vis(&L);
        for(int i=scroll;i<cnt&&i<scroll+vis;i++){
            FmRect r;if(!fmv_item_rect(&L,cnt,scroll,i,&r))continue;
            int ry=y+r.y,isel=fm_is_sel(i),ihov=(i==hov);u32 rbg=0x0D1117;
            if(isel){fm_tint(bx,ry,r.w,r.h,cfg_accent,46);rbg=0x16273B;}
            else if(ihov){rect(bx,ry,r.w,r.h,0x161B22);rbg=0x161B22;}
            const FsEnt*e=&fml_states[wi].entries[i];
            fm_icon(fmv_icon_kind(e->name,e->is_dir),bx+8,ry+5,16);
            u32 tfg=(fm_has_clip&&fm_clip_cut&&isel)?DIM:(e->is_dir?0xF2C14B:TEXT);
            for(int c=0;c<ncol;c++){
                int cx=bx+cols[c].x;
                if(cols[c].id==FMC_NAME)fm_text_fit(cx+32,ry+5,e->name,cols[c].w-36,tfg,rbg);
                else if(cols[c].id==FMC_SIZE){char sz[28];
                    if(e->is_dir){char full[220];int cf=fm_current;fm_current=wi;fm_entry_full(i,full,(int)sizeof full);fm_current=cf;fm_fsz_column(full,sz,(int)sizeof sz);}
                    else fmz_entry_size(e->size,0,sz);
                    fm_text_right(cx+cols[c].w-8,ry+5,sz,DIM,rbg);}
                else if(cols[c].id==FMC_CREATED){char d[24];fmz_date(tz_file_time(fmz_created_or_modified(e->ctime,e->mtime)),d);text(cx+4,ry+5,d,DIM,rbg);}
                else if(cols[c].id==FMC_MODIFIED){char d[24];fmz_date(tz_file_time(e->mtime),d);text(cx+4,ry+5,d,DIM,rbg);}
                else if(cols[c].id==FMC_LOCATION){
                    char rel[220],loc[224];int cf=fm_current;fm_current=wi;fm_entry_shown_dir(i,rel,(int)sizeof rel);fm_current=cf;
                    loc[0]='/';{int p=1,q=0;while(rel[q]&&p<222)loc[p++]=rel[q++];loc[p]=0;}
                    fm_text_fit(cx+4,ry+5,loc,cols[c].w-8,DIM,rbg);
                }
            }
            hline(bx,ry+FMV_ROW_H-1,r.w,0x161B22);
        }
    }else{
        for(int i=0;i<cnt;i++){
            FmRect r;if(!fmv_item_rect(&L,cnt,scroll,i,&r))continue;
            int cx=x+r.x,cy=y+r.y,isel=fm_is_sel(i),ihov=(i==hov);u32 rbg=0x0D1117;
            if(isel){fm_tint(cx+3,cy+3,r.w-6,r.h-6,cfg_accent,46);outline(cx+3,cy+3,r.w-6,r.h-6,cfg_accent);rbg=0x16273B;}
            else if(ihov){rect(cx+3,cy+3,r.w-6,r.h-6,0x161B22);rbg=0x161B22;}
            const FsEnt*e=&fml_states[wi].entries[i];
            ThEnt*th=0;
            if(!e->is_dir&&ch_has_thumb(e->name)){
                char full[220];int cf=fm_current;fm_current=wi;fm_entry_full(i,full,(int)sizeof full);fm_current=cf;
                th=th_request(&g_th,full,e->size,e->mtime,sys_ticks());
            }
            if(th&&th->state==TH_READY){
                int tx=cx+(r.w-th->w)/2,ty=cy+6+(TH_H-th->h)/2;
                for(int yy=0;yy<th->h;yy++)for(int xx=0;xx<th->w;xx++)px(tx+xx,ty+yy,th->pix[yy*TH_W+xx]);
            }else fm_icon(fmv_icon_kind(e->name,e->is_dir),cx+(r.w-48)/2,cy+12,48);
            u32 tfg=(fm_has_clip&&fm_clip_cut&&isel)?DIM:(e->is_dir?0xF2C14B:TEXT);
            int nl=u8_chars(e->name),per=(r.w-12)/8;char l1[64],l2[64];
            int k=u8_copy(l1,(int)sizeof l1,e->name,per<14?per:14);
            int k2=u8_copy(l2,(int)sizeof l2-4,e->name+k,per<14?per:14);
            if(nl>per*2&&k2>0)cut_sign(l2,u8_prev(l2,k2,k2));
            text_center(cx+r.w/2,cy+68,l1,tfg,rbg);if(l2[0])text_center(cx+r.w/2,cy+84,l2,tfg,rbg);
        }
    }
    if(cnt==0){
        const char*m=v->mode==FMV_TRASH?"The Trash is empty":result?(g_li.state==LI_SCANNING?"Indexing your files...":(fm_search_active()?"No files match your search":"No files in this library")):"This folder is empty";
        text_center(bx+(bw-FMV_SCROLL_W)/2,by+bh/3,m,DIM,0x0D1117);
    }
    /* scrollbar */
    {
        int total=fmv_total_rows(&L,cnt),vis=fmv_vis_rows(&L),ty,th;
        fmv_sb_thumb(bh,total,vis,scroll,&ty,&th);
        if(th>0){
            int sx=bx+bw-FMV_SCROLL_W;
            rect(sx,by,FMV_SCROLL_W,bh,0x10151C);
            int hot=v->sb_drag||in_box(mouse_x,mouse_y,sx,by+ty,FMV_SCROLL_W,th);
            rect(sx+2,by+ty+1,FMV_SCROLL_W-4,th-2,hot?0x6E7681:0x484F58);
        }
    }
    /* the + / - button of the item under the pointer */
    {FmRect pr;
     if(fm_chooser==CH_F_NONE&&!fm_ctx_open&&!fm_dialog&&fmv_pick_rect(&L,cnt,scroll,hov,&pr)){
        int bx0=x+pr.x,by0=y+pr.y,on=fm_is_sel(hov),over=in_box(mouse_x,mouse_y,bx0,by0,pr.w,pr.h);
        rect(bx0,by0,pr.w,pr.h,over?cfg_accent:0x21262D);outline(bx0,by0,pr.w,pr.h,cfg_accent);
        u32 ink=over?0x0D1117:TEXT;
        rect(bx0+4,by0+8,10,2,ink);if(!on)rect(bx0+8,by0+4,2,10,ink);
     }
    }
    fm_draw_details(wi,&L,x,y);

    /* ---- status bar ---- */
    int sb=y+L.status.y;
    rect(x,sb,cw,FMV_STATUS_H,0x161B22);hline(x,sb,cw,BORDER);
    if(fm_paste_err[0])text(x+10,sb+3,fm_paste_err,RED,0x161B22);
    else{
        char stat[120];long long ssz=-1;
        int nsel=fm_sel_count();
        if(nsel==1&&sel>=0&&sel<cnt&&!fml_states[wi].entries[sel].is_dir)ssz=(long long)fml_states[wi].entries[sel].size;
        fmv_status(stat,(int)sizeof stat,cnt,nsel,ssz,result&&g_li.state==LI_SCANNING,g_li.nfiles);
        if(v->mode==FMV_TRASH){                         /* and how full the Trash is */
            char a[24];int p=slen(stat);unsigned long long cap=tr_cap();
            p=fmz_put_str(stat,p,"   |   ");fmz_size(g_tr_used,a);p=fmz_put_str(stat,p,a);
            if(cap){fmz_size(cap,a);p=fmz_put_str(stat,p," of ");p=fmz_put_str(stat,p,a);}
            stat[p]=0;
        }
        text(x+10,sb+3,stat,DIM,0x161B22);
        int sl=slen(stat)*8;
        const char*warn=v->trunc?"(more items than can be shown)"
            :result&&(g_li.lost_files||g_li.lost_dirs)&&g_li.state==LI_DONE?"(disk has more files than the index holds)":0;
        if(warn){text(x+10+sl+16,sb+3,warn,YELLOW,0x161B22);sl+=16+slen(warn)*8;}
        int right=x+cw-10,left=x+10+sl+24;                /* what is still free on this line */
        {FsStat fs;zero_bytes(&fs,sizeof fs);            /* how full the disk is (no disk access: safe every frame) */
         if(sys_fsstat(&fs)==0&&fss_valid(&fs)){
            char d[64],a[24];int p;
            fmz_size(fss_free_bytes(&fs),a);p=fmz_put_str(d,0,a);p=fmz_put_str(d,p," free of ");
            fmz_size(fss_total_bytes(&fs),a);p=fmz_put_str(d,p,a);d[p]=0;
            int pm=fss_used_permille(&fs),tx=right-p*8,bw=80;
            u32 col=fss_level(pm)==2?RED:(fss_level(pm)==1?0xD29922:cfg_accent);
            if(tx-bw-8>=left){                            /* a narrow window drops it rather than overlap */
                text(tx,sb+3,d,fss_level(pm)?col:DIM,0x161B22);
                rect(tx-bw-8,sb+8,bw,6,0x30363D);rect(tx-bw-8,sb+8,fss_bar_px(pm,bw),6,col);
                right=tx-bw-8-24;
            }
         }
        }
        if(fm_has_clip){
            char cb[60];int p=0;const char*cs=fm_clip_cut?"cut: ":"copied: ";while(*cs)cb[p++]=*cs++;
            p+=u8_copy(cb+p,59-p,fm_clip,58);
            if(right-bd_cells(cb)*8>=left)text(right-bd_cells(cb)*8,sb+3,cb,DIM,0x161B22);
        }
    }
    if(fm_dialog==1&&fm_selected>=0){
        int dw=300,dh=88,ddx=x+(cw-dw)/2,ddy=y+(ch-dh)/2;
        rect(ddx+3,ddy+3,dw,dh,0x050810);
        rect(ddx,ddy,dw,dh,0x1C2128);outline(ddx,ddy,dw,dh,RED);
        rect(ddx,ddy,dw,24,0x2A1010);hline(ddx,ddy+24,dw,0x5A2020);
        int forever=g_fm_forever[wi];
        text_center(ddx+dw/2,ddy+4,forever?"Delete for good?":"Move to Trash?",RED,0x2A1010);
        {int ns=fm_sel_count();char what[24];
         if(ns>1){int p=fmz_put_u64(what,0,(u64)ns);p=fmz_put_str(what,p," items");what[p]=0;}
         text_center(ddx+dw/2,ddy+34,ns>1?what:fm_entries[fm_selected].name,TEXT,0x1C2128);}
        int yhov=in_box(mouse_x,mouse_y,ddx+30,ddy+60,80,22);
        int nhov=in_box(mouse_x,mouse_y,ddx+dw-110,ddy+60,80,22);
        rect(ddx+30,ddy+60,80,22,yhov?RED:0x6B1010);outline(ddx+30,ddy+60,80,22,RED);
        text_center(ddx+70,ddy+62,forever?"Delete":"Move",yhov?WHITE:TEXT,yhov?RED:0x6B1010);
        rect(ddx+dw-110,ddy+60,80,22,nhov?0x21262D:0x13161B);outline(ddx+dw-110,ddy+60,80,22,BORDER);
        text_center(ddx+dw-70,ddy+62,"Cancel",TEXT,nhov?0x21262D:0x13161B);
    }
    if(fm_dialog>=5){
        FmTrDlg d;fm_tr_dlg(w,fm_dialog,&d);
        rect(d.x+3,d.y+3,d.w,d.h,0x050810);rect(d.x,d.y,d.w,d.h,0x1C2128);outline(d.x,d.y,d.w,d.h,fm_dialog==6?cfg_accent:RED);
        const char*title=fm_dialog==5?"Not done":fm_dialog==6?"Trash settings":"Empty Trash?";
        text_center(d.x+d.w/2,d.y+6,title,TEXT,0x1C2128);
        if(fm_dialog==5){
            fm_text_fit(d.x+12,d.y+34,g_tr_msg1,d.w-24,TEXT,0x1C2128);
            fm_text_fit(d.x+12,d.y+54,g_tr_msg2,d.w-24,DIM,0x1C2128);
        }else if(fm_dialog==7){
            text_center(d.x+d.w/2,d.y+44,"Everything in it is deleted for good.",TEXT,0x1C2128);
        }
        static const char*const step[4]={"-10","-1","+1","+10"};
        int on=0,days=30;
        if(fm_dialog==6){
            tr_auto_get(&on,&days);
            text(d.x+12,d.y+36,"Auto-delete old items",TEXT,0x1C2128);
            char t[32];int p=fmz_put_str(t,0,"after ");p=fmz_put_u64(t,p,(u64)days);p=fmz_put_str(t,p,days==1?" day":" days");t[p]=0;
            text(d.x+12,d.y+68,t,on?TEXT:DIM,0x1C2128);
        }
        for(int b=0;b<d.n;b++){
            int hot=in_box(mouse_x,mouse_y,d.b[b].x,d.b[b].y,d.b[b].w,d.b[b].h);
            const char*lab=fm_dialog==5?"OK":fm_dialog==7?(b?"Cancel":"Empty"):b==0?(on?"On":"Off"):b<5?step[b-1]:"Close";
            rect(d.b[b].x,d.b[b].y,d.b[b].w,d.b[b].h,hot?cfg_accent:0x21262D);outline(d.b[b].x,d.b[b].y,d.b[b].w,d.b[b].h,BORDER);
            text_center(d.b[b].x+d.b[b].w/2,d.b[b].y+3,lab,hot?BG:TEXT,hot?cfg_accent:0x21262D);
        }
    }
    if(fm_dialog==2){
        FmRect b;
        if(!fm_rn_box(wi,&b)){fm_dialog=0;fm_dlg_has_err=0;}      /* scrolled or resized away: give up */
        else{
            /* hide the old name under it: in the grid it may have two lines */
            FmLayout L;fm_layout(wi,&L);FmRect it;
            fmv_item_rect(&L,fml_states[wi].count,fml_states[wi].scroll,fml_states[wi].selected,&it);
            if(L.list_mode){
                int old=slen(fml_states[wi].entries[fml_states[wi].selected].name)*8+8;
                rect(b.x,b.y,old>304?304:old,b.h,0x16273B);
            }else rect(wins[wi].x+it.x+4,b.y,it.w-8,34,0x16273B);
            fld_draw(b.x,b.y,b.w,&fm_dlg_le,1);
            if(fm_dlg_has_err){
                int ew=slen(fm_dlg_err)*8+12;
                rect(b.x,b.y+22,ew,20,0x2A1010);outline(b.x,b.y+22,ew,20,RED);text(b.x+6,b.y+24,fm_dlg_err,RED,0x2A1010);
            }
        }
    }
    if(fm_dialog==3){
        int dw=320,dh=FM_NAME_DLG_H,ddx=x+(cw-dw)/2,ddy=y+(ch-dh)/2;
        rect(ddx,ddy,dw,dh,0x1C2128);outline(ddx,ddy,dw,dh,cfg_accent);
        rect(ddx,ddy,dw,24,0x161B22);hline(ddx,ddy+24,dw,BORDER);
        text_center(ddx+dw/2,ddy+4,"New Folder",TEXT,0x161B22);
        text(ddx+8,ddy+30,"Folder name:",DIM,0x1C2128);
        fld_draw(ddx+8,ddy+48,dw-16,&fm_dlg_le,1);
        int ohov=in_box(mouse_x,mouse_y,ddx+dw/2-34,ddy+76,64,20);
        rect(ddx+dw/2-34,ddy+76,64,20,ohov?cfg_accent:0x21262D);
        text_center(ddx+dw/2,ddy+78,"Create",ohov?BG:TEXT,ohov?cfg_accent:0x21262D);
        if(fm_dlg_has_err)text(ddx+8,ddy+98,fm_dlg_err,RED,0x1C2128);
    }
    if(fm_dialog==4){
        int dw=320,dh=FM_PROP_DLG_H,ddx=x+(cw-dw)/2,ddy=y+(ch-dh)/2;
        rect(ddx,ddy,dw,dh,0x1C2128);outline(ddx,ddy,dw,dh,cfg_accent);
        rect(ddx,ddy,dw,24,0x161B22);hline(ddx,ddy+24,dw,BORDER);
        text_center(ddx+dw/2,ddy+4,"Properties",TEXT,0x161B22);
        text(ddx+8,ddy+30,"Owner (username):",DIM,0x1C2128);
        int ofx=ddx+8,ofy=ddy+46,ofw=dw-16,ofh=20;
        fld_draw(ofx,ofy,ofw,&fm_prop_le,fm_prop_field==1);
        text(ddx+8,ddy+72,"Permissions (octal, e.g. 644):",DIM,0x1C2128);
        int pfx2=ddx+8,pfy=ddy+88,pfw=60,pfh=20;
        fld_draw(pfx2,pfy,pfw,&fm_dlg_le,fm_prop_field==0);
        if(fm_selected>=0&&fm_selected<fm_count){                                   /* the size: a file's own, a folder's measured in the background */
            const FsEnt*pe=&fm_entries[fm_selected];char szv[28],szd[48];
            if(pe->is_dir){char sp[220];fm_entry_full(fm_selected,sp,sizeof sp);fm_fsz_show(sp,szv,sizeof szv,szd,sizeof szd);}
            else{fmz_size(pe->size,szv);fmz_size_exact(pe->size,szd);}
            text(ddx+8,ddy+114,"Size:",DIM,0x1C2128);
            fm_text_fit(ddx+8,ddy+130,szv,dw-16,TEXT,0x1C2128);
            fm_text_fit(ddx+8,ddy+148,szd,dw-16,DIM,0x1C2128);
        }
        int ohov=in_box(mouse_x,mouse_y,ddx+dw/2-64,ddy+dh-32,60,22);
        rect(ddx+dw/2-64,ddy+dh-32,60,22,ohov?cfg_accent:0x21262D);
        text_center(ddx+dw/2-34,ddy+dh-29,"Apply",ohov?BG:TEXT,ohov?cfg_accent:0x21262D);
        int chov2=in_box(mouse_x,mouse_y,ddx+dw/2+4,ddy+dh-32,60,22);
        rect(ddx+dw/2+4,ddy+dh-32,60,22,chov2?0x21262D:0x161B22);outline(ddx+dw/2+4,ddy+dh-32,60,22,BORDER);
        text_center(ddx+dw/2+34,ddy+dh-29,"Cancel",TEXT,chov2?0x21262D:0x161B22);
        if(fm_dlg_has_err)text(ddx+8,ddy+dh-52,fm_dlg_err,RED,0x1C2128);
    }
    if(fm_ctx_open){
        FmMenuItem mi[FMV_MENU_MAX];int mn=fm_menu_build(mi,result,sel);
        int mh=fmv_menu_h(mi,mn),mx2,my2;
        fmv_menu_place(fm_ctx_x,fm_ctx_y,FMV_MENU_W,mh,w->x,w->y,w->w,w->h,&mx2,&my2);
        rect(mx2+3,my2+3,FMV_MENU_W,mh,0x050810);rect(mx2,my2,FMV_MENU_W,mh,0x1C2128);outline(mx2,my2,FMV_MENU_W,mh,BORDER);hline(mx2+1,my2,FMV_MENU_W-2,cfg_accent);
        for(int q=0;q<mn;q++){
            int iy=my2+fmv_menu_y(mi,q);
            if(mi[q].id==FMX_SEP){hline(mx2+8,iy+FMV_MENU_SEP_H/2,FMV_MENU_W-16,BORDER);continue;}
            int on=mi[q].enabled,hot=(fm_ctx_hov==q&&on);
            if(hot)rect(mx2+1,iy,FMV_MENU_W-2,FMV_MENU_ITEM_H,cfg_accent);
            text(mx2+14,iy+4,fmv_menu_label(mi[q].id),hot?BG:(on?TEXT:0x484F58),hot?cfg_accent:0x1C2128);
        }
    }
}
/* ---- input ---- */
/* Runs the search again after its text changed. */
static void fm_search_changed(void){fm_fill(0);}
static void fm_search_clear(void){le_init(&FV.le,FV.sbuf,(int)sizeof FV.sbuf,0);FV.search_focus=0;fm_fill(0);}

/* ---- the Rename / New Folder / Properties text fields: mouse, keyboard, commit ---- */
static int click_shift(void){return (sys_mods()&MOD_SHIFT)!=0;}        /* Shift+click extends the selection */
static void fld_click(int x,int w,LineEdit*e){le_click(e,le_col_at(e,mouse_x-(x+4),(w-8)/8),click_shift());}      /* x,w = the box drawn by fld_draw */
/* a press in a field (which: 1 = fm_dlg_le, 2 = fm_prop_le) places the cursor and starts a drag: while the button stays down the selection follows the pointer */
static struct{int wi,which,x,w;}g_fld_drag={-1,0,0,0};
static void fld_press(int x,int w,int which){fld_click(x,w,fm_dlg_le_of(fm_current,which));g_fld_drag.wi=fm_current;g_fld_drag.which=which;g_fld_drag.x=x;g_fld_drag.w=w;}
/* once per frame: extend the selection of the field being dragged; the drag ends with the button or with the dialog */
static void fld_drag_frame(void){
    int wi=g_fld_drag.wi;if(wi<0)return;
    fm_current=wi;
    int ok=(mouse_btn&1)&&wi<win_count&&wi<MAX_WINDOWS&&wins[wi].id==WIN_FILES&&wins[wi].visible&&!wins[wi].minimized&&fm_dialog>=2&&fm_dialog<=4&&(g_fld_drag.which!=2||fm_dialog==4);
    if(!ok){g_fld_drag.wi=-1;return;}
    LineEdit*e=fm_dlg_le_of(wi,g_fld_drag.which);
    le_click(e,le_col_at(e,mouse_x-(g_fld_drag.x+4),(g_fld_drag.w-8)/8),1);
}
static void fm_dlg_set_err(const char*m){int i=0;while(m[i]&&i<47){fm_dlg_err[i]=m[i];i++;}fm_dlg_err[i]=0;fm_dlg_has_err=1;}
/* Enter or the button of Rename (2) / New Folder (3): an empty name does nothing; a refusal keeps the dialog open with the reason. */
static int fm_name_too_long(void){                  /* a directory listing carries 31 bytes: a longer name could not be opened */
    if(slen(fm_dlg_buf)<=31)return 0;
    fm_dlg_set_err("Too long: 31 bytes max");return 1;
}
static void fm_dlg_commit(void){
    if(fm_dlg_len<=0)return;
    if(fm_dialog==2&&fm_selected>=0){
        char op[220],np[220];
        {const char*a=fm_dlg_buf,*b=fm_entries[fm_selected].name;int i=0;while(a[i]&&a[i]==b[i])i++;
         if(!a[i]&&!b[i]){fm_dialog=0;fm_dlg_has_err=0;return;}}                    /* the name did not change: nothing to rename */
        if(fm_name_too_long())return;
        fm_entry_full(fm_selected,op,sizeof(op));fm_entry_sibling(fm_selected,fm_dlg_buf,np,sizeof(np));
        if(sys_rename(op,np)<0)fm_dlg_set_err("Name exists or invalid");
        else{fm_dialog=0;fm_dlg_has_err=0;fm_load();}
    }else if(fm_dialog==3){
        if(fm_name_too_long())return;
        char np[220];
        fm_build_path(np,sizeof(np),fm_path,fm_dlg_buf);
        if(sys_mkdir(np)<0)fm_dlg_set_err("Folder already exists");
        else{fm_dialog=0;fm_dlg_has_err=0;fm_load();}
    }
}
/* One key for the dialog (2 rename, 3 new folder, 4 properties) of File Manager window `wi`; returns 1 when the field used it. */
static int fm_dlg_key(int wi,int ch,int shift,int ctrl){
    fm_current=wi;
    if(fm_dialog<2||fm_dialog>4)return 0;
    if(!ctrl&&ch==27){fm_dialog=0;fm_dlg_has_err=0;return 1;}                       /* Esc cancels the dialog */
    if(!ctrl&&ch==9){                                                                /* Tab (Shift+Tab too) switches between the two Properties fields */
        if(fm_dialog==4){fm_prop_field=(fm_prop_field==0);le_select_all(fm_prop_field==0?&fm_dlg_le:&fm_prop_le);}
        return 1;
    }
    if(fm_dialog==4){
        int perm=(fm_prop_field==0);
        if(le_key_f(perm?&fm_dlg_le:&fm_prop_le,ch,shift,ctrl,perm?fld_octal:0)){fm_dlg_has_err=0;return 1;}
        return 0;
    }
    if(!ctrl&&(ch=='\n'||ch=='\r')){fm_dlg_commit();return 1;}
    if(le_key_f(&fm_dlg_le,ch,shift,ctrl,0)){fm_dlg_has_err=0;return 1;}
    return 0;
}
/* One left click inside a File Manager window (the window is already focused and `hit` is its index). */
static void fm_click(int hit){
    Win*w=&wins[hit];
    fm_current=hit;
    int cw2=w->w;
    int fy=w->y+TITLEBAR_H;
    if(fm_chooser!=CH_F_NONE){                                          /* the chooser footer: Select, Cancel, or nothing */
        ChLayout CL;ch_layout(w->w,w->h-TITLEBAR_H,&CL);
        int chit=ch_hit(&CL,mouse_x-w->x,mouse_y-fy);
        if(chit==CH_H_PICK){fm_chooser_pick(hit);return;}
        if(chit==CH_H_CANCEL){wm_close(hit);return;}
        if(chit==CH_H_FOOTER)return;
    }
/* dialog: delete confirm */
                    if(fm_dialog==1&&fm_selected>=0){
                        int dw=300,dh=88;
                        int ddx=w->x+(cw2-dw)/2;
                        int ddy=(w->y+TITLEBAR_H)+(w->h-TITLEBAR_H-dh)/2;
                        if(in_box(mouse_x,mouse_y,ddx+30,ddy+60,80,22)){
                            if(g_qn){fm_q_error("the previous transfer is still finishing");fm_dialog=0;return;}
                            if(fm_in_trash()){                  /* out of the Trash for good */
                                int n=fm_sel_count()>1?fm_sel_list(g_pick):0,q=0;
                                if(!n){fm_entry_full(fm_selected,g_pick[0].path,(int)sizeof g_pick[0].path);n=1;}
                                for(int k=0;k<n;k++){unsigned id=tr_id_of(g_pick[k].path);if(id)q=fm_trash_queue(q,id);}
                                fm_trash_run(q);fm_selected=-1;fm_dialog=0;return;
                            }
                            if(!g_fm_forever[hit]){
                                int n=fm_sel_count()>1?fm_sel_list(g_pick):0;
                                if(!n){fm_entry_full(fm_selected,g_pick[0].path,(int)sizeof g_pick[0].path);g_pick[0].is_dir=fm_entries[fm_selected].is_dir;n=1;}
                                fm_dialog=0;fm_to_trash(g_pick,n);
                                if(fm_dialog!=5)fm_selected=-1;
                                return;
                            }
                            if(fm_sel_count()>1){
                                int n=fm_sel_list(g_pick);
                                fm_queue_start(FTK_DELETE,g_pick,n,"");
                                fm_selected=-1;fm_dialog=0;return;
                            }
                            char dpath[220];
                            fm_entry_full(fm_selected,dpath,sizeof(dpath));
                            ft_err="";
                            int drc;
                            if(fm_entries[fm_selected].is_dir){
                                /* A folder can hold thousands of files: remove it in the background
                                 * with a progress window instead of freezing the desktop. */
                                drc=xfer_begin_delete(dpath,1,fm_entries[fm_selected].name);
                            } else drc=ft_remove_tree(dpath,0,0);          /* one file: a single quick unlink */
                            fm_selected=-1;fm_dialog=0;fm_load();
                            if(drc!=0){int ei=0;while(ft_err[ei]&&ei<47){fm_paste_err[ei]=ft_err[ei];ei++;}fm_paste_err[ei]=0;}
                        } else fm_dialog=0;
                        return;
                    }
                    /* dialog: properties (chmod/chown) */
                    if(fm_dialog==4){
                        int dw=320,dh=FM_PROP_DLG_H;
                        int ddx=w->x+(cw2-dw)/2;
                        int ddy=(w->y+TITLEBAR_H)+(w->h-TITLEBAR_H-dh)/2;
                        int ofx=ddx+8,ofy=ddy+46,ofw=dw-16,ofh=20;
                        int pfx2=ddx+8,pfy=ddy+88,pfw=60,pfh=20;
                        int abx=ddx+dw/2-64,aby=ddy+dh-32,abw=60,abh=22;
                        int cbx=ddx+dw/2+4,cby=ddy+dh-32,cbw=60,cbh=22;
                        if(in_box(mouse_x,mouse_y,ofx,ofy,ofw,ofh)){fm_prop_field=1;fld_press(ofx,ofw,2);}
                        else if(in_box(mouse_x,mouse_y,pfx2,pfy,pfw,pfh)){fm_prop_field=0;fld_press(pfx2,pfw,1);}
                        else if(in_box(mouse_x,mouse_y,abx,aby,abw,abh)){
                            if(fm_selected>=0&&fm_dlg_len==3&&
                               fm_dlg_buf[0]>='0'&&fm_dlg_buf[0]<='7'&&
                               fm_dlg_buf[1]>='0'&&fm_dlg_buf[1]<='7'&&
                               fm_dlg_buf[2]>='0'&&fm_dlg_buf[2]<='7'){
                                char ppath[220];
                                fm_entry_full(fm_selected,ppath,sizeof(ppath));
                                unsigned int newperm=(unsigned int)((fm_dlg_buf[0]-'0')*64+(fm_dlg_buf[1]-'0')*8+(fm_dlg_buf[2]-'0'));
                                int ok=1;
                                if(sys_chmod(ppath,newperm)<0)ok=0;
                                UserTable owtab;
                                if(ok&&auth_table_load(AUTH_PATH,&owtab)){
                                    int owidx=auth_find_user(&owtab,fm_prop_owner_buf);
                                    if(owidx>=0){
                                        unsigned int newuid=(unsigned int)owtab.users[owidx].uid;
                                        if(newuid!=fm_prop_uid){
                                            if(sys_chown(ppath,newuid,newuid)<0)ok=0;
                                        }
                                    } else ok=0;
                                }
                                if(ok){fm_dialog=0;fm_dlg_has_err=0;fm_load();}
                                else{
                                    fm_dlg_has_err=1;
                                    const char*em4="Denied or unknown user";
                                    int ei4=0;while(em4[ei4]&&ei4<47){fm_dlg_err[ei4]=em4[ei4];ei4++;}fm_dlg_err[ei4]=0;
                                }
                            } else {
                                fm_dlg_has_err=1;
                                const char*em5="Perm must be 3 digits 0-7";
                                int ei5=0;while(em5[ei5]&&ei5<47){fm_dlg_err[ei5]=em5[ei5];ei5++;}fm_dlg_err[ei5]=0;
                            }
                        } else if(in_box(mouse_x,mouse_y,cbx,cby,cbw,cbh)){fm_dialog=0;fm_dlg_has_err=0;}
                        else if(!in_box(mouse_x,mouse_y,ddx,ddy,dw,dh)){fm_dialog=0;fm_dlg_has_err=0;}
                        return;
                    }
                    /* rename in place: a click elsewhere keeps the new name, or drops it if it is refused */
                    if(fm_dialog==2){
                        FmRect b;
                        if(fm_rn_box(hit,&b)&&in_box(mouse_x,mouse_y,b.x,b.y,b.w,b.h))fld_press(b.x,b.w,1);
                        else{fm_dlg_commit();if(fm_dialog==2){fm_dialog=0;fm_dlg_has_err=0;}}
                        return;
                    }
                    /* dialog: new folder (one text field and one button) */
                    if(fm_dialog==3){
                        int dw=320,dh=FM_NAME_DLG_H;
                        int ddx=w->x+(cw2-dw)/2;
                        int ddy=(w->y+TITLEBAR_H)+(w->h-TITLEBAR_H-dh)/2;
                        if(in_box(mouse_x,mouse_y,ddx+8,ddy+48,dw-16,20))fld_press(ddx+8,dw-16,1);
                        else if(in_box(mouse_x,mouse_y,ddx+dw/2-34,ddy+76,64,20))fm_dlg_commit();
                        else if(!in_box(mouse_x,mouse_y,ddx,ddy,dw,dh)){fm_dialog=0;fm_dlg_has_err=0;}
                        return;
                    }
                    
    /* FM context menu clicks */
    if(fm_ctx_open){
        FmMenuItem mi[FMV_MENU_MAX];int mn=fm_menu_build(mi,fm_result_mode(),fm_selected);
        int mh=fmv_menu_h(mi,mn),mx2,my2;
        fmv_menu_place(fm_ctx_x,fm_ctx_y,FMV_MENU_W,mh,w->x,w->y,w->w,w->h,&mx2,&my2);
        int ci=fmv_menu_at(mi,mn,mx2,my2,mouse_x,mouse_y);
        fm_ctx_open=0;
        if(ci>=0&&mi[ci].enabled)fm_do_action(mi[ci].id);
        return;
    }
    if(fm_dialog>=5){fm_tr_dlg_click(w);return;}
    FmLayout L;fm_layout(hit,&L);
    int rx=mouse_x-w->x,ry=mouse_y-fy;
    if(fm_in_trash()&&L.search.w>0&&fmv_in(&L.search,rx,ry)){if(rx<L.search.x+104)fm_do_action(FMX_EMPTY);return;}
    int in_search=(L.search.w>0&&fmv_in(&L.search,rx,ry));
    if(!in_search)FV.search_focus=0;
    /* toolbar */
    if(fmv_in(&L.back,rx,ry)){fm_go_back();return;}
    if(fmv_in(&L.fwd,rx,ry)){fm_go_fwd();return;}
    if(fmv_in(&L.up,rx,ry)){fm_go_up();return;}
    if(fmv_in(&L.reload,rx,ry)){fm_load();return;}
    if(fmv_in(&L.viewlist,rx,ry)){fm_set_view(FMV_LIST);return;}
    if(fmv_in(&L.viewgrid,rx,ry)){fm_set_view(FMV_GRID);return;}
    if(fmv_in(&L.detbtn,rx,ry)){FV.details=!FV.details;FV.det_auto=FV.details;return;}      /* closing it by hand stops it opening by itself */
    if(in_search){
        if(FV.le.len>0&&rx>=L.search.x+L.search.w-22){fm_search_clear();return;}
        FV.search_focus=1;
        int maxc=(L.search.w-26-22)/8;
        le_click(&FV.le,le_col_at(&FV.le,rx-(L.search.x+26),maxc),click_shift());
        return;
    }
    if(fmv_in(&L.addr,rx,ry)){
        if(!fm_result_mode()){
            FmCrumb cr[FMV_CRUMB_MAX];int cn=fmv_crumbs(fm_path,L.addr.w-8,cr,FMV_CRUMB_MAX);
            int c=fmv_crumb_at(cr,cn,rx-L.addr.x-4);
            if(c>=0&&c<cn-1){char np[200];int pl=cr[c].plen;if(pl>199)pl=199;for(int k=0;k<pl;k++)np[k]=fm_path[k];np[pl]=0;fm_goto(FMV_FOLDER,0,np,1);}
        }
        return;
    }
    /* sidebar */
    {
        int sid=fmv_side_at(&L,rx,ry);
        if(sid==FMV_SIDE_DISK){fm_goto(FMV_FOLDER,0,"",1);return;}
        if(sid==FMV_SIDE_TRASH){if(fm_chooser==CH_F_NONE)fm_goto(FMV_TRASH,0,"",1);return;}
        if(sid>0){fm_goto(FMV_LIBRARY,sid-1,"",1);return;}
        if(L.side_on&&rx<L.side.w&&ry>=L.side.y&&ry<L.side.y+L.side.h)return;
    }
    /* column headers: click = sort by that column, click again = reverse */
    if(L.list_mode){
        FmCol cols[8];int ncol=fmv_columns(L.body.w,fm_result_mode(),cols);
        int cid=fmv_head_at(&L,cols,ncol,rx,ry);
        if(cid>=0){int key=fmv_col_sort_key(cid);if(key>=0)fm_set_sort(key);return;}
    }
    /* scrollbar */
    {
        FmRect sb;fmv_sb_rect(&L,&sb);
        int total=fmv_total_rows(&L,fm_count),vis=fmv_vis_rows(&L),ty,th;fmv_sb_thumb(sb.h,total,vis,fm_scroll,&ty,&th);
        if(th>0&&fmv_in(&sb,rx,ry)){FV.sb_drag=1;fm_scroll=fmv_sb_scroll_at(sb.h,total,vis,ry-sb.y);return;}
    }
    /* the files */
    if(fmv_in(&L.body,rx,ry)){
        int it=fmv_item_at(&L,fm_count,fm_scroll,rx,ry);
        int mods=fm_chooser==CH_F_NONE?sys_mods()&(MOD_SHIFT|MOD_CTRL):0;
        if(it<0){if(!mods)fm_select_one(-1);fm_last_fi=-1;fm_dialog=0;fm_ctx_open=0;return;}
        {FmRect pr;                                          /* the + / - button: the same as Ctrl+click */
         if(fm_chooser==CH_F_NONE&&fmv_pick_rect(&L,fm_count,fm_scroll,it,&pr)&&fmv_in(&pr,rx,ry))mods=MOD_CTRL;}
        if(mods){                                            /* Ctrl toggles, Shift takes a range; neither is half a double-click */
            if(mods&MOD_SHIFT)fm_range(it,(mods&MOD_CTRL)!=0);else fm_toggle(it);
            fm_last_fi=-1;fm_dialog=0;fm_ctx_open=0;FV.search_focus=0;
            return;
        }
        if(it==fm_last_fi&&(g_now_ticks-fm_last_tick)<FM_DBLCLICK_TICKS){fm_last_fi=-1;fm_last_tick=0;fm_activate(it);return;}
        fm_select_one(it);fm_last_fi=it;fm_last_tick=g_now_ticks;fm_dialog=0;fm_ctx_open=0;
        if(FV.det_auto)FV.details=1;
        {FmLayout L2;fm_layout(hit,&L2);fm_scroll=fmv_reveal(&L2,fm_count,fm_scroll,it);}      /* the details panel opening can change the width */
    }
}

/* Right click inside a File Manager window: select what is under the pointer and open the menu. */
static void fm_rclick(int wi){
    fm_current=wi;Win*w=&wins[wi];
    if(fm_chooser!=CH_F_NONE)return;                      /* a chooser has no menu: nothing in it can change files */
    FmLayout L;fm_layout(wi,&L);
    int rx=mouse_x-w->x,ry=mouse_y-(w->y+TITLEBAR_H);
    if(fm_dialog==2){                                     /* on the rename box: Cut / Copy / Paste */
        FmRect b;
        if(fm_rn_box(wi,&b)&&in_box(mouse_x,mouse_y,b.x,b.y,b.w,b.h)){
            LineEdit*e=&fm_dlg_le;
            cm_build(&tmenu,CMK_FIELD,wi,le_has_sel(e),0,0,clip_has_text(),e->len>0);
            tmenu.aux=1;cm_set_enabled(&tmenu,CM_HISTORY,cbh_count(&g_cbh)>0);
            cm_place(&tmenu,mouse_x,mouse_y,PANEL_X,(int)FB_H-TBAR_H);
            tmenu.open=1;tmenu.hov=-1;rctx_open=0;fm_ctx_open=0;
            return;
        }
    }
    g_fm_side_menu[wi]=0;
    if(L.side_on&&fmv_side_at(&L,rx,ry)==FMV_SIDE_TRASH){  /* the sidebar's Trash row */
        tr_summary();g_fm_side_menu[wi]=1;
        fm_dialog=0;FV.search_focus=0;fm_ctx_x=mouse_x;fm_ctx_y=mouse_y;fm_ctx_hov=-1;fm_ctx_open=1;return;
    }
    if(!fmv_in(&L.body,rx,ry))return;                     /* otherwise only the file area has a menu */
    if(fm_in_trash())tr_summary();
    int it=fmv_item_at(&L,fm_count,fm_scroll,rx,ry);
    if(it>=0&&fm_multi()&&fm_is_sel(it))fm_selected=it;      /* on a selected item: the menu is for the whole selection */
    else fm_select_one(it);
    fm_dialog=0;FV.search_focus=0;
    fm_ctx_x=mouse_x;fm_ctx_y=mouse_y;fm_ctx_hov=-1;fm_ctx_open=1;
}

/* One key for the focused File Manager window (no dialog open). Returns 1 when the key was used. */
static int fm_key(int wi,int ch,int shift,int ctrl){
    fm_current=wi;
    FmLayout L;fm_layout(wi,&L);
    if(FV.search_focus){
        char before[64];fmv_pcopy(before,FV.sbuf,64);
        if(ch==27){fm_search_clear();return 1;}
        if(ch=='\n'||ch=='\r'){FV.search_focus=0;return 1;}
        if(ch==FMK_DOWN){FV.search_focus=0;fm_selected=fmv_nav(&L,fm_count,fm_selected,FMK_DOWN);return 1;}
        int used=le_key(&FV.le,ch,shift,ctrl);
        if(!fmv_pstreq(before,FV.sbuf))fm_search_changed();
        return used;
    }
    if(fm_chooser!=CH_F_NONE){                            /* Esc closes (after clearing a search), Enter picks, file-changing keys do nothing */
        int a=ch_key(fm_chooser,ch,ctrl,fm_chooser_can_pick(),FMK_DELETE);
        if(a==CH_A_CANCEL&&!fm_search_active()){wm_close(wi);return 1;}
        if(a==CH_A_PICK){fm_chooser_pick(wi);return 1;}
        if(a==CH_A_SWALLOW)return 1;
    }
    if(ctrl){
        if(ch=='f'||ch=='F'){if(!fm_in_trash())FV.search_focus=1;return 1;}
        if((ch=='a'||ch=='A')&&fm_chooser==CH_F_NONE){fm_select_all();return 1;}
        if(ch=='c'||ch=='C'){fm_do_action(FMX_COPY);return 1;}
        if(ch=='x'||ch=='X'){fm_do_action(FMX_CUT);return 1;}
        if(ch=='v'||ch=='V'){fm_do_action(FMX_PASTE);return 1;}
        if(ch=='r'||ch=='R'){fm_load();return 1;}
        return 0;
    }
    if((ch>=FMK_UP&&ch<=FMK_END)||ch==FMK_PGUP||ch==FMK_PGDN){
        {int to=fmv_nav(&L,fm_count,fm_selected,ch);
         if(shift&&to>=0&&fm_selected>=0&&fm_chooser==CH_F_NONE)fm_range(to,0);else fm_select_one(to);}
        if(FV.det_auto&&fm_selected>=0)FV.details=1;
        {FmLayout L2;fm_layout(wi,&L2);fm_scroll=fmv_reveal(&L2,fm_count,fm_scroll,fm_selected);}
        return 1;
    }
    if(ch=='\n'||ch=='\r'){fm_activate(fm_selected);return 1;}
    if(ch==8||ch==127){fm_go_up();return 1;}
    if(ch==FMK_DELETE){fm_do_action(FMX_DELETE);if(shift&&fm_dialog==1)g_fm_forever[wi]=1;return 1;}
    if(ch==27){if(fm_ctx_open)fm_ctx_open=0;else if(fm_search_active())fm_search_clear();else fm_select_one(-1);return 1;}
    if(le_is_text(ch)&&!fm_in_trash()){FV.search_focus=1;le_key(&FV.le,ch,shift,0);fm_search_changed();return 1;}   /* typing starts a search */
    return 0;
}

static void fm_wheel(int wi,int delta){
    fm_current=wi;FmLayout L;fm_layout(wi,&L);
    fm_scroll=fmv_wheel(&L,fm_count,fm_scroll,delta);
}

/* every frame: which item is under the pointer, the scrollbar drag, the menu's hover entry */
static void fm_frame_input(void){
    int sv=fm_current;
    for(int k=0;k<win_count;k++){
        if(wins[k].id!=WIN_FILES||!wins[k].visible)continue;
        fm_current=k;fm_hovered=-1;
        if(wins[k].minimized){FV.sb_drag=0;continue;}
        Win*wf=&wins[k];FmLayout L;fm_layout(k,&L);
        int rx=mouse_x-wf->x,ry=mouse_y-(wf->y+TITLEBAR_H);
        fm_hovered=fmv_item_at(&L,fm_count,fm_scroll,rx,ry);
        if(FV.sb_drag){
            if(mouse_btn&1){
                FmRect sb;fmv_sb_rect(&L,&sb);
                fm_scroll=fmv_sb_scroll_at(sb.h,fmv_total_rows(&L,fm_count),fmv_vis_rows(&L),ry-sb.y);
            }else FV.sb_drag=0;
        }
        fm_scroll=fmv_scroll_clamp(&L,fm_count,fm_scroll);                  /* the window may have been resized */
        if(fm_ctx_open){
            FmMenuItem mi[FMV_MENU_MAX];int mn=fm_menu_build(mi,fm_result_mode(),fm_selected);
            int mh=fmv_menu_h(mi,mn),mx2,my2;
            fmv_menu_place(fm_ctx_x,fm_ctx_y,FMV_MENU_W,mh,wf->x,wf->y,wf->w,wf->h,&mx2,&my2);
            fm_ctx_hov=fmv_menu_at(mi,mn,mx2,my2,mouse_x,mouse_y);
        }else fm_ctx_hov=-1;
    }
    fm_current=sv;
}

