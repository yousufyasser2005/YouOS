/* trash.h -- the Trash: where Delete puts things. Included by files.h.
 *
 * On disk, in /ycfs/.trash (hidden in the File Manager and the libraries):
 *   <id>/<name>   the item itself, moved there by one rename, so nothing is copied
 *   <id>.i        "deleted-at \n size \n folder it came from \n name \n"
 *   auto          "on days \n"   the auto-delete setting
 * The Trash may hold at most 15% of the disk; what would not fit is refused. One Trash for the whole disk. */
#ifndef YOUOS_TRASH_H
#define YOUOS_TRASH_H

#define TR_ROOT    "/ycfs/.trash"
#define TR_MAX     500                     /* two names each, and a folder lists at most 1024 */
#define TR_PERCENT 15

typedef struct {
    unsigned id;
    unsigned long long at, size, mtime, ctime;
    char from[200], name[32];
    u8 is_dir;
} TrItem;
static TrItem g_tr[TR_MAX];
static int g_tr_n;
static unsigned long long g_tr_used;       /* bytes, as of the last scan */

static unsigned long long tr_now(void){
    u64 r=sys_rtc();
    return r?fst_from_civil((int)(r>>40),(int)((r>>32)&0xFF),(int)((r>>24)&0xFF),(int)((r>>16)&0xFF),(int)((r>>8)&0xFF),(int)(r&0xFF)):0;
}
/* The most the Trash may hold; 0 = the disk cannot be asked. */
static unsigned long long tr_cap(void){
    FsStat fs;zero_bytes(&fs,sizeof fs);
    if(sys_fsstat(&fs)!=0||!fss_valid(&fs))return 0;
    return fss_total_bytes(&fs)/100*TR_PERCENT;
}
/* TR_ROOT/<id> + tail */
static void tr_path(char*out,unsigned id,const char*tail){
    int p=fmz_put_str(out,0,TR_ROOT "/");p=fmz_put_u64(out,p,id);p=fmz_put_str(out,p,tail);out[p]=0;
}
/* The id in "/ycfs/.trash/<id>/<name>", 0 if the path is not one. */
static unsigned tr_id_of(const char*path){
    const char*r=TR_ROOT "/";
    while(*r)if(*path++!=*r++)return 0;
    unsigned v=0;while(*path>='0'&&*path<='9')v=v*10+(unsigned)(*path++-'0');
    return *path=='/'?v:0;
}
static int tr_read(const char*path,char*buf,int cap){
    int fd=sys_open(path,0);if(fd<0)return -1;
    long long n=sys_fread(fd,buf,(u64)(cap-1));sys_close(fd);
    if(n<0)return -1;
    buf[n]=0;return (int)n;
}
/* The next line of an info file into out. */
static const char*tr_line(const char*s,char*out,int cap){
    int n=0;while(*s&&*s!='\n'){if(n<cap-1)out[n++]=*s;s++;}
    out[n]=0;return *s?s+1:s;
}
static unsigned long long tr_num(const char*s){unsigned long long v=0;while(*s>='0'&&*s<='9')v=v*10+(unsigned)(*s++-'0');return v;}

static int tr_load_info(unsigned id,TrItem*t){
    char p[64],buf[320],num[24];tr_path(p,id,".i");
    if(tr_read(p,buf,(int)sizeof buf)<=0)return 0;
    const char*s=buf;
    s=tr_line(s,num,sizeof num);t->at=tr_num(num);
    s=tr_line(s,num,sizeof num);t->size=tr_num(num);
    s=tr_line(s,t->from,sizeof t->from);
    tr_line(s,t->name,sizeof t->name);
    t->id=id;
    return t->name[0]!=0;
}

/* Reads what is in the Trash. A note without its item (an interrupted move) is removed. */
static void tr_scan(void){
    static FsEnt page[32],one[1];
    static unsigned ids[TR_MAX];
    int nid=0;
    for(long skip=0;;){
        long n=sys_readdir3(TR_ROOT,page,32,skip);if(n<=0)break;
        for(long i=0;i<n&&nid<TR_MAX;i++){
            const char*nm=page[i].name;unsigned v=0;int k=0;
            while(nm[k]>='0'&&nm[k]<='9')v=v*10+(unsigned)(nm[k++]-'0');
            if(v&&nm[k]=='.'&&nm[k+1]=='i'&&!nm[k+2])ids[nid++]=v;
        }
        skip+=n;if(n<32)break;
    }
    g_tr_n=0;g_tr_used=0;
    for(int i=0;i<nid;i++){
        TrItem*t=&g_tr[g_tr_n];char d[64];tr_path(d,ids[i],"");
        if(!tr_load_info(ids[i],t))continue;
        if(sys_readdir3(d,one,1,0)!=1){char p[64];tr_path(p,ids[i],".i");sys_unlink(p);sys_unlink(d);continue;}
        t->is_dir=one[0].is_dir;t->mtime=one[0].mtime;t->ctime=one[0].ctime;
        g_tr_used+=t->size;g_tr_n++;
    }
}

/* What the sidebar shows. It has its own copy of the numbers, so looking never moves the list an open Trash view
 * is drawn from. The listing alone says whether anything changed; only then are the notes read. */
static int g_tr_side_n;
static unsigned long long g_tr_side_used,g_tr_side_sig=~0ULL;
static void tr_summary(void){
    static FsEnt page[32];static unsigned ids[TR_MAX];
    int nid=0;unsigned long long sig=0;
    for(long skip=0;;){
        long n=sys_readdir3(TR_ROOT,page,32,skip);if(n<=0)break;
        for(long i=0;i<n;i++){
            const char*nm=page[i].name;unsigned v=0;int k=0;
            while(nm[k]>='0'&&nm[k]<='9')v=v*10+(unsigned)(nm[k++]-'0');
            if(!v)continue;
            if(nm[k]=='.'&&nm[k+1]=='i'&&!nm[k+2]){if(nid<TR_MAX)ids[nid++]=v;sig+=(unsigned long long)v*31+1;}
            else if(!nm[k])sig+=(unsigned long long)v*1009+7;
        }
        skip+=n;if(n<32)break;
    }
    if(sig==g_tr_side_sig)return;
    g_tr_side_sig=sig;g_tr_side_n=0;g_tr_side_used=0;
    for(int i=0;i<nid;i++){
        static TrItem it;char d[64];tr_path(d,ids[i],"");
        if(ft_exists(d)&&tr_load_info(ids[i],&it)){g_tr_side_n++;g_tr_side_used+=it.size;}
    }
}

/* Bytes in a file or folder, added to *sum; stops counting once it is past `stop`. 0 = could not look. */
static int tr_walk(char*path,int len,int depth,unsigned long long*sum,unsigned long long stop){
    if(depth>=24)return 0;
    FsEnt page[4];
    for(long skip=0;;){
        long n=sys_readdir3(path,page,4,skip);if(n<0)return 0;
        for(long i=0;i<n;i++){
            if(!page[i].is_dir)*sum+=page[i].size;
            else{
                int p=len;path[p++]='/';
                for(int k=0;page[i].name[k]&&p<218;k++)path[p++]=page[i].name[k];
                path[p]=0;
                if(!tr_walk(path,p,depth+1,sum,stop))return 0;
                path[len]=0;
            }
            if(*sum>stop)return 1;
        }
        skip+=n;if(n<4)return 1;
    }
}
static int tr_measure(const char*path,int is_dir,unsigned long long*size,unsigned long long stop){
    *size=0;
    if(!is_dir){
        int fd=sys_open(path,0);if(fd<0)return 0;
        long long n=sys_fsize(fd);sys_close(fd);
        if(n<0)return 0;
        *size=(unsigned long long)n;return 1;
    }
    char p[220];int len=0;while(path[len]&&len<219){p[len]=path[len];len++;}p[len]=0;
    return tr_walk(p,len,0,size,stop);
}

/* Moves one item in. 0 = done. */
static int tr_put(const char*path,unsigned long long size){
    unsigned long long now=tr_now();
    unsigned id=(unsigned)(now%1000000000ULL);if(!id)id=1;
    char d[64],info[64];
    sys_mkdir(TR_ROOT);
    for(int tries=0;;tries++,id++){
        tr_path(d,id,"");tr_path(info,id,".i");
        if(!ft_exists(d)&&!ft_exists(info))break;
        if(tries>2000)return -1;
    }
    const char*name=path,*c;for(c=path;*c;c++)if(*c=='/')name=c+1;
    char text[320];int p=fmz_put_u64(text,0,now);text[p++]='\n';p=fmz_put_u64(text,p,size);text[p++]='\n';
    for(const char*s=path+6;s<name-1&&p<280;s++)text[p++]=*s;   /* past "/ycfs/"; empty at the top */
    text[p++]='\n';p=fmz_put_str(text,p,name);text[p++]='\n';
    if(sys_save_file((unsigned long long)info,(unsigned long long)text,(unsigned long long)p)<0)return -1;
    if(sys_mkdir(d)!=0){sys_unlink(info);return -1;}
    char to[104];tr_path(to,id,"/");int q=slen(to);for(int k=0;name[k]&&q<102;k++)to[q++]=name[k];to[q]=0;
    if(sys_rename(path,to)!=0){sys_unlink(d);sys_unlink(info);return -1;}
    return 0;
}

/* Puts an item back where it was, recreating its folder if needed. 0 = done, 1 = that name is taken there, -1 = failed. */
static int tr_restore(unsigned id){
    static TrItem t;
    if(!tr_load_info(id,&t))return -1;
    char to[260];int p=fmz_put_str(to,0,"/ycfs");
    for(int i=0;t.from[i];){
        to[p++]='/';while(t.from[i]&&t.from[i]!='/')to[p++]=t.from[i++];
        to[p]=0;sys_mkdir(to);                        /* fails harmlessly if it is there */
        if(t.from[i]=='/')i++;
    }
    to[p++]='/';p=fmz_put_str(to,p,t.name);to[p]=0;
    if(ft_exists(to))return 1;
    char d[64],info[64],src[104];tr_path(d,id,"");tr_path(info,id,".i");
    tr_path(src,id,"/");int q=fmz_put_str(src,slen(src),t.name);src[q]=0;
    if(sys_rename(src,to)!=0)return -1;
    sys_unlink(d);sys_unlink(info);
    return 0;
}

static void tr_auto_get(int*on,int*days){
    char b[32];*on=0;*days=30;
    if(tr_read(TR_ROOT "/auto",b,sizeof b)<3)return;
    *on=b[0]=='1';
    int d=(int)tr_num(b+2);if(d>=1&&d<=3650)*days=d;
}
static void tr_auto_set(int on,int days){
    char b[32];int p=0;b[p++]=on?'1':'0';b[p++]=' ';p=fmz_put_u64(b,p,(u64)days);b[p++]='\n';
    sys_mkdir(TR_ROOT);
    sys_save_file((unsigned long long)TR_ROOT "/auto",(unsigned long long)b,(unsigned long long)p);
}
#endif
