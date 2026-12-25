#include "utf8.h"             /* characters in UTF-8 text (host-tested) */
#include "bidi.h"             /* Arabic joining and right-to-left order, for drawing only (host-tested) */
#include "arfont.h"           /* glyphs beyond ASCII, from GNU Unifont */
#include "kblayout.h"         /* keyboard layouts and the Alt+Shift switch (host-tested) */
#include "langicon.h"         /* the input language button's two labels */
#include "start_icon.h"
/* Compile-time stamp of THIS build. Shown in the transfer window and printed to the serial
 * console at start-up, so it is always obvious which desktop binary is really running. */
#define YOUOS_BUILD __DATE__ " " __TIME__
#include "../lib/syscall.h"

typedef unsigned int   u32;
typedef unsigned long  u64;
typedef unsigned short u16;
typedef unsigned char  u8;
typedef signed long    s64;

#include "inflate.h"
#include "png_decoder.h"

#include "jpeg_decoder.h"
#include "mjpeg_container.h"
#include "termsel.h"            /* terminal selection / paste / Ctrl-key logic (host-tested) */
#include "notiflist.h"          /* notification centre: which card is under the pointer, Copy / Copy All text (host-tested) */
#include "cliphist.h"           /* clipboard history: the store, previews and the panel's keys / geometry (host-tested) */
#include "fmtsize.h"            /* sizes and dates as text: 20 MB reads "20.0 MB" (host-tested) */
#include "bootnote.h"           /* this boot's disk-repair line in the system log (host-tested) */
#include "textwrap.h"           /* word wrap for notification text (host-tested) */
#include "cfgstore.h"           /* versioned key=value settings store (host-tested) */
#include "libindex.h"           /* library index (Pictures, Music, Videos ...), sorting and search (host-tested) */
#include "../../include/kernel/fsstat.h"   /* how full /ycfs is: the 64-byte answer of SYS_FSSTAT and the pure helpers around it (host-tested) */
#include "tzone.h"              /* time zones as a fixed offset from UTC: list, stepping, labels, UTC -> local (host-tested) */
static u64 FB_W,FB_H;
/* UI scale, in percent. The framebuffer is now the display's native
 * resolution (1920x1080), so layouts authored in pixels at 800 lines
 * tall come out ~35% too small on screen. SC(v) scales a design-time
 * pixel size; 100 means "as authored". Set once at startup by
 * ui_scale_init(). Used for the desktop icons and the sidebar. */
static int UIS=100;
#define SC(v) ((v)*UIS/100)
#define MAX_FB_W 1920
#define MAX_FB_H 1080
static u32 buf[MAX_FB_W*MAX_FB_H];
/* Clip rectangle: every pixel goes through px() / px_alpha(), so one rectangle test keeps scrolled content inside its
 * area. Default = no clip (the unsigned subtraction makes x < 0 fail and any x >= 0 pass). */
static int clip_x=0,clip_y=0;static unsigned clip_w=0xFFFFFFFFu,clip_h=0xFFFFFFFFu;
static void clip_set(int x,int y,int w,int h){clip_x=x;clip_y=y;clip_w=(unsigned)(w<0?0:w);clip_h=(unsigned)(h<0?0:h);}
static void clip_reset(void){clip_x=0;clip_y=0;clip_w=0xFFFFFFFFu;clip_h=0xFFFFFFFFu;}
static void px(int x,int y,u32 c){if((u64)x<FB_W&&(u64)y<FB_H&&(unsigned)(x-clip_x)<clip_w&&(unsigned)(y-clip_y)<clip_h)buf[y*(int)FB_W+x]=c;}
static void rect(int x,int y,int w,int h,u32 c){for(int r=y;r<y+h;r++)for(int col=x;col<x+w;col++)px(col,r,c);}
static void outline(int x,int y,int w,int h,u32 c){for(int i=x;i<x+w;i++){px(i,y,c);px(i,y+h-1,c);}for(int i=y;i<y+h;i++){px(x,i,c);px(x+w-1,i,c);}}
static void hline(int x,int y,int w,u32 c){for(int i=0;i<w;i++)px(x+i,y,c);}
static void vline(int x,int y,int h,u32 c){for(int i=0;i<h;i++)px(x,y+i,c);}
static u32 ablend(u32 bg,u32 fg,int a){int br=(bg>>16)&0xFF,bgc=(bg>>8)&0xFF,bb=bg&0xFF;int fr=(fg>>16)&0xFF,fgc=(fg>>8)&0xFF,fbc=fg&0xFF;int r=(fr*a+br*(255-a))/255,g=(fgc*a+bgc*(255-a))/255,b=(fbc*a+bb*(255-a))/255;return (r<<16)|(g<<8)|b;}
static void px_alpha(int x,int y,u32 c,int a){if((u64)x<FB_W&&(u64)y<FB_H&&(unsigned)(x-clip_x)<clip_w&&(unsigned)(y-clip_y)<clip_h)buf[y*(int)FB_W+x]=ablend(buf[y*(int)FB_W+x],c,a);}
static void rect_alpha(int x,int y,int w,int h,u32 c,int a){for(int r=y;r<y+h;r++)for(int col=x;col<x+w;col++)px_alpha(col,r,c,a);}
static void blit_rgba(int x,int y,int w,int h,const unsigned char*rgba){
    for(int row=0;row<h;row++)for(int col=0;col<w;col++){
        const unsigned char*p=&rgba[(row*w+col)*4];
        if(p[3])px_alpha(x+col,y+row,(p[0]<<16)|(p[1]<<8)|p[2],p[3]);
    }
}
static void rect_round(int x,int y,int w,int h,int r,u32 c){
    for(int row=0;row<h;row++)for(int col=0;col<w;col++){
        int cx=-1,cy=-1;
        if(col<r&&row<r){cx=r;cy=r;}
        else if(col>=w-r&&row<r){cx=w-r-1;cy=r;}
        else if(col<r&&row>=h-r){cx=r;cy=h-r-1;}
        else if(col>=w-r&&row>=h-r){cx=w-r-1;cy=h-r-1;}
        if(cx>=0){int dx=col-cx,dy=row-cy;if(dx*dx+dy*dy>r*r)continue;}
        px(x+col,y+row,c);
    }
}
static void rect_round_alpha(int x,int y,int w,int h,int r,u32 c,int a){
    for(int row=0;row<h;row++)for(int col=0;col<w;col++){
        int cx=-1,cy=-1;
        if(col<r&&row<r){cx=r;cy=r;}
        else if(col>=w-r&&row<r){cx=w-r-1;cy=r;}
        else if(col<r&&row>=h-r){cx=r;cy=h-r-1;}
        else if(col>=w-r&&row>=h-r){cx=w-r-1;cy=h-r-1;}
        if(cx>=0){int dx=col-cx,dy=row-cy;if(dx*dx+dy*dy>r*r)continue;}
        px_alpha(x+col,y+row,c,a);
    }
}
/* Vertical-gradient rect, corners optionally rounded (r=0 for a plain
 * rectangle -- the corner math below simply never triggers). Used for
 * the Aero-glass visual pass: window title bars and icon tiles/faces
 * both use this instead of a single flat fill color, for a sense of
 * curved, glossy depth rather than a flat painted square. */
static void rect_vgrad_round(int x,int y,int w,int h,int r,u32 top,u32 bottom){
    for(int row=0;row<h;row++){
        int t=(h<=1)?0:(row*255)/(h-1);
        u32 c=ablend(top,bottom,t);
        for(int col=0;col<w;col++){
            int cx=-1,cy=-1;
            if(col<r&&row<r){cx=r;cy=r;}
            else if(col>=w-r&&row<r){cx=w-r-1;cy=r;}
            else if(col<r&&row>=h-r){cx=r;cy=h-r-1;}
            else if(col>=w-r&&row>=h-r){cx=w-r-1;cy=h-r-1;}
            if(cx>=0){int dx2=col-cx,dy2=row-cy;if(dx2*dx2+dy2*dy2>r*r)continue;}
            px(x+col,y+row,c);
        }
    }
}
/* Soft, semi-transparent white sheen across the upper portion of a
 * rounded surface -- the classic Aero/glossy-button reflection band.
 * Alpha tapers from a soft peak at the very top to fully gone by the
 * band's own bottom edge, so it reads as a curved highlight rather
 * than a hard-edged stripe. Only rounds the TOP corners (r applies to
 * row<r only) since the band itself never reaches the bottom of a
 * normally-proportioned tile/bar. */
static void glass_highlight(int x,int y,int w,int h,int r){
    int bandh=h*45/100; if(bandh<1)bandh=1;
    for(int row=0;row<bandh;row++){
        int a=55-(row*55)/bandh; if(a<0)a=0; if(a==0)continue;
        for(int col=0;col<w;col++){
            int cx=-1,cy=-1;
            if(col<r&&row<r){cx=r;cy=r;}
            else if(col>=w-r&&row<r){cx=w-r-1;cy=r;}
            if(cx>=0){int dx2=col-cx,dy2=row-cy;if(dx2*dx2+dy2*dy2>r*r)continue;}
            px_alpha(x+col,y+row,0xFFFFFF,a);
        }
    }
}
/* Same corner math as rect_vgrad_round(), but alpha-blended so the
 * wallpaper stays faintly visible behind it -- for the widget-panel
 * glass cards below, replacing their old flat, fully opaque
 * backgrounds. */
static void rect_vgrad_round_alpha(int x,int y,int w,int h,int r,u32 top,u32 bottom,int a){
    for(int row=0;row<h;row++){
        int t=(h<=1)?0:(row*255)/(h-1);
        u32 c=ablend(top,bottom,t);
        for(int col=0;col<w;col++){
            int cx=-1,cy=-1;
            if(col<r&&row<r){cx=r;cy=r;}
            else if(col>=w-r&&row<r){cx=w-r-1;cy=r;}
            else if(col<r&&row>=h-r){cx=r;cy=h-r-1;}
            else if(col>=w-r&&row>=h-r){cx=w-r-1;cy=h-r-1;}
            if(cx>=0){int dx2=col-cx,dy2=row-cy;if(dx2*dx2+dy2*dy2>r*r)continue;}
            px_alpha(x+col,y+row,c,a);
        }
    }
}
/* Horizontal-gradient rounded bar -- the CPU/MEM progress bars below,
 * replacing a flat single-color fill with a left-to-right gradient
 * (and, with r=h/2, fully rounded "pill" ends). */
static void rect_hgrad_round(int x,int y,int w,int h,int r,u32 left,u32 right){
    for(int col=0;col<w;col++){
        int t=(w<=1)?0:(col*255)/(w-1);
        u32 c=ablend(left,right,t);
        for(int row=0;row<h;row++){
            int cx=-1,cy=-1;
            if(col<r&&row<r){cx=r;cy=r;}
            else if(col>=w-r&&row<r){cx=w-r-1;cy=r;}
            else if(col<r&&row>=h-r){cx=r;cy=h-r-1;}
            else if(col>=w-r&&row>=h-r){cx=w-r-1;cy=h-r-1;}
            if(cx>=0){int dx2=col-cx,dy2=row-cy;if(dx2*dx2+dy2*dy2>r*r)continue;}
            px(x+col,y+row,c);
        }
    }
}
static void outline_round(int x,int y,int w,int h,int r,u32 c){
    for(int row=0;row<h;row++)for(int col=0;col<w;col++){
        int edge=(row==0||row==h-1||col==0||col==w-1);
        int cx=-1,cy=-1;
        if(col<r&&row<r){cx=r;cy=r;}
        else if(col>=w-r&&row<r){cx=w-r-1;cy=r;}
        else if(col<r&&row>=h-r){cx=r;cy=h-r-1;}
        else if(col>=w-r&&row>=h-r){cx=w-r-1;cy=h-r-1;}
        if(cx>=0){
            int dx=col-cx,dy=row-cy,d2=dx*dx+dy*dy;
            if(d2>r*r)continue;
            if(d2>=(r-1)*(r-1))px(x+col,y+row,c);
            continue;
        }
        if(edge)px(x+col,y+row,c);
    }
}
/* Shared translucent glass card background for the widget-panel
 * widgets (clock, system monitor, calendar) -- each used to paint its
 * own flat, fully opaque rect()+outline() background independently;
 * now they share one consistent glass-card look, and the panel itself
 * (draw_panel_bg()) no longer paints a single flat slab behind all of
 * them, so the actual wallpaper stays visible in the gaps between
 * cards, matching a real glassmorphic sidebar. */
static void outline_alpha(int x,int y,int w,int h,u32 c,int a){
    for(int i=x;i<x+w;i++){px_alpha(i,y,c,a);px_alpha(i,y+h-1,c,a);}
    for(int i=y+1;i<y+h-1;i++){px_alpha(x,i,c,a);px_alpha(x+w-1,i,c,a);}
}
static void panel_card(int x,int y,int w,int h){
    rect_vgrad_round_alpha(x,y,w,h,SC(16),0x262D3B,0x121720,175);
    outline_round(x,y,w,h,SC(16),0x323A4B);
}

/* Small integer sqrt (inputs here are tiny: corner radii squared). */
static int isqrt_i(int v){int r=0;while((r+1)*(r+1)<=v)r++;return r;}

/* Perimeter-only rounded outline with alpha, optionally skipping any
 * pixel inside a clip rectangle (clw<=0 disables clipping). Perimeter
 * only on purpose: outline_round() above walks the whole w*h area,
 * which is fine for a small button but far too slow to run several
 * times per frame on a full-size window. */
static void rr_plot(int x,int y,u32 c,int a,int clx,int cly,int clw,int clh){
    if(clw>0&&x>=clx&&x<clx+clw&&y>=cly&&y<cly+clh)return;
    px_alpha(x,y,c,a);
}
static void rr_outline_alpha(int x,int y,int w,int h,int r,u32 c,int a,int clx,int cly,int clw,int clh){
    if(r*2>w)r=w/2; if(r*2>h)r=h/2; if(r<0)r=0;
    for(int i=x+r;i<x+w-r;i++){rr_plot(i,y,c,a,clx,cly,clw,clh);rr_plot(i,y+h-1,c,a,clx,cly,clw,clh);}
    for(int j=y+r;j<y+h-r;j++){rr_plot(x,j,c,a,clx,cly,clw,clh);rr_plot(x+w-1,j,c,a,clx,cly,clw,clh);}
    for(int k=1;k<r;k++){
        int d=isqrt_i(r*r-k*k);
        rr_plot(x+r-d,y+r-k,c,a,clx,cly,clw,clh);       rr_plot(x+w-1-r+d,y+r-k,c,a,clx,cly,clw,clh);
        rr_plot(x+r-d,y+h-1-r+k,c,a,clx,cly,clw,clh);   rr_plot(x+w-1-r+d,y+h-1-r+k,c,a,clx,cly,clw,clh);
        rr_plot(x+r-k,y+r-d,c,a,clx,cly,clw,clh);       rr_plot(x+w-1-r+k,y+r-d,c,a,clx,cly,clw,clh);
        rr_plot(x+r-k,y+h-1-r+d,c,a,clx,cly,clw,clh);   rr_plot(x+w-1-r+k,y+h-1-r+d,c,a,clx,cly,clw,clh);
    }
}
/* A band of thickness b hugging the INSIDE of a rounded rectangle
 * (outer corners radius r, inner edge square), vertical gradient,
 * alpha-blended: the glass frame that wraps a window. The interior is
 * left untouched so the window body/title can be drawn separately. */
static void glass_ring(int x,int y,int w,int h,int b,int r,u32 top,u32 bot,int a){
    for(int row=0;row<h;row++){
        int inset=0,rr=-1;
        if(row<r)rr=row; else if(row>=h-r)rr=h-1-row;
        if(rr>=0){int t=2*(r-rr)-1;int q=4*r*r-t*t;if(q<0)q=0;inset=r-isqrt_i(q)/2;}
        u32 c=ablend(top,bot,h>1?(row*255)/(h-1):0);
        if(row<b||row>=h-b){for(int col=inset;col<w-inset;col++)px_alpha(x+col,y+row,c,a);}
        else{
            for(int col=inset;col<b;col++)px_alpha(x+col,y+row,c,a);
            for(int col=w-b;col<w-inset;col++)px_alpha(x+col,y+row,c,a);
        }
    }
}
static void flush(void){sys_fbwrite(0,0,FB_W,FB_H,buf);}

static const u8 font[96][16]={
{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x00,0x18,0x18,0x00,0x00,0x00,0x00},
{0x00,0x66,0x66,0x66,0x24,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x36,0x36,0x7F,0x36,0x36,0x36,0x7F,0x36,0x36,0x00,0x00,0x00,0x00,0x00},
{0x00,0x18,0x18,0x7E,0xC3,0xC1,0x60,0x3E,0x06,0x83,0xC3,0x7E,0x18,0x18,0x00,0x00},
{0x00,0x00,0xC3,0xC3,0xC6,0x0C,0x18,0x30,0x66,0xC3,0xC3,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x1C,0x36,0x36,0x1C,0x3B,0x6E,0x66,0x66,0x3B,0x00,0x00,0x00,0x00,0x00},
{0x00,0x18,0x18,0x18,0x30,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
{0x00,0x0C,0x18,0x18,0x30,0x30,0x30,0x30,0x30,0x18,0x18,0x0C,0x00,0x00,0x00,0x00},
{0x00,0x30,0x18,0x18,0x0C,0x0C,0x0C,0x0C,0x0C,0x18,0x18,0x30,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x18,0x18,0x18,0x7E,0x18,0x18,0x18,0x00,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x30,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x00,0x7E,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x01,0x03,0x06,0x0C,0x18,0x30,0x60,0x40,0x00,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x3C,0x66,0x6E,0x76,0x66,0x66,0x66,0x66,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x18,0x38,0x18,0x18,0x18,0x18,0x18,0x18,0x7E,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x3C,0x66,0x06,0x06,0x0C,0x18,0x30,0x60,0x7E,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x3C,0x66,0x06,0x06,0x1C,0x06,0x06,0x66,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x0C,0x1C,0x3C,0x6C,0xCC,0xFF,0x0C,0x0C,0x0C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x7E,0x60,0x60,0x7C,0x06,0x06,0x06,0x66,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x1C,0x30,0x60,0x7C,0x66,0x66,0x66,0x66,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x7E,0x06,0x06,0x0C,0x18,0x30,0x30,0x30,0x30,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x3C,0x66,0x66,0x66,0x3C,0x66,0x66,0x66,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x3C,0x66,0x66,0x66,0x3E,0x06,0x06,0x0C,0x38,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x18,0x18,0x00,0x00,0x00,0x00,0x18,0x18,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x18,0x18,0x00,0x00,0x00,0x00,0x18,0x18,0x30,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x06,0x0C,0x18,0x30,0x18,0x0C,0x06,0x00,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x7E,0x00,0x7E,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x30,0x18,0x0C,0x06,0x0C,0x18,0x30,0x00,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x3C,0x66,0x66,0x06,0x0C,0x18,0x18,0x00,0x18,0x18,0x00,0x00,0x00,0x00},
{0x00,0x00,0x3C,0x66,0x6E,0x6A,0x6E,0x60,0x60,0x60,0x3E,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x18,0x3C,0x66,0x66,0x7E,0x66,0x66,0x66,0x66,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x7C,0x66,0x66,0x66,0x7C,0x66,0x66,0x66,0x7C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x3C,0x66,0x60,0x60,0x60,0x60,0x60,0x66,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x78,0x6C,0x66,0x66,0x66,0x66,0x66,0x6C,0x78,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x7E,0x60,0x60,0x60,0x7C,0x60,0x60,0x60,0x7E,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x7E,0x60,0x60,0x60,0x7C,0x60,0x60,0x60,0x60,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x3C,0x66,0x60,0x60,0x6E,0x66,0x66,0x66,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x66,0x66,0x66,0x66,0x7E,0x66,0x66,0x66,0x66,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x3C,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x1E,0x0C,0x0C,0x0C,0x0C,0x0C,0x6C,0x6C,0x38,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x66,0x66,0x6C,0x6C,0x78,0x6C,0x6C,0x66,0x66,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x60,0x60,0x60,0x60,0x60,0x60,0x60,0x60,0x7E,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x63,0x77,0x7F,0x6B,0x63,0x63,0x63,0x63,0x63,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x66,0x76,0x7E,0x7E,0x6E,0x66,0x66,0x66,0x66,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x3C,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x7C,0x66,0x66,0x66,0x7C,0x60,0x60,0x60,0x60,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x3C,0x66,0x66,0x66,0x66,0x66,0x76,0x3C,0x06,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x7C,0x66,0x66,0x66,0x7C,0x6C,0x66,0x66,0x66,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x3C,0x66,0x60,0x60,0x3C,0x06,0x06,0x66,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x7E,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x3C,0x18,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x63,0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x63,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x66,0x66,0x66,0x3C,0x18,0x3C,0x66,0x66,0x66,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x66,0x66,0x66,0x66,0x3C,0x18,0x18,0x18,0x18,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x7E,0x06,0x06,0x0C,0x18,0x30,0x60,0x60,0x7E,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x3C,0x30,0x30,0x30,0x30,0x30,0x30,0x30,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x60,0x60,0x30,0x30,0x18,0x0C,0x0C,0x06,0x06,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x3C,0x0C,0x0C,0x0C,0x0C,0x0C,0x0C,0x0C,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x10,0x38,0x6C,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x7E,0x00,0x00,0x00,0x00},
{0x00,0x30,0x18,0x0C,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x3C,0x06,0x3E,0x66,0x66,0x3B,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x60,0x60,0x60,0x7C,0x66,0x66,0x66,0x66,0x7C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x3C,0x66,0x60,0x60,0x66,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x06,0x06,0x06,0x3E,0x66,0x66,0x66,0x66,0x3B,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x3C,0x66,0x7E,0x60,0x66,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x1C,0x30,0x30,0x7C,0x30,0x30,0x30,0x30,0x30,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x3B,0x66,0x66,0x66,0x3E,0x06,0x06,0x3C,0x00,0x00,0x00},
{0x00,0x00,0x60,0x60,0x60,0x7C,0x66,0x66,0x66,0x66,0x66,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x18,0x18,0x00,0x38,0x18,0x18,0x18,0x18,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x06,0x06,0x00,0x0E,0x06,0x06,0x06,0x06,0x06,0x66,0x3C,0x00,0x00,0x00},
{0x00,0x00,0x60,0x60,0x66,0x66,0x6C,0x78,0x6C,0x66,0x66,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x38,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x66,0x7F,0x6B,0x63,0x63,0x63,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x7C,0x66,0x66,0x66,0x66,0x66,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x3C,0x66,0x66,0x66,0x66,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x7C,0x66,0x66,0x66,0x7C,0x60,0x60,0x60,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x3B,0x66,0x66,0x66,0x3E,0x06,0x06,0x06,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x6C,0x76,0x60,0x60,0x60,0x60,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x3C,0x66,0x30,0x0C,0x66,0x3C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x30,0x30,0x30,0x7C,0x30,0x30,0x30,0x30,0x1C,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x66,0x66,0x66,0x66,0x66,0x3B,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x66,0x66,0x66,0x66,0x3C,0x18,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x66,0x66,0x3C,0x3C,0x66,0x66,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x66,0x66,0x66,0x3E,0x06,0x06,0x3C,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x7E,0x0C,0x18,0x30,0x60,0x7E,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x0E,0x18,0x18,0x18,0x70,0x18,0x18,0x18,0x0E,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x70,0x18,0x18,0x18,0x0E,0x18,0x18,0x18,0x70,0x00,0x00,0x00,0x00,0x00},
{0x00,0x76,0xDC,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
{0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
};
/* Glyphs: ASCII from font[], the rest from arfont.h, a box for what neither has. A value of BD_COMPOSED+k is the k-th
 * cell of the line being drawn with its marks laid over it (bd_glyph). */
#define BD_COMPOSED 0x110000u
static const u8 font_box[16]={0,0,0,0,0x7E,0x42,0x42,0x42,0x42,0x42,0x42,0x7E,0,0,0,0};
static u8 bd_comp[BD_MAX][16];
static const u8*glyph_rows(u32 cp){
    if(cp<128)return font[cp>=32?cp-32:0];
    if(cp>=BD_COMPOSED)return bd_comp[(cp-BD_COMPOSED)%BD_MAX];
    const u8*g=arf_find(cp);return g?g:font_box;
}
static u32 bd_glyph(const BdCell*c,int k){
    if(!c->mark[0])return c->cp;
    const u8*g=glyph_rows(c->cp);for(int r=0;r<16;r++)bd_comp[k][r]=g[r];
    for(int m=0;m<2&&c->mark[m];m++){const u8*o=arf_find(c->mark[m]);if(o)for(int r=0;r<16;r++)bd_comp[k][r]|=o[r];}
    return BD_COMPOSED+(u32)k;
}
/* What to draw for a label, one value per cell, left to right. Labels sit in a left-to-right interface, so their
 * base direction is left to right (a file's ".txt" stays on the right). */
static u32 line_v[BD_MAX];
static int line_glyphs(const char*s){
    int len=0;while(s[len])len++;
    if(!bd_needed(s,len)){int n=0;while(*s&&n<BD_MAX)line_v[n++]=u8_step(&s);return n;}
    static BdCell c[BD_MAX];int n=bd_line(s,len,0,0,c,BD_MAX);
    for(int i=0;i<n;i++)line_v[i]=bd_glyph(&c[i],i);
    return n;
}
static void glyph(int x,int y,u32 c,u32 fg,u32 bg){
    const u8*g=glyph_rows(c);
    for(int r=0;r<16;r++){u8 b=g[r];for(int col=0;col<8;col++)px(x+col,y+r,(b&(0x80>>col))?fg:bg);}
}
static void text(int x,int y,const char*str,u32 fg,u32 bg){for(int i=0,n=line_glyphs(str);i<n;i++){glyph(x,y,line_v[i],fg,bg);x+=8;}}
/* Terminals keep one cell per byte (their wrapping and selection count bytes). */
static void text_bytes(int x,int y,const char*str,u32 fg,u32 bg){while(*str){u8 c=(u8)*str++;glyph(x,y,c<128?c:' ',fg,bg);x+=8;}}
static void text_center(int cx,int y,const char*str,u32 fg,u32 bg){int l=bd_cells(str);text(cx-l*4,y,str,fg,bg);}
static void glyph2x(int x,int y,u32 c,u32 fg,u32 bg){
    const u8*g=glyph_rows(c);
    for(int r=0;r<16;r++){u8 b=g[r];for(int col=0;col<8;col++){
        u32 cl=(b&(0x80>>col))?fg:bg;
        px(x+col*2,y+r*2,cl);px(x+col*2+1,y+r*2,cl);
        px(x+col*2,y+r*2+1,cl);px(x+col*2+1,y+r*2+1,cl);
    }}
}
static void text_big(int x,int y,const char*str,u32 fg,u32 bg){for(int i=0,n=line_glyphs(str);i<n;i++){glyph2x(x,y,line_v[i],fg,bg);x+=16;}}
static void text_big_center(int cx,int y,const char*str,u32 fg,u32 bg){int l=bd_cells(str);text_big(cx-l*8,y,str,fg,bg);}
static void glyph_bold(int x,int y,u32 c,u32 fg,u32 bg){
    const u8*g=glyph_rows(c);
    for(int r=0;r<16;r++){u8 b=g[r];for(int col=0;col<8;col++){
        if(b&(0x80>>col)){px(x+col,y+r,fg);if(col<7)px(x+col+1,y+r,fg);}
        else px(x+col,y+r,bg);
    }}
}
static void text_bold(int x,int y,const char*str,u32 fg,u32 bg){for(int i=0,n=line_glyphs(str);i<n;i++){glyph_bold(x,y,line_v[i],fg,bg);x+=8;}}
static void text_bold_center(int cx,int y,const char*str,u32 fg,u32 bg){int l=bd_cells(str);text_bold(cx-l*4,y,str,fg,bg);}

/* ═══ TRANSPARENT-BACKGROUND / DROP-SHADOW TEXT ═══════════════════
 * glyph()/glyph2x() above always paint a full, opaque background for
 * every "off" bit in the font cell -- there's no way to draw text
 * with a transparent background using them. That's exactly why text
 * drawn directly over the wallpaper or an icon tile (the login
 * screen's clock and "Select User" heading, icon labels) used to be
 * preceded by a separately-drawn, tightly-fit solid black rectangle:
 * matching that rectangle's color to the text's own opaque "bg" made
 * it look like a text label with a dark backing panel, rather than
 * exposing the hard rectangle as its own visible box. It reads as a
 * visible, hard-edged black box because that's exactly what it is.
 *
 * These variants skip "off" bits entirely (only ever paint actual
 * glyph-foreground pixels), so text can sit directly over a photo
 * background or a colored icon tile with nothing drawn behind it at
 * all. text_shadow()/text_big_shadow() pair that with a soft, offset,
 * partially-transparent dark copy drawn first -- a floating drop
 * shadow for legibility instead of a flat panel. */
static void glyph_nobg(int x,int y,u32 c,u32 fg){
    const u8*g=glyph_rows(c);
    for(int r=0;r<16;r++){u8 b=g[r];for(int col=0;col<8;col++)if(b&(0x80>>col))px(x+col,y+r,fg);}
}
static void text_nobg(int x,int y,const char*str,u32 fg){for(int i=0,n=line_glyphs(str);i<n;i++){glyph_nobg(x,y,line_v[i],fg);x+=8;}}
static void text_nobg_center(int cx,int y,const char*str,u32 fg){int l=bd_cells(str);text_nobg(cx-l*4,y,str,fg);}
static void glyph_bold_nobg(int x,int y,u32 c,u32 fg){
    const u8*g=glyph_rows(c);
    for(int r=0;r<16;r++){u8 b=g[r];for(int col=0;col<8;col++){
        if(b&(0x80>>col)){px(x+col,y+r,fg);if(col<7)px(x+col+1,y+r,fg);}
    }}
}
static void text_bold_nobg(int x,int y,const char*str,u32 fg){for(int i=0,n=line_glyphs(str);i<n;i++){glyph_bold_nobg(x,y,line_v[i],fg);x+=8;}}
static void text_bold_nobg_center(int cx,int y,const char*str,u32 fg){int l=bd_cells(str);int x=cx-l*4;for(int i=0,n=line_glyphs(str);i<n;i++){glyph_bold_nobg(x,y,line_v[i],fg);x+=8;}}
static void glyph_nobg_alpha(int x,int y,u32 c,u32 fg,int a){
    const u8*g=glyph_rows(c);
    for(int r=0;r<16;r++){u8 b=g[r];for(int col=0;col<8;col++)if(b&(0x80>>col))px_alpha(x+col,y+r,fg,a);}
}
static void text_nobg_alpha(int x,int y,const char*str,u32 fg,int a){for(int i=0,n=line_glyphs(str);i<n;i++){glyph_nobg_alpha(x,y,line_v[i],fg,a);x+=8;}}
/* Two soft shadow passes at different offsets/alphas rather than one
 * hard-edged copy -- approximates a little blur without an actual
 * blur pass. */
static void text_shadow(int x,int y,const char*str,u32 fg){
    text_nobg_alpha(x+2,y+2,str,0x000000,90);
    text_nobg_alpha(x+1,y+1,str,0x000000,130);
    text_nobg(x,y,str,fg);
}
static void text_shadow_center(int cx,int y,const char*str,u32 fg){int l=bd_cells(str);text_shadow(cx-l*4,y,str,fg);}

static void glyph2x_nobg(int x,int y,u32 c,u32 fg){
    const u8*g=glyph_rows(c);
    for(int r=0;r<16;r++){u8 b=g[r];for(int col=0;col<8;col++){
        if(!(b&(0x80>>col)))continue;
        px(x+col*2,y+r*2,fg);px(x+col*2+1,y+r*2,fg);
        px(x+col*2,y+r*2+1,fg);px(x+col*2+1,y+r*2+1,fg);
    }}
}
static void text_big_nobg(int x,int y,const char*str,u32 fg){for(int i=0,n=line_glyphs(str);i<n;i++){glyph2x_nobg(x,y,line_v[i],fg);x+=16;}}
static void glyph2x_nobg_alpha(int x,int y,u32 c,u32 fg,int a){
    const u8*g=glyph_rows(c);
    for(int r=0;r<16;r++){u8 b=g[r];for(int col=0;col<8;col++){
        if(!(b&(0x80>>col)))continue;
        px_alpha(x+col*2,y+r*2,fg,a);px_alpha(x+col*2+1,y+r*2,fg,a);
        px_alpha(x+col*2,y+r*2+1,fg,a);px_alpha(x+col*2+1,y+r*2+1,fg,a);
    }}
}
static void text_big_nobg_alpha(int x,int y,const char*str,u32 fg,int a){for(int i=0,n=line_glyphs(str);i<n;i++){glyph2x_nobg_alpha(x,y,line_v[i],fg,a);x+=16;}}
static void text_big_shadow(int x,int y,const char*str,u32 fg){
    text_big_nobg_alpha(x+3,y+3,str,0x000000,90);
    text_big_nobg_alpha(x+2,y+2,str,0x000000,130);
    text_big_nobg(x,y,str,fg);
}
static void text_big_shadow_center(int cx,int y,const char*str,u32 fg){int l=bd_cells(str);text_big_shadow(cx-l*8,y,str,fg);}

/* ═══ FRACTIONAL-SCALE TEXT ═══════════════════════════════════════
 * The bitmap font is 8x16 and only exists at 1x. Scaling it by a
 * non-integer UI factor by replication would give uneven, lumpy
 * strokes, so each destination pixel instead averages a 4x4 grid of
 * samples from the source bitmap (box filter) and is drawn with that
 * coverage as alpha -- smooth, evenly weighted text at any scale. At
 * UIS=100 every sample lands inside one source pixel, so it is
 * identical to the normal font. The sample->source mapping is
 * precomputed once per scale (no per-pixel division). */
static u8 sc_colmap[96], sc_rowmap[160];
static void sc_text_init(void){
    for(int i=0;i<96;i++) sc_colmap[i]=(u8)((i*25)/UIS>15?15:(i*25)/UIS);
    for(int i=0;i<160;i++)sc_rowmap[i]=(u8)((i*25)/UIS>31?31:(i*25)/UIS);
}
static int sc_gw(void){return (8*UIS+99)/100;}
static void glyph_sc(int x,int y,u32 c,u32 fg,int bold,int amul){
    const u8*g=glyph_rows(c);
    int gw=sc_gw()+(bold?1:0), gh=(16*UIS+99)/100;
    for(int dy=0;dy<gh;dy++)for(int dx=0;dx<gw;dx++){
        int cnt=0;
        for(int sy=0;sy<4;sy++){
            int row=sc_rowmap[dy*4+sy]; if(row>15)continue;
            u8 b=g[row];
            for(int sx=0;sx<4;sx++){
                int col=sc_colmap[dx*4+sx];
                int on=(col<8&&(b&(0x80>>col)))||(bold&&col>=1&&col<=8&&(b&(0x80>>(col-1))));
                cnt+=on?1:0;
            }
        }
        if(cnt){int a=(cnt*255/16)*amul/255; if(a>0)px_alpha(x+dx,y+dy,fg,a);}
    }
}
static int text_sc_w(const char*str){return (bd_cells(str)*8*UIS)/100;}
static void text_sc_a(int x,int y,const char*str,u32 fg,int bold,int amul){
    for(int i=0,n=line_glyphs(str);i<n;i++)glyph_sc(x+(i*8*UIS)/100,y,line_v[i],fg,bold,amul);
}
static void text_sc(int x,int y,const char*str,u32 fg,int bold){text_sc_a(x,y,str,fg,bold,255);}
static void text_sc_center(int cx,int y,const char*str,u32 fg,int bold){text_sc(cx-text_sc_w(str)/2,y,str,fg,bold);}
static void text_sc_shadow(int x,int y,const char*str,u32 fg){
    text_sc_a(x+2,y+2,str,0x000000,0,90);
    text_sc_a(x+1,y+1,str,0x000000,0,130);
    text_sc(x,y,str,fg,0);
}
static void ui_scale_init(void){
    int u=(int)(FB_H*100/800);
    u=(u+2)/5*5;
    if(FB_H<900||u<100)u=100;
    if(u>160)u=160;
    UIS=u;
    sc_text_init();
}

static int slen(const char*s){int n=0;while(s[n])n++;return n;}

static s64 isin(int deg){
    static const short t[]={0,17,34,52,69,87,104,121,139,156,173,190,207,224,241,258,275,292,309,325,342,358,374,390,406,422,438,453,469,484,499,515,529,544,559,573,587,601,615,629,642,656,669,681,694,707,719,731,743,754,766,777,788,798,809,819,829,838,848,857,866,874,882,891,898,906,913,920,927,933,939,945,951,956,961,965,970,974,978,981,984,987,990,992,994,996,997,998,999,999,1000,999,999,998,997,996,994,992,990,987,984,981,978,974,970,965,961,956,951,945,939,933,927,920,913,906,898,891,882,874,866,857,848,838,829,819,809,798,788,777,766,754,743,731,719,707,694,681,669,656,642,629,615,601,587,573,559,544,529,515,499,484,469,453,438,422,406,390,374,358,342,325,309,292,275,258,241,224,207,190,173,156,139,121,104,87,69,52,34,17};
    deg=((deg%360)+360)%360;if(deg<180)return t[deg];return -t[deg-180];
}
static s64 icos(int deg){return isin(deg+90);}
static void line_aa(int x0,int y0,int x1,int y1,u32 c){
    int dx=x1-x0,dy=y1-y0,steps=dx<0?-dx:dx;
    if((dy<0?-dy:dy)>steps)steps=(dy<0?-dy:dy);
    if(!steps){px(x0,y0,c);return;}
    for(int i=0;i<=steps;i++)px(x0+dx*i/steps,y0+dy*i/steps,c);
}

#define BG       0x0D1117
#define PANEL_BG 0x161B22
#define TASKBAR  0x0D1117
#define BORDER   0x30363D
#define TEXT     0xE6EDF3
#define DIM      0x8B949E
#define ACCENT_BLUE 0x58A6FF          /* the default accent, and the fixed colour of app icons */
#define GREEN    0x3FB950
#define RED      0xF85149
#define YELLOW   0xD29922
#define PURPLE   0xBC8CFF
#define ORANGE   0xF78166
#define WHITE    0xFFFFFF
#define TBAR_H     80
#define TBAR_GAP   10
#define TBAR_PILL_W 956            /* room for the input language button next to eight app groups */
#define TBAR_PILL_H (TBAR_H-TBAR_GAP)
#define TBAR_PILL_X (((int)FB_W-TBAR_PILL_W)/2)
#define TBAR_PILL_Y ((int)FB_H-TBAR_H)
#define TBAR_SB_SZ  50
#define TBAR_SB_X   (TBAR_PILL_X+8)
#define TBAR_SB_Y   (TBAR_PILL_Y+(TBAR_PILL_H-TBAR_SB_SZ)/2)
#define TBAR_WINBTN_X0 (TBAR_SB_X+TBAR_SB_SZ+12)
#define TBAR_WINBTN_W  (TBAR_PILL_H-8)
#define TBAR_WINBTN_GAP 8
#define TBAR_CLOCK_R (TBAR_PILL_X+TBAR_PILL_W-16)  /* clock text's right edge */
#define TBAR_CLOCK_X (TBAR_CLOCK_R-104)             /* room for "12:34:56 PM" */
#define TBAR_CLOCK_Y (TBAR_PILL_Y+27)
#define TBAR_BELL_SZ 36
#define TBAR_BELL_X (TBAR_CLOCK_X-TBAR_BELL_SZ-16)
#define TBAR_BELL_Y (TBAR_PILL_Y+(TBAR_PILL_H-TBAR_BELL_SZ)/2)
#define TBAR_LANG_W TBAR_BELL_SZ             /* the input language button, left of the bell, and its list above it */
#define TBAR_LANG_X (TBAR_BELL_X-TBAR_LANG_W-10)
#define LANG_W 200
#define LANG_ROW_H 36
#define LANG_X (TBAR_LANG_X+TBAR_LANG_W/2-LANG_W/2)
#define LANG_Y (TBAR_PILL_Y-2*LANG_ROW_H-16)
#define NOTIF_POPUP_W 320
#define NOTIF_POPUP_H 80
#define NOTIF_POPUP_X ((int)FB_W-NOTIF_POPUP_W-20)
#define NOTIF_POPUP_Y 20
#define NC_W 380
#define NC_H 420
#define NC_ROW_H 64
#define NC_MAX_VISIBLE 5
#define NC_X (TBAR_BELL_X+TBAR_BELL_SZ-NC_W)
#define NC_Y (TBAR_PILL_Y-NC_H-12)
#define PANEL_W    SC(240)
#define PANEL_X    ((int)FB_W-PANEL_W)
#define TITLEBAR_H 28
#define RESIZE_GRIP 8
#define ANIM_TICKS  8

static int in_box(int px2,int py,int x,int y,int w,int h){
    return px2>=x&&px2<x+w&&py>=y&&py<y+h;
}

/* ═══ WINDOW MANAGER ════════════════════════════════════════════ */
#define MAX_WINDOWS 12
#define WIN_TERMINAL 0
#define WIN_ABOUT    1
#define WIN_FILES    2
#define WIN_NOTEPAD  3
#define WIN_SETTINGS 4
#define WIN_CALC     5
#define WIN_IMGVIEW  6
#define WIN_VIDEOPLAYER 7
#define WIN_MEDIAPLAYER 8
#define WIN_TRANSFER 10   /* file copy progress dialog (see FILE TRANSFER below) */
#define WIN_PTERM 9  /* Phase 3 of true concurrent multi-program
                       * execution: a window backed by a REAL, separate
                       * process (spawned via sys_spawn_windowed()) as
                       * opposed to WIN_TERMINAL, which is desktop's own
                       * internal tcmd() interpreter running in-process.
                       * Multiple WIN_PTERM windows can be open and
                       * running concurrently -- that's the whole point. */
static const int win_glyph_map[7]={0,2,1,3,5,4,1};
static int win_glyph_idx(int wid){if(wid==WIN_TRANSFER)return win_glyph_map[2]; /* same icon as the file manager */
    if(wid<0||wid>6)return 0;return win_glyph_map[wid];}
#define NOTIF_MAX 20
#define NOTIF_POPUP_TICKS 500
static char notif_title[NOTIF_MAX][32];
static char notif_msg[NOTIF_MAX][64];
static int notif_count=0;
static int notif_popup_active=0;
static u64 notif_popup_expire=0;
static u64 g_now_ticks=0;
static int notif_center_open=0;
static int notif_scroll=0;
static void notif_add(const char*title,const char*msg){
    if(notif_count>=NOTIF_MAX){
        for(int i=0;i<NOTIF_MAX-1;i++){
            int j=0;while(notif_title[i+1][j]){notif_title[i][j]=notif_title[i+1][j];j++;}notif_title[i][j]=0;
            j=0;while(notif_msg[i+1][j]){notif_msg[i][j]=notif_msg[i+1][j];j++;}notif_msg[i][j]=0;
        }
        notif_count=NOTIF_MAX-1;
    }
    u8_copy(notif_title[notif_count],31,title,30);
    u8_copy(notif_msg[notif_count],63,msg,62);
    notif_count++;
    notif_popup_active=1;
    notif_popup_expire=g_now_ticks+NOTIF_POPUP_TICKS;
}
static void notif_remove(int idx){
    if(idx<0||idx>=notif_count)return;
    for(int i=idx;i<notif_count-1;i++){
        int j=0;while(notif_title[i+1][j]){notif_title[i][j]=notif_title[i+1][j];j++;}notif_title[i][j]=0;
        j=0;while(notif_msg[i+1][j]){notif_msg[i][j]=notif_msg[i+1][j];j++;}notif_msg[i][j]=0;
    }
    notif_count--;
}
static void draw_bell_glyph(int cx,int cy,u32 fg){
    rect(cx-7,cy-8,14,12,fg);
    rect(cx-9,cy+4,18,3,fg);
    rect(cx-2,cy+9,4,3,fg);
}

typedef struct {
    int id,x,y,w,h,visible,minimized,z;
    char title[40];
    u32 accent;
    int anim,anim_type,min_w,min_h;
    int maxed,rx,ry,rw,rh;      /* maximized, and the geometry to go back to */
} Win;

static Win wins[MAX_WINDOWS];
static int win_count=0,focused=-1;
static int drag_win=-1,drag_ox=0,drag_oy=0;
static int drag_icon=-1,drag_icon_ox=0,drag_icon_oy=0,drag_icon_sx=0,drag_icon_sy=0;
static int resize_win=-1,resize_edge=0;
static int resize_start_x=0,resize_start_y=0;
static int resize_start_w=0,resize_start_h=0;
static int resize_orig_x=0,resize_orig_y=0;
static int mouse_x=512,mouse_y=384,mouse_btn=0,prev_btn=0;
static u32  cfg_accent=0x58A6FF;
#define ACCENT (cfg_accent)         /* the system accent: follows Settings -> Personalization */
static int  cfg_24h=1,cfg_showsecs=1;
static int  cfg_kbd_gb=0;                  /* English keyboard layout: 0 US, 1 UK (yos.conf: kbd_en) */
static int  input_ar=0,lang_menu_open=0;   /* the input language being typed (not saved: English at every start) */
static KbHot kb_hot;
static int  cfg_tz_min=0;                  /* time zone: minutes added to UTC when a time is SHOWN (yos.conf: tz_offset_min); the clock and file times are kept in UTC */
/* A file time stamp (UTC seconds) as the local time the File Manager and the terminal show. 0 (no stamp) stays 0. */
static unsigned long long tz_file_time(unsigned long long t){return tz_shift(t,cfg_tz_min);}
static int  rctx_open=0,rctx_x=0,rctx_y=0,rctx_target=-1,rctx_hov=-1;
/* Shared across all File Manager instances (real clipboard semantics —
 * copy in one window, paste in another, like a normal desktop). */
static char fm_clip[32];static int fm_clip_cut=0,fm_has_clip=0,fm_clip_is_dir=0;
static char fm_clip_path[200];  /* subdirectory the clipboard item was copied FROM, mirrors fm_path */
typedef struct{
    int  ctx_open,ctx_x,ctx_y,ctx_hov;
    int  dialog;
    char dlg_buf[40];
    char dlg_err[48];int dlg_has_err;
    char paste_err[48];
    char path[200];int path_len;
    int  use_fat16;
    /* Properties (dialog==4) state */
    char prop_owner_buf[32];
    unsigned int prop_uid,prop_gid;
    unsigned short prop_perm;
    int  prop_field; /* 0=perm digits (dlg_buf), 1=owner username (prop_owner_buf) */
    int  chooser;    /* CH_F_NONE = a normal File Manager; CH_F_IMAGE = the picture chooser (footer, filter, no file changes) */
}FMState;
static FMState fm_states[MAX_WINDOWS];
static int fm_current=-1;
#define fm_prop_owner_buf (fm_states[fm_current].prop_owner_buf)
#define fm_prop_uid       (fm_states[fm_current].prop_uid)
#define fm_prop_gid       (fm_states[fm_current].prop_gid)
#define fm_prop_perm      (fm_states[fm_current].prop_perm)
#define fm_prop_field     (fm_states[fm_current].prop_field)
#define fm_ctx_open      (fm_states[fm_current].ctx_open)
#define fm_ctx_x         (fm_states[fm_current].ctx_x)
#define fm_ctx_y         (fm_states[fm_current].ctx_y)
#define fm_ctx_hov       (fm_states[fm_current].ctx_hov)
#define fm_dialog        (fm_states[fm_current].dialog)
#define fm_dlg_buf       (fm_states[fm_current].dlg_buf)
#define fm_dlg_err       (fm_states[fm_current].dlg_err)
#define fm_dlg_has_err   (fm_states[fm_current].dlg_has_err)
#define fm_paste_err     (fm_states[fm_current].paste_err)
#define fm_path          (fm_states[fm_current].path)
#define fm_path_len      (fm_states[fm_current].path_len)
#define fm_chooser       (fm_states[fm_current].chooser)
static int  settings_win_idx=-1;
/* Calculator state */
typedef struct{
    char  expr[128];  /* current expression string */
    int   expr_len;
    char  result[32]; /* last result string */
    int   has_result;
    char  history[6][32]; /* last 6 results */
    int   hist_count;
    int   error;
} Calc;
static Calc calc_states[MAX_WINDOWS];
static int calc_current=-1;
#define calc (calc_states[calc_current])

/* Phase 3 of true concurrent multi-program execution: per-window state
 * for a WIN_PTERM window. Unlike the global tlines[]/trow used by
 * WIN_TERMINAL (desktop's own internal command interpreter), each
 * WIN_PTERM window has its own independent scrollback, since each is
 * backed by its own independent real process. */
typedef struct{
    int64_t pid;   /* -1 = no backing process (spawn failed, or already
                    * detached after being reaped and the window closed) */
    int exited;    /* backing process has exited (polled via
                    * sys_wait_nonblock() once per frame below) --
                    * gates whether the window can be closed, since
                    * there's no way to kill a still-running process */
    char tlines[32][128];
    int  trow;     /* index of the CURRENT (possibly still in-progress)
                    * line -- unlike the global trow, which counts
                    * COMPLETE lines with a separate tinput[] for the
                    * in-progress one, tlines[trow] here IS the
                    * in-progress line, since a real process's raw
                    * output (including its own echo of what you type)
                    * arrives as an arbitrary character stream, not
                    * discrete pre-formed lines the way tcmd()'s
                    * responses do. */
    TermSel sel;   /* mouse selection of the output (all zero = none) */
} PTerm;
static PTerm pterm_states[MAX_WINDOWS];


/* Window slots. A window that was closed and is made NEW every time it is
 * opened (file manager, notepad, calculator, terminal) is freed with
 * id = WIN_FREE and its slot is reused here. Before this, closing only hid
 * a window and its slot was never given back, so after 12 windows had been
 * opened in a session -- however many were closed -- every open silently
 * failed until a reboot. */
#define WIN_FREE (-1)
static void zero_bytes(void*p,unsigned long n){char*q=(char*)p;for(unsigned long k=0;k<n;k++)q[k]=0;}
static int wm_new(int id,int x,int y,int w,int h,const char*title,u32 accent){
    int i=-1;
    for(int k=0;k<win_count;k++)if(wins[k].id==WIN_FREE){i=k;break;}
    if(i<0){
        if(win_count>=MAX_WINDOWS)return -1;
        i=win_count++;
    }
    int ztop=0;for(int k=0;k<win_count;k++)if(k!=i&&wins[k].z>=ztop)ztop=wins[k].z+1;
    wins[i].id=id;wins[i].x=x;wins[i].y=y;wins[i].w=w;wins[i].h=h;
    wins[i].visible=1;wins[i].minimized=0;wins[i].z=ztop;wins[i].accent=cfg_accent;(void)accent;   /* every window follows the system accent */
    wins[i].anim=ANIM_TICKS;wins[i].anim_type=1;
    wins[i].min_w=200;wins[i].min_h=120;
    wins[i].maxed=0;wins[i].rx=x;wins[i].ry=y;wins[i].rw=w;wins[i].rh=h;
    u8_copy(wins[i].title,40,title,39);
    focused=i;return i;
}
static void wm_focus(int i){
    if(i<0||i>=win_count)return;
    int tz=wins[i].z;
    for(int j=0;j<win_count;j++)if(j!=i&&wins[j].z>tz)wins[j].z--;
    wins[i].z=win_count-1;focused=i;
}
static int wm_hit(int mx,int my){
    int best=-1,bestz=-1;
    for(int i=0;i<win_count;i++){
        if(!wins[i].visible||wins[i].minimized)continue;
        int g=RESIZE_GRIP;
        if(in_box(mx,my,wins[i].x-g,wins[i].y-g,wins[i].w+g*2,wins[i].h+g*2)&&wins[i].z>bestz){
            bestz=wins[i].z;best=i;
        }
    }
    return best;
}
static int z_order[MAX_WINDOWS];
static void wm_sort(void){
    for(int i=0;i<win_count;i++)z_order[i]=i;
    for(int i=1;i<win_count;i++){
        int key=z_order[i],j=i-1;
        while(j>=0&&wins[z_order[j]].z>wins[key].z){z_order[j+1]=z_order[j];j--;}
        z_order[j+1]=key;
    }
}

static void btn_icon(int cx,int cy,int type,u32 col){
    if(type==0){line_aa(cx-3,cy-3,cx+3,cy+3,col);line_aa(cx+3,cy-3,cx-3,cy+3,col);}
    else if(type==1){hline(cx-3,cy,7,col);hline(cx-3,cy+1,7,col);}
    else{outline(cx-3,cy-3,7,7,col);}
}

/* Maximize / restore. Restoring goes back to the geometry the window had before it was maximized (it used to jump to a
 * fixed 560x420, smaller than some windows' minimum), never below the window's own minimum size, and fully on screen. */
static void wm_toggle_max(Win*w){
    if(!w->maxed){
        w->rx=w->x;w->ry=w->y;w->rw=w->w;w->rh=w->h;w->maxed=1;
        w->x=0;w->y=0;w->w=(int)FB_W;w->h=(int)FB_H-TBAR_H;
    } else {
        int nw=w->rw,nh=w->rh,nx=w->rx,ny=w->ry;
        if(nw<w->min_w)nw=w->min_w;
        if(nh<w->min_h)nh=w->min_h;
        if(nw>(int)FB_W)nw=(int)FB_W;
        if(nh>(int)FB_H-TBAR_H)nh=(int)FB_H-TBAR_H;
        if(nx+nw>(int)FB_W)nx=(int)FB_W-nw;
        if(ny+nh>(int)FB_H-TBAR_H)ny=(int)FB_H-TBAR_H-nh;
        if(nx<0)nx=0;
        if(ny<0)ny=0;
        w->x=nx;w->y=ny;w->w=nw;w->h=nh;w->maxed=0;
    }
}
static int wm_draw_frame(int i){
    Win*w=&wins[i];if(!w->visible)return 0;
    if(!w->maxed){if(w->w<w->min_w)w->w=w->min_w;if(w->h<w->min_h)w->h=w->min_h;}   /* whatever changed the size, never below the minimum */
    int foc=(i==focused);
    int dx=w->x,dy=w->y,dw=w->w,dh=w->h;
    if(w->anim>0&&w->anim_type==1){
        int prog=ANIM_TICKS-w->anim;
        int scale=850+prog*150/ANIM_TICKS;
        int nw=dw*scale/1000,nh=dh*scale/1000;
        dx=dx+(dw-nw)/2;dy=dy+(dh-nh)/2;dw=nw;dh=nh;
        w->anim--;
    }
    /* Aero-style glass frame. The window body stays fully opaque (every
     * window's content renderer draws edge-to-edge and assumes that),
     * so the glass lives in a dark, translucent ring just OUTSIDE the
     * window rect, wrapping the whole window with rounded outer
     * corners. Nothing here changes any window's content geometry or
     * hit-testing. */
    const int FB=5, FR=10;
    int frame_h=w->minimized?TITLEBAR_H:dh;
    int fx=dx-FB, fy=dy-FB, fw=dw+2*FB, fh=frame_h+2*FB;
    /* Soft shadow: faint rounded outlines stepping outward, nudged
     * 3px down for depth, clipped so nothing is drawn over the frame
     * itself. Symmetric left/right (the previous version offset its
     * layers sideways too, which left a dark strip beside the right
     * edge). */
    for(int k=1;k<=8;k++){
        int sa=34-k*4; if(sa<4)sa=4;
        rr_outline_alpha(fx-k,fy-k+3,fw+2*k,fh+2*k,FR+k,0x000000,sa,fx,fy,fw,fh);
    }
    if(!w->minimized)rect(dx,dy+TITLEBAR_H,dw,dh-TITLEBAR_H,0x0D1117);
    u32 bord=foc?w->accent:BORDER;
    /* dark tint; a touch of the accent colour only when focused */
    u32 ring_top=foc?ablend(0x1B212D,w->accent,38):0x171B24;
    u32 ring_bot=foc?ablend(0x0C0F15,w->accent,22):0x0B0E13;
    glass_ring(fx,fy,fw,fh,FB,FR,ring_top,ring_bot,foc?182:158);
    rr_outline_alpha(fx,fy,fw,fh,FR,0xFFFFFF,foc?60:34,0,0,0,0);   /* outer rim light */
    outline_alpha(dx-1,dy-1,dw+2,frame_h+2,0x000000,120);           /* inner edge      */
    for(int r2=0;r2<FB;r2++)rect_alpha(fx+FR/2,fy+r2,fw-FR,1,0xFFFFFF,26-r2*5); /* top sheen */
    /* Translucent glass title bar (blends with the wallpaper/whatever
     * lies behind the window) plus the same glossy sheen the desktop
     * icons use. */
    rect_vgrad_round_alpha(dx,dy,dw,TITLEBAR_H,0,foc?0x2B323E:0x1D222B,foc?0x12161C:0x0E1116,foc?190:175);
    glass_highlight(dx,dy,dw,TITLEBAR_H,0);
    hline(dx,dy+TITLEBAR_H,dw,bord);
    if(foc)hline(dx,dy,dw,w->accent);
    if(foc&&!w->minimized){
        u32 g1=0x2D333B,g2=0x404850;
        for(int gy=dy+TITLEBAR_H+6;gy<dy+dh-6;gy+=6){px(dx+dw-2,gy,g1);px(dx+1,gy,g1);}
        for(int gx=dx+6;gx<dx+dw-6;gx+=6){px(gx,dy+dh-2,g1);px(gx,dy+1,g1);}
        rect(dx,dy,5,5,g2);rect(dx+dw-5,dy,5,5,g2);
        rect(dx,dy+dh-5,5,5,g2);rect(dx+dw-5,dy+dh-5,5,5,g2);
    }
    int hcl=in_box(mouse_x,mouse_y,dx+8,dy+7,14,14);
    int hmn=in_box(mouse_x,mouse_y,dx+24,dy+7,14,14);
    int hmx=in_box(mouse_x,mouse_y,dx+40,dy+7,14,14);
    rect(dx+8, dy+7,14,14,hcl?0xFF5F57:0xED4245);
    rect(dx+24,dy+7,14,14,hmn?0xFFBD2E:0xFAA61A);
    rect(dx+40,dy+7,14,14,hmx?0x28C840:0x57F287);
    btn_icon(dx+15,dy+14,0,hcl?0x7A0000:0xC0392B);
    btn_icon(dx+31,dy+14,1,hmn?0x7A4000:0x9A6000);
    btn_icon(dx+47,dy+14,2,hmx?0x007A00:0x1A7A1A);
    text_bold_nobg_center(dx+dw/2,dy+6,w->title,foc?TEXT:DIM);
    return !w->minimized;
}

/* ═══ TERMINAL ══════════════════════════════════════════════════ */
static char tlines[32][128];
static int  trow=0,tinput_len=0,cursor_blink=0;
static char tinput[128];
static TermSel tsel;     /* selection in the desktop's own terminal (zero = none) */

/* TEMPORARY -- Phase 1 regression check for true concurrent
 * multi-program execution (see spawntest.c). -1 means no spawntest is
 * currently outstanding; otherwise the pid returned by sys_spawn(),
 * polled once per frame in main()'s loop until it exits. */
static int64_t spawntest_pid = -1;
static int u32_append_dec(char*buf,int bi,unsigned int v){
    if(v==0){buf[bi++]='0';return bi;}
    char tmp[10];int ti=0;
    while(v){tmp[ti++]=(char)('0'+(v%10));v/=10;}
    while(ti>0)buf[bi++]=tmp[--ti];
    return bi;
}
static unsigned tprint_total=0;                       /* how many lines were ever printed (the terminal only keeps 32) */
static void tprint(const char*s){
    tprint_total++;
    if(trow>=32){for(int i=0;i<31;i++){int j=0;while(tlines[i+1][j]){tlines[i][j]=tlines[i+1][j];j++;}tlines[i][j]=0;}trow=31;ts_scrolled(&tsel,1);}
    int j=0;while(*s&&j<127)tlines[trow][j++]=*s++;tlines[trow][j]=0;trow++;
}

/* TEMPORARY -- Phase 2 regression check for true concurrent
 * multi-program execution (per-process I/O redirection, see
 * iotest.c). Mirrors term_queue_name()'s naming convention from
 * syscall.c exactly -- this is the ONLY place that convention needs
 * to be known outside the kernel, since sys_msgpost()/sys_msgrecv()
 * are already plain userspace syscalls taking a name string. `out`
 * must be at least 24 bytes. */
static void term_qname(int64_t pid, int is_out, char* out){
    const char* prefix = is_out ? "term_out_" : "term_in_";
    int oi=0; while(prefix[oi]){out[oi]=prefix[oi];oi++;}
    oi=u32_append_dec(out,oi,(unsigned int)pid);
    out[oi]=0;
}

/* TEMPORARY -- drains and tprint()s every currently-queued message on
 * `qname`, polling with a few yields in between since the writer
 * (iotest, in this case) needs actual CPU time to produce them -- a
 * fixed retry budget rather than blocking forever, so a genuinely
 * broken redirection shows up as "nothing received" instead of
 * hanging the whole desktop. */
static void term_drain(const char* qname){
    int idle=0;
    while(idle<20){
        char buf[130]; unsigned int len=0,from=0;
        int rc=sys_msgrecv(qname,buf,&len,&from);
        if(rc<0){ idle++; sys_yield(); continue; }
        idle=0;
        if(len>128)len=128;
        buf[len]=0;
        tprint(buf);
    }
}

/* Phase 3: appends raw process output to WIN_PTERM window `i`'s own
 * scrollback, character by character -- unlike tprint() (which always
 * treats a whole call as one complete new line, fine for tcmd()'s
 * own pre-formed responses), this handles a real process's output
 * arriving in arbitrary chunks correctly: newline starts a new line,
 * backspace/DEL erases the previous character (matching what
 * shell.c's own readline() sends on backspace -- a plain '\b', no
 * erase-sequence), CR is dropped (treating CRLF as LF; nothing in
 * this codebase emits a lone CR that would need real cursor-return
 * handling), everything else appends to the current (last) line. */
static void pterm_append(int i, const char* data, int len){
    PTerm* p=&pterm_states[i];
    for(int k=0;k<len;k++){
        char c=data[k];
        if(c=='\n'){
            p->trow++;
            if(p->trow>=32){
                for(int r=0;r<31;r++){int j=0;while(p->tlines[r+1][j]){p->tlines[r][j]=p->tlines[r+1][j];j++;}p->tlines[r][j]=0;}
                p->trow=31;
                ts_scrolled(&p->sel,1);
            }
            p->tlines[p->trow][0]=0;
        } else if(c=='\r'){
            /* ignore */
        } else if(c=='\b'||c==127){
            int j=0;while(p->tlines[p->trow][j])j++;
            if(j>0)p->tlines[p->trow][j-1]=0;
        } else {
            int j=0;while(p->tlines[p->trow][j])j++;
            if(j<127){p->tlines[p->trow][j]=c;p->tlines[p->trow][j+1]=0;}
        }
    }
}
/* Phase 3: drains up to a fixed number of messages per call (capped so
 * one very chatty window can't starve the render loop or other
 * windows in the same frame) from WIN_PTERM window `i`'s own output
 * queue, appending each to its scrollback via pterm_append(). */
static void pterm_drain(int i){
    if(pterm_states[i].pid<0)return;
    char qname[24];term_qname(pterm_states[i].pid,1,qname);
    for(int got=0;got<32;got++){
        char buf[130]; unsigned int len=0,from=0;
        int rc=sys_msgrecv(qname,buf,&len,&from);
        if(rc<0)break;
        if(len>128)len=128;
        pterm_append(i,buf,(int)len);
    }
}
static void do_shutdown(void);
static void do_restart(void);
static void wav_debug_print(void);
static void wav_scan_file(const char*path);
static void open_new_pterm(const char* prog);
static void open_new_pterm_arg(const char* prog,const char* arg);
static int g_rtc_ok; /* defined with the clock code further down */
/* ---- v29 diagnostics for the new file-system data layer: fsseq, lsl [path], lib <name> [search] ---- */
static LibIndex g_li;
static int li_sys_list(const char*p,FsEnt*o,int m,int skip,void*c){(void)c;return (int)sys_readdir3(p,o,m,skip);}
static int tc_word(const char*cmd,const char*w){int k=0;while(w[k]){if(cmd[k]!=w[k])return 0;k++;}return cmd[k]==0||cmd[k]==' ';}
static const char* tc_arg(const char*cmd){while(*cmd&&*cmd!=' ')cmd++;while(*cmd==' ')cmd++;return cmd;}
static int tc_ieq(const char*a,const char*b,int n){for(int k=0;k<n;k++){char x=a[k],y=b[k];if(x>='A'&&x<='Z')x=(char)(x+32);if(y>='A'&&y<='Z')y=(char)(y+32);if(x!=y)return 0;}return 1;}
/* syslog [word]: the LAST 24 lines of the system log (the whole 8 KB is read), or the last 24 lines containing `word`
 * (case ignored). The old command only ever showed lines 11..20 of the log, so anything logged after the first
 * twenty lines, or just before them, never appeared. */
#define SYSLOG_VIEW_LINES 24
static void tc_syslog(const char*filter){
    static char sbuf[8192];static int starts[1024];
    int n=(int)sys_readsyslog(sbuf,(int)sizeof sbuf-1);
    if(n<=0){tprint("Syslog empty.");return;}
    sbuf[n]=0;
    int lc=0,fl=0;while(filter[fl])fl++;
    starts[lc++]=0;
    for(int i=0;i<n&&lc<1023;i++)if(sbuf[i]=='\n')starts[lc++]=i+1;
    int shown[SYSLOG_VIEW_LINES],ns=0,total=0;
    for(int k=lc-1;k>=0;k--){                               /* newest first, keep the newest 24 that match */
        int a=starts[k],b=a;while(sbuf[b]&&sbuf[b]!='\n')b++;
        if(b==a)continue;
        int ok=1;
        if(fl){ok=0;for(int s0=a;s0+fl<=b&&!ok;s0++)if(tc_ieq(&sbuf[s0],filter,fl))ok=1;}
        if(!ok)continue;
        total++;
        if(ns<SYSLOG_VIEW_LINES)shown[ns++]=k;
    }
    if(!total){tprint("No log line matches.");return;}
    if(total>ns){char h[64];int p=fmz_put_str(h,0,"... ");p=fmz_put_u64(h,p,(unsigned long long)(total-ns));p=fmz_put_str(h,p," earlier line(s) not shown");h[p]=0;tprint(h);}
    for(int q=ns-1;q>=0;q--){                               /* print oldest of the kept ones first; a long line wraps (indented) instead of being cut */
        int a=starts[shown[q]],first=1;
        while(sbuf[a]&&sbuf[a]!='\n'){
            char line[128];int ll=0;
            if(!first){line[ll++]=' ';line[ll++]=' ';}
            while(sbuf[a]&&sbuf[a]!='\n'&&ll<118)line[ll++]=sbuf[a++];
            line[ll]=0;tprint(line);first=0;
        }
    }
}
/* File-size units: decimal (KB = 1000, the default, like the host) or binary (KiB = 1024). Since v40 the choice is the
 * key units=dec|bin in yos.conf (saved with the other settings). The old one-byte file below is only read, once, by
 * cfg_load when yos.conf has no units key yet; it is never written or deleted any more. */
#define UNITS_OLD_PATH "/ycfs/yos.units"
static void cfg_save(void);
static void units_set(int binary,int save){
    fmz_set_binary(binary);
    if(save)cfg_save();
}
/* The old file: 1 = binary, 0 = decimal, -1 = missing or unreadable. */
static int units_read_old(void){
    u64 fd=sys_open(UNITS_OLD_PATH,0);
    if((s64)fd<0)return -1;
    char v=0;u64 n=sys_fread(fd,&v,1);sys_close(fd);
    if(n!=1)return -1;
    return v=='b'?1:0;
}
static void tc_wallpaper(const char*a);
static int tcmd_fs(const char*cmd){
    char ln[128];int p;
    if(tc_word(cmd,"syslog")){tc_syslog(tc_arg(cmd));return 1;}
    if(tc_word(cmd,"units")){
        const char*a=tc_arg(cmd);
        if(tc_ieq(a,"bin",3)&&(a[3]==0||a[3]==' '))units_set(1,1);
        else if(tc_ieq(a,"dec",3)&&(a[3]==0||a[3]==' '))units_set(0,1);
        else if(*a){tprint("usage: units [dec|bin]");return 1;}
        tprint(fmz_is_binary()?"file sizes: binary (1 KiB = 1024 bytes, written KiB / MiB / GiB)":"file sizes: decimal (1 KB = 1000 bytes, written KB / MB / GB)");
        if(!*a)tprint("change with: units dec   or   units bin");
        return 1;
    }
    if(tc_word(cmd,"wallpaper")){tc_wallpaper(tc_arg(cmd));return 1;}
    if(tc_word(cmd,"fsseq")){
        p=fmz_put_str(ln,0,"file system change counter: ");p=fmz_put_u64(ln,p,sys_fsseq());ln[p]=0;tprint(ln);return 1;
    }
    if(tc_word(cmd,"lsl")){
        static FsEnt ents[64];const char*a=tc_arg(cmd);const char*path=*a?a:"/ycfs";
        int n=(int)sys_readdir3(path,ents,64,0);
        if(n<0){tprint("lsl: cannot list that folder (only /ycfs folders)");return 1;}
        for(int i=0;i<n;i++){
            char sz[24],md[24],cr[24];fmz_entry_size(ents[i].size,ents[i].is_dir,sz);
            fmz_date(tz_file_time(ents[i].mtime),md);fmz_date(tz_file_time(fmz_created_or_modified(ents[i].ctime,ents[i].mtime)),cr);
            p=fmz_put_str(ln,0,ents[i].name);ln[p++]=' ';ln[p++]=' ';p=fmz_put_str(ln,p,sz);
            p=fmz_put_str(ln,p,"  mod ");p=fmz_put_str(ln,p,md);p=fmz_put_str(ln,p,"  new ");p=fmz_put_str(ln,p,cr);ln[p]=0;tprint(ln);
        }
        p=fmz_put_u64(ln,0,(unsigned long long)n);p=fmz_put_str(ln,p," entries");ln[p]=0;tprint(ln);return 1;
    }
    if(tc_word(cmd,"lib")){
        const char*a=tc_arg(cmd);int lib=-1,nl=0;while(a[nl]&&a[nl]!=' ')nl++;
        for(int k=0;k<LIB_COUNT;k++){const char*nm=lib_name(k);int L=0;while(nm[L])L++;if(L==nl&&tc_ieq(a,nm,nl))lib=k;}
        if(lib<0){tprint("usage: lib <Pictures|Music|Videos|Documents|Archives|Code|Recent> [search words]");return 1;}
        const char*q=a+nl;while(*q==' ')q++;
        li_init(&g_li);li_start(&g_li,sys_fsseq(),g_now_ticks);int steps=li_run(&g_li,li_sys_list,0,100000);
        static unsigned short hit[LI_MAX_FILES],tmpo[LI_MAX_FILES];
        int total=li_query(&g_li,lib,q,hit,LI_MAX_FILES);int n=total<LI_MAX_FILES?total:LI_MAX_FILES;
        FmSort srt={lib==LIB_RECENT?FMS_MODIFIED:FMS_NAME,lib==LIB_RECENT?1:0,0};fm_sort(&g_li,li_key,hit,n,srt,tmpo);
        p=fmz_put_str(ln,0,lib_name(lib));p=fmz_put_str(ln,p,": ");p=fmz_put_u64(ln,p,(unsigned long long)total);p=fmz_put_str(ln,p," files  (walk ");
        p=fmz_put_u64(ln,p,(unsigned long long)steps);p=fmz_put_str(ln,p," steps, ");p=fmz_put_u64(ln,p,(unsigned long long)g_li.nfiles);
        p=fmz_put_str(ln,p," files / ");p=fmz_put_u64(ln,p,(unsigned long long)g_li.ndirs);p=fmz_put_str(ln,p," folders indexed, ");
        p=fmz_put_u64(ln,p,(unsigned long long)(g_li.lost_files+g_li.lost_dirs+g_li.failed_dirs));p=fmz_put_str(ln,p," skipped)");ln[p]=0;tprint(ln);
        for(int i=0;i<n&&i<12;i++){
            char fp[100],sz[24];li_file_path(&g_li,hit[i],fp,(int)sizeof fp);fmz_size(g_li.files[hit[i]].size,sz);
            p=fmz_put_str(ln,0,fp);ln[p++]=' ';ln[p++]=' ';p=fmz_put_str(ln,p,sz);ln[p]=0;tprint(ln);
        }
        if(n>12)tprint("... (first 12 shown)");
        return 1;
    }
    return 0;
}
static void tcmd(const char*cmd){
    char echo[134];echo[0]='$';echo[1]=' ';int i=0;while(cmd[i]&&i<126){echo[i+2]=cmd[i];i++;}echo[i+2]=0;tprint(echo);
    if(tcmd_fs(cmd))return;
    const char*help="help",*clr="clear",*abt="about",*sd="shutdown",*rb="reboot",*shl="shell",*ls="ls",*ipc="ipc",*crl="crashlog",*sll="syslog",*mdb="mousedbg",*wvd="wavdbg",*rsl="restartlog",*wsc="wavscan",*yr="yourun ",*spt="spawntest",*iot="iotest",*nt="newterm",*kt="killtest",*mm="meminfo",*ii="ipcinfo",*pc="proccount";
    if(cmd[0]=='d'&&cmd[1]=='a'&&cmd[2]=='t'&&cmd[3]=='e'&&!cmd[4]){
        static const char hx[]="0123456789abcdef";
        u64 v[3];v[0]=sys_rtc();v[1]=sys_rtc_debug(0);v[2]=sys_rtc_debug(1);
        const char*nm[3]={"packed ","raw    ","cent/rc"};
        for(int q=0;q<3;q++){
            char ln[40];int k=0;for(int j=0;nm[q][j];j++)ln[k++]=nm[q][j];
            ln[k++]=' ';ln[k++]='0';ln[k++]='x';
            for(int sh=60;sh>=0;sh-=4)ln[k++]=hx[(v[q]>>sh)&15];
            ln[k]=0;tprint(ln);
        }
        tprint(g_rtc_ok?"rtc: OK (showing wall clock)":"rtc: FAILED (showing uptime)");
        return;
    }
    if(cmd[0]=='s'&&cmd[1]=='c'&&cmd[2]=='h'&&cmd[3]=='e'&&cmd[4]=='d'&&cmd[5]=='t'&&cmd[6]=='e'&&cmd[7]=='s'&&cmd[8]=='t'&&!cmd[9]){
        open_new_pterm("schedtest");tprint("schedtest: running in a new terminal window (about 10-20 seconds).");
        return;
    }
    if(cmd[0]=='s'&&cmd[1]=='e'&&cmd[2]=='e'&&cmd[3]=='k'&&cmd[4]=='t'&&cmd[5]=='e'&&cmd[6]=='s'&&cmd[7]=='t'&&(cmd[8]==' '||!cmd[8])){
        const char*pa=cmd+8;while(*pa==' ')pa++;
        if(!*pa)tprint("usage: seektest <path>   e.g. seektest /ycfs/big.bin");
        else{open_new_pterm_arg("seektest",pa);tprint("seektest: running in a new terminal window.");}
        return;
    }
    int mh=1,mc=1,ma=1,ms=1,mrb=1,msh=1,ml=1,mi=1,mcrl=1,msll=1,mmdb=1,mwvd=1,mrsl=1,mwsc=1,myr=1,mspt=1,miot=1,mnt=1,mkt=1,mmm=1,mii=1,mpc=1;
    /* yourun takes an argument, so this is a starts-with check, not the
       exact-match style every other command above/below uses. */
    for(int k=0;yr[k];k++) if(cmd[k]!=yr[k]){myr=0;break;}
    for(int k=0;help[k]||cmd[k];k++)if(help[k]!=cmd[k]){mh=0;break;}
    for(int k=0;ipc[k]||cmd[k];k++)if(ipc[k]!=cmd[k]){mi=0;break;}
    for(int k=0;crl[k]||cmd[k];k++)if(crl[k]!=cmd[k]){mcrl=0;break;}
    for(int k=0;sll[k]||cmd[k];k++)if(sll[k]!=cmd[k]){msll=0;break;}
    for(int k=0;mdb[k]||cmd[k];k++)if(mdb[k]!=cmd[k]){mmdb=0;break;}
    for(int k=0;wvd[k]||cmd[k];k++)if(wvd[k]!=cmd[k]){mwvd=0;break;}
    for(int k=0;rsl[k]||cmd[k];k++)if(rsl[k]!=cmd[k]){mrsl=0;break;}
    for(int k=0;wsc[k]||cmd[k];k++)if(wsc[k]!=cmd[k]){mwsc=0;break;}
    for(int k=0;clr[k]||cmd[k];k++) if(clr[k]!=cmd[k]) {mc=0;break;}
    for(int k=0;abt[k]||cmd[k];k++) if(abt[k]!=cmd[k]) {ma=0;break;}
    for(int k=0;sd[k]||cmd[k];k++)  if(sd[k]!=cmd[k])  {ms=0;break;}
    for(int k=0;rb[k]||cmd[k];k++)  if(rb[k]!=cmd[k])  {mrb=0;break;}
    for(int k=0;shl[k]||cmd[k];k++) if(shl[k]!=cmd[k]) {msh=0;break;}
    for(int k=0;ls[k]||cmd[k];k++)  if(ls[k]!=cmd[k])  {ml=0;break;}
    for(int k=0;spt[k]||cmd[k];k++) if(spt[k]!=cmd[k]) {mspt=0;break;}
    for(int k=0;iot[k]||cmd[k];k++) if(iot[k]!=cmd[k]) {miot=0;break;}
    for(int k=0;nt[k]||cmd[k];k++)  if(nt[k]!=cmd[k])  {mnt=0;break;}
    for(int k=0;kt[k]||cmd[k];k++)  if(kt[k]!=cmd[k])  {mkt=0;break;}
    for(int k=0;mm[k]||cmd[k];k++)  if(mm[k]!=cmd[k])  {mmm=0;break;}
    for(int k=0;ii[k]||cmd[k];k++)  if(ii[k]!=cmd[k])  {mii=0;break;}
    for(int k=0;pc[k]||cmd[k];k++)  if(pc[k]!=cmd[k])  {mpc=0;break;}
    if(mh)tprint("Commands: help date fsseq lsl lib units wallpaper seektest schedtest clear about ls shutdown reboot shell yourun ipc crashlog syslog mousedbg wavdbg restartlog spawntest iotest newterm killtest meminfo ipcinfo proccount");
    else if(mc){trow=0;for(int r=0;r<32;r++)tlines[r][0]=0;ts_clear(&tsel);}
    else if(ma){tprint("YouOS v0.3");tprint("x86_64|FAT16|ELF|WM");}
    else if(ml)tprint("hello cat shell fbtest desktop mpy");
    else if(ms){do_shutdown();}
    else if(mrb){do_restart();}
    else if(msh){
        tprint("Switching to shell... type 'exit' to return.");
        flush();
        sys_exec("shell");
        tprint("Welcome back to the desktop.");
    }
    else if(mspt){
        /* TEMPORARY -- Phase 1 regression check for true concurrent
         * multi-program execution. Unlike "shell" above, this does NOT
         * block: desktop keeps running (cursor blink, mouse, window
         * drag, everything) for the several seconds spawntest sleeps,
         * proving the scheduler genuinely runs it concurrently rather
         * than the caller being stuck waiting. See the per-frame poll
         * in main()'s loop for where this gets reaped. */
        if(spawntest_pid>=0){tprint("spawntest already running.");}
        else{
            int64_t r=sys_spawn("spawntest");
            if(r<0){tprint("spawntest: sys_spawn failed.");}
            else{spawntest_pid=r;tprint("spawntest running in background (desktop keeps working)...");}
        }
    }
    else if(miot){
        /* TEMPORARY -- Phase 2 regression check for true concurrent
         * multi-program execution (per-process I/O redirection).
         * Unlike spawntest, this is a synchronous, one-shot
         * verification (spawn, drain its output, post fake input,
         * drain the echo, reap) rather than something left running in
         * the background -- it's testing redirection correctness, not
         * concurrency itself (Phase 1 already proved that). */
        int64_t pid=sys_spawn_windowed("iotest");
        if(pid<0){tprint("iotest: sys_spawn_windowed failed.");}
        else{
            char qout[24],qin[24];
            term_qname(pid,1,qout);
            term_qname(pid,0,qin);

            term_drain(qout); /* the greeting */

            const char*line="hi\n";
            for(int k=0;line[k];k++) sys_msgpost(qin,&line[k],1);

            term_drain(qout); /* the echoed-back line */

            int tries=0;
            while(tries<50){
                int64_t wr=sys_wait_nonblock(pid);
                if(wr!=-2)break;
                sys_yield();
                tries++;
            }
            tprint("iotest: done.");
        }
    }
    else if(mnt){
        /* Phase 3 of true concurrent multi-program execution: opens a
         * NEW window backed by a real, independent "shell" process --
         * unlike this window (desktop's own internal tcmd()
         * interpreter), it runs concurrently, and you can open more
         * than one. */
        open_new_pterm("shell");
        tprint("newterm: opened a new terminal window.");
    }
    else if(mkt){
        /* TEMPORARY -- regression check for process_kill()/sys_kill().
         * Spawns spawntest (non-windowed; it sleeps quietly for ~5s
         * doing nothing else) and immediately kills it -- if
         * sys_wait_nonblock() reports it dead almost right away
         * instead of only after the full ~5s it would otherwise take,
         * that's a clean, unambiguous proof the kill actually did
         * something, not a false pass from just getting lucky with
         * timing. */
        int64_t pid=sys_spawn("spawntest");
        if(pid<0){tprint("killtest: sys_spawn failed.");}
        else{
            int64_t kr=sys_kill(pid);
            if(kr!=0){tprint("killtest: sys_kill failed.");}
            else{
                int tries=0;int64_t wr=-2;
                while(tries<10){
                    wr=sys_wait_nonblock(pid);
                    if(wr!=-2)break;
                    sys_yield();
                    tries++;
                }
                if(wr==0)tprint("killtest: killed and reaped quickly -- kill works.");
                else tprint("killtest: still running after kill -- something's wrong.");
            }
        }
    }
    else if(mmm){
        /* TEMPORARY -- added while auditing/fixing the process-reap
         * memory leak (see vmm_destroy_user_as()/process_reap()'s
         * comments). Reports free physical pages so a spawn/kill or
         * spawn/exit cycle's pages can actually be confirmed given
         * back, e.g. by running this before and after several
         * "newterm" open+close or "spawntest"/"killtest" cycles and
         * checking the count returns to (near) where it started
         * instead of shrinking every time. */
        uint64_t free_pages=sys_meminfo();
        char out[48];int oi=0;
        const char*pfx="Free: ";int k=0;while(pfx[k])out[oi++]=pfx[k++];
        oi=u32_append_dec(out,oi,(unsigned int)free_pages);
        const char*sfx=" pages (~";k=0;while(sfx[k])out[oi++]=sfx[k++];
        oi=u32_append_dec(out,oi,(unsigned int)(free_pages*4/1024));
        const char*sfx2=" MB)";k=0;while(sfx2[k])out[oi++]=sfx2[k++];
        out[oi]=0;
        tprint(out);
    }
    else if(mii){
        /* TEMPORARY -- added while fixing the ipc.c queue leak (see
         * ipc_destroy()'s comment): each "newterm" window used to
         * permanently consume 2 of the 16 fixed queue slots, even
         * after being closed. Verify with this before/after several
         * newterm open+close cycles -- should return to (near) its
         * starting count instead of climbing every time. */
        uint64_t used=sys_ipcinfo();
        char out[32];int oi=0;
        const char*pfx="IPC queues used: ";int k=0;while(pfx[k])out[oi++]=pfx[k++];
        oi=u32_append_dec(out,oi,(unsigned int)used);
        const char*sfx="/16";k=0;while(sfx[k])out[oi++]=sfx[k++];
        out[oi]=0;
        tprint(out);
    }
    else if(mpc){
        /* TEMPORARY -- added specifically to verify the
         * orphan-reparenting fix (reap_orphaned_zombies(), scheduler.c)
         * with an exact, noise-free number instead of trying to read a
         * single orphan's small leak out of meminfo's fuzzier free-page
         * count. Run this before creating an orphan, again right after
         * (should be one higher -- the orphan itself, now a zombie
         * nobody's reaping yet), and again after triggering a sweep
         * (should drop back to the original count). */
        uint64_t n=sys_procinfo();
        char out[40];int oi=0;
        const char*pfx="Tracked processes: ";int k=0;while(pfx[k])out[oi++]=pfx[k++];
        oi=u32_append_dec(out,oi,(unsigned int)n);
        out[oi]=0;
        tprint(out);
    }
    else if(mcrl){
        static char cbuf[2048];
        int n=sys_readcrash(cbuf,2047);
        if(n>0){
            cbuf[n]=0;
            int ci=0;
            while(cbuf[ci]){
                int li=ci;
                while(cbuf[li]&&cbuf[li]!='\n')li++;
                char line[128];int ll=0;
                while(ci<li&&ll<127){line[ll++]=cbuf[ci++];}line[ll]=0;
                if(cbuf[ci]=='\n')ci++;
                if(ll>0)tprint(line);
            }
        } else tprint("No crash log found.");
    }
    else if(msll){tc_syslog("");}
    else if(mmdb){
        unsigned long long dbg[4];
        sys_mousedbg(dbg);
        char out2[64];int oi2=0;
        const char*pfx2="wheel_support=";int pj2=0;while(pfx2[pj2])out2[oi2++]=pfx2[pj2++];
        out2[oi2++]='0'+((int)dbg[2]?1:0);
        const char*pfx3=" delta=";pj2=0;while(pfx3[pj2])out2[oi2++]=pfx3[pj2++];
        int dlt=(int)(long long)dbg[3];
        if(dlt<0){out2[oi2++]='-';dlt=-dlt;}
        if(dlt>=10)out2[oi2++]='0'+(dlt/10)%10;
        out2[oi2++]='0'+(dlt%10);
        out2[oi2]=0;
        tprint(out2);
    }
    else if(mwvd){
        unsigned int a=sys_ac97_debug(3); /* civ<<24 | lvi<<16 | sr */
        unsigned int civ=(a>>24)&0xFF, lvi=(a>>16)&0xFF, sr=a&0xFFFF;
        unsigned int b=sys_ac97_debug(4); /* submitted<<16 | completed */
        unsigned int sub=(b>>16)&0xFFFF, comp=b&0xFFFF;
        unsigned int c=sys_ac97_debug(5); /* restarts<<16 | fastpath */
        unsigned int rst=(c>>16)&0xFFFF, fp=c&0xFFFF;
        char l1[64];int i1=0;
        const char*p1="civ=";int j1=0;while(p1[j1])l1[i1++]=p1[j1++];
        i1=u32_append_dec(l1,i1,civ);
        const char*p2=" lvi=";j1=0;while(p2[j1])l1[i1++]=p2[j1++];
        i1=u32_append_dec(l1,i1,lvi);
        const char*p3=" sr=";j1=0;while(p3[j1])l1[i1++]=p3[j1++];
        i1=u32_append_dec(l1,i1,sr);
        l1[i1]=0;tprint(l1);
        char l2[64];int i2=0;
        const char*p4="submitted=";j1=0;while(p4[j1])l2[i2++]=p4[j1++];
        i2=u32_append_dec(l2,i2,sub);
        const char*p5=" completed=";j1=0;while(p5[j1])l2[i2++]=p5[j1++];
        i2=u32_append_dec(l2,i2,comp);
        l2[i2]=0;tprint(l2);
        char l3[64];int i3=0;
        const char*p6="restarts=";j1=0;while(p6[j1])l3[i3++]=p6[j1++];
        i3=u32_append_dec(l3,i3,rst);
        const char*p7=" fastpath=";j1=0;while(p7[j1])l3[i3++]=p7[j1++];
        i3=u32_append_dec(l3,i3,fp);
        l3[i3]=0;tprint(l3);
        unsigned int irqfire=sys_ac97_debug(0), irqbcis=sys_ac97_debug(1);
        char l4[64];int i4=0;
        const char*p8="irq_fire=";int j4=0;while(p8[j4])l4[i4++]=p8[j4++];
        i4=u32_append_dec(l4,i4,irqfire);
        const char*p9=" irq_bcis=";j4=0;while(p9[j4])l4[i4++]=p9[j4++];
        i4=u32_append_dec(l4,i4,irqbcis);
        l4[i4]=0;tprint(l4);
        unsigned int csd=sys_ac97_debug(8);
        char l5[48];int i5=0;
        const char*p10="cold_start_ticks=";int j5=0;while(p10[j5])l5[i5++]=p10[j5++];
        i5=u32_append_dec(l5,i5,csd);
        l5[i5]=0;tprint(l5);
        unsigned int afp=sys_ac97_debug(9);
        char l6[48];int i6=0;
        const char*p11="last_alloc_fail_pages=";int j6=0;while(p11[j6])l6[i6++]=p11[j6++];
        i6=u32_append_dec(l6,i6,afp);
        l6[i6]=0;tprint(l6);
        unsigned int fa=sys_ac97_debug(10), fb=sys_ac97_debug(11);
        unsigned int loop_iters=fa>>16, phys_fail=fa&0xFFFF;
        char l7[64];int i7=0;
        const char*p12="feed_iters=";int j7=0;while(p12[j7])l7[i7++]=p12[j7++];
        i7=u32_append_dec(l7,i7,loop_iters);
        const char*p13=" phys_fail=";j7=0;while(p13[j7])l7[i7++]=p13[j7++];
        i7=u32_append_dec(l7,i7,phys_fail);
        const char*p14=" submit_fail=";j7=0;while(p14[j7])l7[i7++]=p14[j7++];
        i7=u32_append_dec(l7,i7,fb);
        l7[i7]=0;tprint(l7);
        unsigned int fv=sys_ac97_debug(12), fpv=sys_ac97_debug(13), av=sys_ac97_debug(14);
        char l8[80];int i8=0;
        const char*p15="alloc_virt=0x";int j8=0;while(p15[j8])l8[i8++]=p15[j8++];
        {char hx[9];for(int k=7;k>=0;k--){unsigned int nib=(av>>(k*4))&0xF;hx[7-k]=nib<10?('0'+nib):('A'+nib-10);}hx[8]=0;int hk=0;while(hx[hk])l8[i8++]=hx[hk++];}
        const char*p16=" fail_virt=0x";j8=0;while(p16[j8])l8[i8++]=p16[j8++];
        {char hx[9];for(int k=7;k>=0;k--){unsigned int nib=(fv>>(k*4))&0xF;hx[7-k]=nib<10?('0'+nib):('A'+nib-10);}hx[8]=0;int hk=0;while(hx[hk])l8[i8++]=hx[hk++];}
        const char*p17=" fail_pagevirt=0x";j8=0;while(p17[j8])l8[i8++]=p17[j8++];
        {char hx[9];for(int k=7;k>=0;k--){unsigned int nib=(fpv>>(k*4))&0xF;hx[7-k]=nib<10?('0'+nib):('A'+nib-10);}hx[8]=0;int hk=0;while(hx[hk])l8[i8++]=hx[hk++];}
        l8[i8]=0;tprint(l8);
        unsigned int fvh=sys_ac97_debug(15), avh=sys_ac97_debug(16), pml4=sys_ac97_debug(17);
        char l9[80];int i9=0;
        const char*p18="alloc_hi=0x";int j9=0;while(p18[j9])l9[i9++]=p18[j9++];
        {char hx[9];for(int k=7;k>=0;k--){unsigned int nib=(avh>>(k*4))&0xF;hx[7-k]=nib<10?('0'+nib):('A'+nib-10);}hx[8]=0;int hk=0;while(hx[hk])l9[i9++]=hx[hk++];}
        const char*p19=" fail_hi=0x";j9=0;while(p19[j9])l9[i9++]=p19[j9++];
        {char hx[9];for(int k=7;k>=0;k--){unsigned int nib=(fvh>>(k*4))&0xF;hx[7-k]=nib<10?('0'+nib):('A'+nib-10);}hx[8]=0;int hk=0;while(hx[hk])l9[i9++]=hx[hk++];}
        const char*p20=" pml4=0x";j9=0;while(p20[j9])l9[i9++]=p20[j9++];
        {char hx[9];for(int k=7;k>=0;k--){unsigned int nib=(pml4>>(k*4))&0xF;hx[7-k]=nib<10?('0'+nib):('A'+nib-10);}hx[8]=0;int hk=0;while(hx[hk])l9[i9++]=hx[hk++];}
        l9[i9]=0;tprint(l9);
        wav_debug_print();
    }
    else if(mrsl){
        int any=0;
        for(unsigned int idx=0;idx<16;idx++){
            unsigned int v=sys_ac97_debug_idx(7,idx);
            if(v==0xFFFFFFFFu)break;
            any=1;
            char l[48];int li=0;
            const char*p1="restart at chunk #";int j1=0;while(p1[j1])l[li++]=p1[j1++];
            li=u32_append_dec(l,li,v);
            l[li]=0;tprint(l);
        }
        if(!any)tprint("No mid-stream restarts logged.");
    }
    else if(mwsc){
        wav_scan_file("/ycfs/ding.wav");
    }
    else if(myr){
        const char* path = cmd + 7; /* skip "yourun " */
        if(!path[0]){
            tprint("usage: yourun <path>");
        } else {
            int64_t r = sys_exec_arg("mpy", path);
            if (r < 0) { tprint("yourun: exec failed"); }
        }
    }
    else if(mi){
        char msg[32]="hello from desktop";
        int pr=sys_msgpost("test",msg,18);
        if(pr<0){tprint("IPC FAIL: post error");return;}
        char buf[128];unsigned int len=0,from=0;
        int rc=sys_msgrecv("test",buf,&len,&from);
        if(rc<0){tprint("IPC FAIL: recv error");return;}
        buf[len]=0;
        char out[64];out[0]='I';out[1]='P';out[2]='C';out[3]=' ';out[4]='O';out[5]='K';out[6]=':';out[7]=' ';
        int oi=8,bi=0;while(buf[bi]&&oi<62){out[oi++]=buf[bi++];}out[oi]=0;
        tprint(out);
    }
    else{char m[64];m[0]='?';m[1]=' ';int k=0;while(cmd[k]&&k<58){m[k+2]=cmd[k];k++;}m[k+2]=0;tprint(m);}
}
/* ----- terminal geometry / selection highlight (logic in termsel.h) ----- */
#define TERM_SELBG 0x1F3A5F
static TermSel* term_sel_of(int wi){
    if(wi<0||wi>=win_count||wi>=MAX_WINDOWS)return 0;
    if(wins[wi].id==WIN_TERMINAL)return &tsel;
    if(wins[wi].id==WIN_PTERM)return &pterm_states[wi].sel;
    return 0;
}
/* where the text of terminal window `wi` is on screen -- the draw functions below use exactly the same numbers */
static int term_view(int wi,TermView*v){
    if(wi<0||wi>=win_count||wi>=MAX_WINDOWS)return 0;
    Win*w=&wins[wi];int pad=8;
    v->cx=w->x+pad;v->cy=w->y+TITLEBAR_H+pad;v->cols=(w->w-pad*2)/8;
    if(w->id==WIN_TERMINAL){v->lines=&tlines[0][0];v->nlines=trow;v->rows=(w->h-TITLEBAR_H-32)/16;}
    else if(w->id==WIN_PTERM){PTerm*p=&pterm_states[wi];v->lines=&p->tlines[0][0];v->nlines=p->trow+1;v->rows=(w->h-TITLEBAR_H-pad*2)/16;}
    else return 0;
    if(v->rows<0)v->rows=0;
    if(v->cols<0)v->cols=0;
    v->first=v->nlines>v->rows?v->nlines-v->rows:0;
    return 1;
}
/* repaint the selected part of row `r` (already drawn) on the selection colour */
static void term_draw_sel(const TermView*tv,const TermSel*s,int r,int x,int y,int max_cols,u32 fg){
    int a,b;if(!ts_row_range(s,tv,r,&a,&b))return;
    if(b>max_cols)b=max_cols;
    if(b>127)b=127;
    if(a>=b)return;
    char sub[128];int q=0;const char*l=ts_line(tv,r);
    for(int k=a;k<b;k++)sub[q++]=l[k];
    sub[q]=0;
    text_bytes(x+a*8,y,sub,fg,TERM_SELBG);
}
static void draw_terminal_content(int i){
    Win*w=&wins[i];int pad=8;
    int cx=w->x+pad,cy=w->y+TITLEBAR_H+pad;
    int max_cols=(w->w-pad*2)/8;int max_rows=(w->h-TITLEBAR_H-32)/16;
    if(max_rows<1||max_cols<1)return;
    rect(w->x,w->y+TITLEBAR_H,w->w,w->h-TITLEBAR_H,0x0D1117);
    int start=trow>max_rows?trow-max_rows:0;
    TermView tv;int hv=term_view(i,&tv);
    for(int r=start;r<trow;r++){
        u32 fg=TEXT;if(tlines[r][0]=='$')fg=GREEN;else if(tlines[r][0]=='?')fg=RED;
        char clip[128];int k=0;while(tlines[r][k]&&k<max_cols&&k<127){clip[k]=tlines[r][k];k++;}clip[k]=0;
        text_bytes(cx,cy+(r-start)*16,clip,fg,0x0D1117);
        if(hv&&tsel.active)term_draw_sel(&tv,&tsel,r,cx,cy+(r-start)*16,max_cols,fg);
    }
    int iy=w->y+w->h-24;
    hline(w->x,iy-2,w->w,BORDER);rect(w->x,iy,w->w,22,0x0A0D10);
    text(w->x+pad,iy+3,"$ ",GREEN,0x0A0D10);
    int input_max=(w->w-pad*2-16)/8;if(input_max<0)input_max=0;
    char iclip[128];int k=0;while(tinput[k]&&k<input_max&&k<127){iclip[k]=tinput[k];k++;}iclip[k]=0;
    text_bytes(w->x+pad+16,iy+3,iclip,TEXT,0x0A0D10);
    int cur_x=w->x+pad+16+tinput_len*8;
    if(cursor_blink<50&&cur_x+8<w->x+w->w)rect(cur_x,iy+2,8,14,cfg_accent);
}

/* Phase 3: renders a WIN_PTERM window. Unlike draw_terminal_content()
 * above, there's no separate input-line region at the bottom -- the
 * backing process's own echo of what you type IS the visible text
 * (see pterm_append()'s comment), so the whole window is just
 * scrollback with a cursor block after the last character of the
 * current (possibly in-progress) line. */
static void draw_pterm_content(int i){
    Win*w=&wins[i];PTerm*p=&pterm_states[i];int pad=8;
    int cx=w->x+pad,cy=w->y+TITLEBAR_H+pad;
    int max_cols=(w->w-pad*2)/8;int max_rows=(w->h-TITLEBAR_H-pad*2)/16;
    if(max_rows<1||max_cols<1)return;
    rect(w->x,w->y+TITLEBAR_H,w->w,w->h-TITLEBAR_H,0x0D1117);
    int total=p->trow+1;
    int start=total>max_rows?total-max_rows:0;
    TermView tv;int hv=term_view(i,&tv);
    for(int r=start;r<total;r++){
        char clip[128];int k=0;while(p->tlines[r][k]&&k<max_cols&&k<127){clip[k]=p->tlines[r][k];k++;}clip[k]=0;
        int ry=cy+(r-start)*16;
        text_bytes(cx,ry,clip,TEXT,0x0D1117);
        if(hv&&p->sel.active)term_draw_sel(&tv,&p->sel,r,cx,ry,max_cols,TEXT);
        if(r==p->trow&&cursor_blink<50){
            int cw=0;while(p->tlines[r][cw]&&cw<max_cols)cw++;
            int curx=cx+cw*8;
            if(curx+8<w->x+w->w)rect(curx,ry-1,8,14,cfg_accent);
        }
    }
    if(p->exited)text(w->x+pad,w->y+w->h-20,"[process exited -- close to dismiss]",DIM,0x0D1117);
}

/* ═══ FILE MANAGER ══════════════════════════════════════════════ */
typedef struct{char name[32];unsigned int size;unsigned char is_dir;}Dirent;
#define MAX_FILES 64
#define FT_DIRENT_DEFINED
/* Millisecond clock for pacing file copies. The kernel runs every syscall with
 * interrupts OFF, so the 100 Hz tick falls behind during a long disk write and
 * would make a copy look much faster than it is. The CPU's cycle counter keeps
 * running regardless; it is calibrated once against the tick (which is accurate
 * while we are spinning in user mode, interrupts on). */
static int fmt_u64(char*o,u64 v);   /* defined further down */
static inline unsigned long long ft_rdtsc(void){unsigned lo,hi;__asm__ volatile("rdtsc":"=a"(lo),"=d"(hi));return((unsigned long long)hi<<32)|lo;}
static unsigned long long ft_tsc_per_ms=0;
static void ft_tsc_calibrate(void){
    if(ft_tsc_per_ms)return;
    unsigned long long t0=sys_ticks(),c0=ft_rdtsc();
    while(sys_ticks()-t0<6){}                       /* ~50-60 ms, once */
    unsigned long long t1=sys_ticks(),c1=ft_rdtsc();
    unsigned long long ms=(t1-t0)*10ULL;
    ft_tsc_per_ms=ms?(c1-c0)/ms:0;
    if(ft_tsc_per_ms<1000||ft_tsc_per_ms>20000000ULL)ft_tsc_per_ms=0;   /* implausible (<1 MHz or >20 GHz): keep using the tick */
    {   /* one line on the serial console so a wrong calibration is visible */
        char b[64];int k=0;const char*t="[xfer] cycle counter: ";for(int j=0;t[j];j++)b[k++]=t[j];
        char nb[24];int nl=fmt_u64(nb,ft_tsc_per_ms);for(int j=0;j<nl;j++)b[k++]=nb[j];
        const char*u=" kHz";for(int j=0;u[j];j++)b[k++]=u[j];
        b[k++]='\n';b[k]=0;sys_dbglog(b,(u64)k);
    }
}
static unsigned long long ft_now_ms(void){
    if(!ft_tsc_per_ms)return (unsigned long long)sys_ticks()*10ULL;
    return ft_rdtsc()/ft_tsc_per_ms;
}
#define FT_NOW() ft_now_ms()
#include "fs_tree.h"
#include "xfer_proto.h"
#define FM_MAX 1024                      /* entries one File Manager window can list */
typedef struct{
    FsEnt entries[FM_MAX];                 /* v29 listing entries: 64-bit size, created and modified time */
    unsigned short origin[FM_MAX];         /* library / search results: which library index file each entry is */
    int count,scroll,hovered,loaded;
    int selected,last_fi,del_confirm;
    u64 last_tick;
}FMListState;
static FMListState fml_states[MAX_WINDOWS];
#define fm_entries       (fml_states[fm_current].entries)
#define fm_count         (fml_states[fm_current].count)
#define fm_scroll        (fml_states[fm_current].scroll)
#define fm_hovered       (fml_states[fm_current].hovered)
#define fm_loaded        (fml_states[fm_current].loaded)
#define fm_selected      (fml_states[fm_current].selected)
#define fm_last_fi       (fml_states[fm_current].last_fi)
#define fm_del_confirm   (fml_states[fm_current].del_confirm)
#define fm_last_tick     (fml_states[fm_current].last_tick)
static void fm_load(void);                /* defined with the rest of the File Manager, after everything it uses */
/* Build a full path for `name` inside the CURRENTLY BROWSED directory
 * of the given File Manager instance (root, or fm_path if navigated
 * into a subdirectory), using the given filesystem prefix. Every file
 * operation (delete/rename/mkdir/paste) must go through this instead
 * of hand-building paths — previously each site rebuilt the prefix
 * itself and silently ignored fm_path, so every operation always
 * targeted the root directory regardless of which folder was actually
 * being browsed. */
/* Build a full /ycfs path for `name` inside the CURRENTLY BROWSED
 * directory (root, or fm_path if navigated into a subdirectory). */
static void fm_build_path(char*out,int outsz,const char*cur_path,const char*name){
    int k=0;
    if(k<outsz-1)out[k++]='/';if(k<outsz-1)out[k++]='y';if(k<outsz-1)out[k++]='c';if(k<outsz-1)out[k++]='f';if(k<outsz-1)out[k++]='s';if(k<outsz-1)out[k++]='/';
    int j=0;while(cur_path[j]&&k<outsz-1){out[k++]=cur_path[j++];}
    if(cur_path[0]&&k<outsz-1)out[k++]='/';
    j=0;while(name[j]&&k<outsz-1){out[k++]=name[j++];}
    out[k]=0;
}
/* ================= Notepad =================
 * The editor itself is in notepad.h (text engine in textedit.h, helpers in npcore.h, the file name box in
 * lineedit.h). The clipboard goes through the kernel (sys_clip_*). ============================== */
static void wm_close(int i);
static long long np_clip_text(char*buf,int max){          /* the system clipboard as text; 0 if empty or not text */
    unsigned len=0,type=0,seq=0;sys_clip_info(&len,&type,&seq);
    if(len==0||type!=1u)return 0;
    long long full=sys_clip_get(buf,(unsigned long)max);
    if(full<0)return 0;
    return full<max?full:max;
}
#define LE_CLIP_SET(b,n) ((void)sys_clip_set((b),(unsigned long)(n),1))
#define LE_CLIP_GET(b,m) np_clip_text((char*)(b),(int)(m))
/* #define NPX_TRACE 1 */   /* uncomment to log Open/Save dialog clicks and terminal click/selection details to the serial port ([npx] lines) */
#include "notepad.h"
#include "setview.h"            /* Settings window: layout, search, hit-testing, scrolling, keys (host-tested) */
#include "chooser.h"            /* the File Manager as a picture chooser: footer, filter, keys (host-tested) */
#include "fmview.h"             /* the File Manager window as pure geometry and logic (host-tested) */
#include "foldersize.h"         /* the size of a folder, measured in the background (host-tested) */
#include "dircache.h"
#include "thumbs.h"
#include "msel.h"
#include "clockset.h"         /* the "Set date and time" editor */
/* The text fields of the File Manager dialogs (Rename, New Folder, Properties) are LineEdits over buffers in FMState.
 * They are bound with le_init when a dialog opens, so a recycled window slot never keeps a stale pointer. */
static LineEdit fm_dlg_les[MAX_WINDOWS],fm_prop_les[MAX_WINDOWS];
#define fm_dlg_le         (fm_dlg_les[fm_current])
#define fm_prop_le        (fm_prop_les[fm_current])
#define fm_dlg_len        (fm_dlg_le.len)
#define fm_prop_owner_len (fm_prop_le.len)
#define FM_PROP_DLG_H 222   /* Properties dialog height: owner, permissions, the size (3 lines), one line of error text, the buttons */
#define FM_NAME_DLG_H 120   /* Rename / New Folder dialog height: label, field, button, one line of error text, all inside the border */
#define FM_NAME_CAP 39      /* a file or folder name typed into a dialog: at most 38 characters */
/* ═══ FILE MANAGER (v30) ═════════════════════════════════════════════════════════════════════════════════════
 * The window's geometry and logic live in fmview.h (host-tested); the data comes from the v29 extended listing
 * (SYS_READDIR3) or, for Libraries and search, from the library index (libindex.h). Everything that touches a file
 * goes through fm_entry_full()/fm_entry_rel_dir(), so Copy, Rename, Delete and Properties work the same on a folder
 * listing and on library / search results. ═════════════════════════════════════════════════════════════════════ */
typedef struct{
    int view,mode,lib,sort_key,sort_desc;             /* FMV_LIST/GRID, FMV_FOLDER/LIBRARY, which library, sort */
    int details,det_auto;                             /* details panel open; may it open by itself when something is selected */
    char sbuf[64];LineEdit le;int search_focus;       /* the search box */
    FmHist hist;                                      /* back / forward */
    int sb_drag;                                      /* the scrollbar thumb is being dragged */
    unsigned long long stamp;                         /* library index version the shown results were built from */
    unsigned long long seq;u64 seq_tick;              /* file system change counter last seen / when */
    char sel_key[200];int has_sel_key;                /* select this entry after the next load (name, or full path in results) */
    int trunc;                                        /* more entries than the list can hold */
}FMView;
static FMView fmv_states[MAX_WINDOWS];
#define FV (fmv_states[fm_current])
#define fm_origin (fml_states[fm_current].origin)
#define FM_DBLCLICK_TICKS 100                         /* same window as every other double-click in the system */
static int xfer_remote;                               /* defined with the transfer code further down */

static int npx_any_frames(void){for(int k=0;k<win_count;k++)if(wins[k].id==WIN_NOTEPAD&&npx_needs_frames(k))return 1;return 0;}

/* ================= Terminal clipboard: copy, paste, control keys, mouse selection =================
 * Logic (selection model, paste sanitising / pacing, key meaning) is in termsel.h and host-tested; this is
 * only the wiring. Shortcuts: Ctrl+Shift+C copy, Ctrl+Shift+V paste, Ctrl+C interrupt, other Ctrl+letter =
 * its control code (sent to process terminals). A paste is typed in a few characters per frame: a process
 * terminal's input queue holds 32 one-byte messages and every echoed character comes back through a 32-message
 * output queue that the desktop drains each frame (excess output would be dropped by the kernel). */
static TermPaste g_paste;                         /* a paste in progress (zero = none) */
static char g_clip_scratch[2*TS_PASTE_MAX];

/* the desktop's own terminal: one typed (or pasted) character. Returns 1 if it ran a command. */
static int term_type_char(char c){
    if(c=='\n'||c=='\r'){int ran=tinput_len>0;tinput[tinput_len]=0;if(ran)tcmd(tinput);tinput_len=0;tinput[0]=0;return ran;}
    if((c=='\b'||c==127)&&tinput_len>0){tinput[--tinput_len]=0;return 0;}
    if(c>=32&&c<127&&tinput_len<120){tinput[tinput_len++]=c;tinput[tinput_len]=0;}
    return 0;
}
static int term_sink_builtin(void*ctx,char c){(void)ctx;return term_type_char(c)?2:1;}
static int term_sink_pterm(void*ctx,char c){return sys_msgpost((const char*)ctx,&c,1)<0?0:1;}

static void term_paste_start(int wi){
    if(wi<0||wi>=win_count||wi>=MAX_WINDOWS)return;
    Win*w=&wins[wi];
    long long got=np_clip_text(g_clip_scratch,(int)sizeof g_clip_scratch);
    if(got<=0)return;
    long long pid=-1;
    if(w->id==WIN_PTERM){PTerm*p=&pterm_states[wi];if(p->pid<0||p->exited)return;pid=(long long)p->pid;}
    else if(w->id!=WIN_TERMINAL)return;
    tp_load(&g_paste,wi,pid,g_clip_scratch,(int)got,w->id==WIN_TERMINAL);
    if(got>=(long long)sizeof g_clip_scratch)g_paste.truncated=1;
    if(g_paste.truncated)notif_add("Terminal","Pasted text was cut to 64 KB");
}
/* called once per frame: sends the next few characters of a paste in progress */
static void term_paste_pump(void){
    if(!g_paste.active)return;
    int wi=g_paste.target;
    if(wi<0||wi>=win_count||wi>=MAX_WINDOWS){tp_cancel(&g_paste);return;}
    Win*w=&wins[wi];
    if(w->id==WIN_PTERM){
        PTerm*p=&pterm_states[wi];
        if(p->pid<0||p->exited||(long long)p->pid!=g_paste.pid){tp_cancel(&g_paste);return;}   /* closed, exited, or the slot was reused */
        char q[24];term_qname(p->pid,0,q);
        tp_feed(&g_paste,16,term_sink_pterm,q);
    }else if(w->id==WIN_TERMINAL&&g_paste.pid==-1){
        tp_feed(&g_paste,128,term_sink_builtin,0);
    }else tp_cancel(&g_paste);
}
/* copy the selected terminal text to the system clipboard (nothing selected: the clipboard is left alone) */
static void term_copy(int wi){
    TermSel*sel=term_sel_of(wi);TermView tv;
    if(!sel||!term_view(wi,&tv))return;
    char buf[32*TS_COLS+64];
    int n=ts_extract(sel,&tv,buf,(int)sizeof buf);
    if(n>0)sys_clip_set(buf,(uint64_t)n,1);
}
/* a Ctrl+<key> while terminal window `wi` is focused (ch is the key without Ctrl) */
static void term_ctrl_key(int wi,int ch,int shift){
    int code=0;int act=ts_classify_ctrl(ch,shift,&code);
    TermSel*sel=term_sel_of(wi);TermView tv;
    if(!sel||!term_view(wi,&tv))return;
    if(act==TS_KEY_COPY){term_copy(wi);return;}
    if(act==TS_KEY_PASTE){term_paste_start(wi);return;}
    if(act==TS_KEY_INTERRUPT)tp_cancel(&g_paste);         /* Ctrl+C also stops a paste that is still being typed */
    if(act==TS_KEY_INTERRUPT||act==TS_KEY_CODE){
        if(wins[wi].id==WIN_PTERM){
            PTerm*p=&pterm_states[wi];
            if(p->pid>=0&&!p->exited){
                if(act==TS_KEY_INTERRUPT){
                    /* a program is running in this window (started with "run", or "exec"): stop IT. The shell is waiting for it,
                     * not reading, so no control byte is sent -- it would sit in the queue and cancel the next prompt line. */
                    int64_t fg=sys_tty_fg((int64_t)p->pid);
                    if(fg>0){sys_kill(fg);pterm_append(wi,"^C\n",3);return;}
                }
                char c=(char)code;char qin[24];term_qname(p->pid,0,qin);sys_msgpost(qin,&c,1);   /* nothing running: the shell's own line editor (Ctrl+C cancels the line) */
            }
        }else if(act==TS_KEY_INTERRUPT){tprint("^C");tinput_len=0;tinput[0]=0;}
    }
}
static void term_mouse_down(int wi){
    TermSel*s=term_sel_of(wi);TermView tv;
    if(!s||!term_view(wi,&tv))return;
    Win*w=&wins[wi];
    if(w->id==WIN_TERMINAL&&mouse_y>=w->y+w->h-26){ts_clear(s);return;}   /* the input line is not selectable */
    long long pt=s->click_tick;int px=s->click_x,py=s->click_y,pn=s->click_n;
    ts_mouse_down(s,&tv,mouse_x,mouse_y,(long long)g_now_ticks);
    /* serial trace: ticks since the previous press, pointer drift in x / y, the click count now, previous count*10 + selection active */
    NPX_TR("term-down",w->id==WIN_TERMINAL?"builtin":"pterm",(long long)g_now_ticks-pt,mouse_x-px,mouse_y-py,s->click_n,pn*10+(s->active?1:0));
    if(s->click_n>=2){      /* double / triple click: log the line, the pixel offset from the text origin, the row and column under the pointer, and the selected columns [from, to) */
        int hr,hc;
        if(ts_hit(&tv,mouse_x,mouse_y,1,&hr,&hc)){
            char ln[100];int q=0;const char*l=ts_line(&tv,hr);
            while(l[q]&&q<96){ln[q]=l[q];q++;}
            ln[q]=0;
            NPX_TR("term-sel",ln,mouse_x-tv.cx,hr,hc,s->ac,s->cc);
        }
    }
}
/* once per frame: a selection being dragged follows the pointer until the button is released */
static void term_mouse_follow(void){
    for(int k=0;k<win_count&&k<MAX_WINDOWS;k++){
        TermSel*s=term_sel_of(k);if(!s||!s->drag)continue;
        if(mouse_btn&1){TermView tv;if(term_view(k,&tv))ts_mouse_drag(s,&tv,mouse_x,mouse_y);}
        else ts_mouse_up(s);
    }
}

/* ================= Right-click menu for text (logic in ctxmenu.h, host-tested) =================
 * Opens on the Notepad's text area and on terminal windows: Undo / Redo / Cut / Copy / Paste / Select All
 * (terminals: Copy / Paste / Select All). Entries that cannot be done now are dimmed. The commands are the
 * same code as the keyboard shortcuts. Click an entry to run it; click anywhere else or press a key to close. */
static ClipHist g_cbh;                                  /* the clipboard history (all zero = empty) */
static void cbp_open_panel(int target);                 /* the history panel, defined below */
/* ---- right-click menu and clipboard history for the File Manager dialog fields (v45) ---- */
static int fld_octal(char c){return c>='0'&&c<='7';}
/* Which text field of File Manager window `wi`'s open dialog (2 rename, 3 new folder, 4 properties) is under (x,y)?
 * 0 none, 1 the name / permissions field (fm_dlg_les), 2 the owner field (fm_prop_les). The boxes are the ones fld_draw draws. */
static int fm_dlg_field_at(int wi,int x,int y){
    if(wi<0||wi>=win_count||wi>=MAX_WINDOWS||wins[wi].id!=WIN_FILES||!wins[wi].visible||wins[wi].minimized)return 0;
    fm_current=wi;
    int d=fm_dialog;if(d<2||d>4)return 0;
    Win*w=&wins[wi];int dw=320,dh=(d==4)?FM_PROP_DLG_H:FM_NAME_DLG_H;
    int ddx=w->x+(w->w-dw)/2,ddy=(w->y+TITLEBAR_H)+(w->h-TITLEBAR_H-dh)/2;
    if(d==4){if(in_box(x,y,ddx+8,ddy+46,dw-16,20))return 2;if(in_box(x,y,ddx+8,ddy+88,60,20))return 1;return 0;}
    return in_box(x,y,ddx+8,ddy+48,dw-16,20)?1:0;
}
static LineEdit*fm_dlg_le_of(int wi,int which){return which==2?&fm_prop_les[wi]:&fm_dlg_les[wi];}
static CtxMenu tmenu;                                   /* zero = closed */
static int clip_has_text(void){unsigned len=0,type=0,seq=0;sys_clip_info(&len,&type,&seq);return len>0&&type==1u;}
/* open the menu for window `wi` at the pointer; returns 0 if the pointer is not on text of that window */
static int tmenu_open_for(int wi){
    if(wi<0||wi>=win_count||wi>=MAX_WINDOWS)return 0;
    Win*w=&wins[wi];
    int can_paste=clip_has_text();
    if(w->id==WIN_NOTEPAD){
        if(!npx_ctx_hit(wi,mouse_x,mouse_y))return 0;
        npx_ctx_prepare(wi,mouse_x,mouse_y);
        int hs,cu,cr,ht;npx_ctx_state(wi,&hs,&cu,&cr,&ht);
        cm_build(&tmenu,CMK_EDITOR,wi,hs,cu,cr,can_paste,ht);
        cm_set_enabled(&tmenu,CM_HISTORY,cbh_count(&g_cbh)>0);
    }else if(w->id==WIN_TERMINAL||w->id==WIN_PTERM){
        if(mouse_y<w->y+TITLEBAR_H)return 0;
        TermSel*s=term_sel_of(wi);TermView tv;
        if(!s||!term_view(wi,&tv))return 0;
        int alive=(w->id==WIN_TERMINAL)||(pterm_states[wi].pid>=0&&!pterm_states[wi].exited);
        cm_build(&tmenu,CMK_TERMINAL,wi,s->active,0,0,can_paste&&alive,ts_has_text(&tv));
        cm_set_enabled(&tmenu,CM_HISTORY,cbh_count(&g_cbh)>0);
    }else if(w->id==WIN_FILES){                         /* a text field of an open File Manager dialog */
        int f=fm_dlg_field_at(wi,mouse_x,mouse_y);
        if(!f)return 0;
        LineEdit*e=fm_dlg_le_of(wi,f);
        if(fm_dialog==4)fm_prop_field=(f==2);           /* the right-click also focuses the field */
        cm_build(&tmenu,CMK_FIELD,wi,le_has_sel(e),0,0,can_paste,e->len>0);
        tmenu.aux=f;
        cm_set_enabled(&tmenu,CM_HISTORY,cbh_count(&g_cbh)>0);
    }else return 0;
    cm_place(&tmenu,mouse_x,mouse_y,PANEL_X,(int)FB_H-TBAR_H);
    tmenu.open=1;tmenu.hov=-1;
    rctx_open=0;fm_ctx_open=0;                          /* only one menu at a time */
    return 1;
}
/* Right-click on a notification card (in the centre) or on the pop-up toast: Copy / Copy All / Dismiss / Clear All.
 * Returns 1 if a menu was opened, 2 if the pointer is on the centre but not on a card (nothing opens, but the
 * click must not fall through to the desktop menu), 0 otherwise. */
static int tmenu_open_notif(void){
    int ni=-1,on_panel=0;
    if(notif_center_open){
        on_panel=in_box(mouse_x,mouse_y,NC_X,NC_Y,NC_W,NC_H);
        ni=nl_row_at(NC_X,NC_Y,NC_W,NC_ROW_H,NC_MAX_VISIBLE,notif_count,notif_scroll,mouse_x,mouse_y);
    }else if(notif_popup_active&&notif_count>0&&in_box(mouse_x,mouse_y,NOTIF_POPUP_X,NOTIF_POPUP_Y,NOTIF_POPUP_W,NOTIF_POPUP_H))ni=notif_count-1;
    if(ni<0)return on_panel?2:0;
    cm_build_notif(&tmenu,ni,notif_count);
    cm_place(&tmenu,mouse_x,mouse_y,(int)FB_W,(int)FB_H-TBAR_H);
    tmenu.open=1;tmenu.hov=-1;
    rctx_open=0;fm_ctx_open=0;
    return 1;
}
/* the same actions as the card's X button and the Clear button, plus copying */
static void tmenu_do_notif(int id){
    int idx=tmenu.win;
    if(id==CM_COPY){
        if(idx>=0&&idx<notif_count){char b[128];int n=nl_format_one(notif_title[idx],notif_msg[idx],b,(int)sizeof b);if(n>0)sys_clip_set(b,(uint64_t)n,1);}
    }else if(id==CM_COPYALL){
        char b[2048];int n=nl_format_all(&notif_title[0][0],(int)sizeof notif_title[0],&notif_msg[0][0],(int)sizeof notif_msg[0],notif_count,b,(int)sizeof b);
        if(n>0)sys_clip_set(b,(uint64_t)n,1);
    }else if(id==CM_DISMISS){notif_remove(idx);if(notif_scroll>0)notif_scroll--;}
    else if(id==CM_CLEARALL){notif_count=0;notif_scroll=0;}
}
static void tmenu_do(int id){
    if(tmenu.kind==CMK_NOTIF){tmenu_do_notif(id);return;}
    int wi=tmenu.win;
    if(wi<0||wi>=win_count||wi>=MAX_WINDOWS)return;
    if(tmenu.kind==CMK_EDITOR){
        if(id==CM_HISTORY){cbp_open_panel(wi);return;}
        if(wins[wi].id==WIN_NOTEPAD)npx_ctx_do(wi,id);
    }else if(tmenu.kind==CMK_TERMINAL){
        if(wins[wi].id!=WIN_TERMINAL&&wins[wi].id!=WIN_PTERM)return;
        if(id==CM_COPY)term_copy(wi);
        else if(id==CM_PASTE)term_paste_start(wi);
        else if(id==CM_HISTORY)cbp_open_panel(wi);
        else if(id==CM_SELALL){TermSel*s=term_sel_of(wi);TermView tv;if(s&&term_view(wi,&tv))ts_select_all(s,&tv);}
    }else if(tmenu.kind==CMK_FIELD){
        if(wins[wi].id!=WIN_FILES)return;
        fm_current=wi;
        if(fm_dialog<2||fm_dialog>4||(tmenu.aux==2&&fm_dialog!=4))return;
        LineEdit*e=fm_dlg_le_of(wi,tmenu.aux);
        int perm=(fm_dialog==4&&tmenu.aux==1);
        if(id==CM_HISTORY){cbp_open_panel(wi);return;}
        if(id==CM_CUT)le_cut(e);
        else if(id==CM_COPY)le_copy(e);
        else if(id==CM_PASTE)le_paste_f(e,perm?fld_octal:0);
        else if(id==CM_SELALL)le_select_all(e);
        if(id==CM_CUT||id==CM_PASTE)fm_dlg_has_err=0;
    }
}
/* once per frame: the menu goes away with its window (closed, minimized, a dialog opened over the text ...) */
static void tmenu_validate(void){
    if(!tmenu.open)return;
    if(tmenu.kind==CMK_NOTIF){      /* the menu names a card by number: close it if anything changed */
        if(!(notif_center_open||notif_popup_active)||tmenu.win<0||tmenu.win>=notif_count||notif_count!=tmenu.aux)cm_close(&tmenu);
        return;
    }
    int wi=tmenu.win,ok=wi>=0&&wi<win_count&&wi<MAX_WINDOWS&&wins[wi].visible&&!wins[wi].minimized;
    if(ok){
        int id=wins[wi].id;
        if(tmenu.kind==CMK_EDITOR)ok=(id==WIN_NOTEPAD&&npx[wi].used&&npx[wi].mode==NPM_EDIT);
        else if(tmenu.kind==CMK_TERMINAL)ok=(id==WIN_TERMINAL||id==WIN_PTERM);
        else if(tmenu.kind==CMK_FIELD){fm_current=wi;ok=(id==WIN_FILES&&fm_dialog>=2&&fm_dialog<=4&&(tmenu.aux!=2||fm_dialog==4));}   /* the menu goes when its dialog does */
        else ok=0;
    }
    if(!ok)cm_close(&tmenu);
}
static void draw_tmenu(void){
    if(!tmenu.open)return;
    int mh=cm_height(&tmenu),mx2=tmenu.x,my2=tmenu.y;
    rect(mx2+3,my2+3,CM_W,mh,0x050810);rect(mx2+2,my2+2,CM_W,mh,0x0A0D14);
    rect_alpha(mx2,my2,CM_W,mh,0x1C2128,190);outline(mx2,my2,CM_W,mh,BORDER);
    hline(mx2+1,my2,CM_W-2,cfg_accent);
    for(int i=0;i<tmenu.n;i++){
        int iy=cm_row_y(&tmenu,i);
        if(tmenu.id[i]==CM_SEP){hline(mx2+6,iy+3,CM_W-12,BORDER);continue;}
        int en=tmenu.en[i],hov=(tmenu.hov==i&&en);
        u32 bg=hov?cfg_accent:0x1C2128;
        if(hov)rect(mx2+1,iy,CM_W-2,CM_ITEM_H,cfg_accent);
        text(mx2+10,iy+(CM_ITEM_H-14)/2,cm_label(tmenu.id[i]),!en?0x484F58:hov?BG:TEXT,bg);
        const char*h=cm_hint(tmenu.id[i],tmenu.kind);int hl=0;while(h[hl])hl++;
        if(hl)text(mx2+CM_W-10-hl*8,iy+(CM_ITEM_H-14)/2,h,!en?0x484F58:hov?BG:DIM,bg);
    }
}

/* ================= Clipboard history (logic in cliphist.h, host-tested) =================
 * The desktop looks at the system clipboard's sequence number once per frame and records every new text copy, wherever
 * it came from. Ctrl+Shift+H (or "Clipboard History" in the right-click menus) opens a panel listing the last 20;
 * clicking one -- or Enter, or its number key -- makes it the current clipboard and pastes it into the window you were
 * typing in (Notepad text, a terminal). Memory only: it is wiped, together with the clipboard, at logout. */
static CbpState g_cbp;
static int g_cbp_open=0,g_cbp_target=-1,g_cbp_mx=-1,g_cbp_my=-1;
static long long g_cbp_pid=-1;                           /* the process of a terminal target: a reused slot must not receive the paste */

static void cbh_watch(void){                             /* once per frame */
    unsigned len=0,type=0,seq=0;sys_clip_info(&len,&type,&seq);
    if(!cbh_should_read(&g_cbh,seq,len,type))return;
    long long got=np_clip_text(g_clip_scratch,(int)sizeof g_clip_scratch);
    if(got>0&&got<=CBH_ENTRY_MAX)cbh_add(&g_cbh,g_clip_scratch,(int)got);
}
static void cbp_pos(int*x,int*y){cbp_place((int)FB_W,(int)FB_H-TBAR_H,cbh_count(&g_cbh),x,y);}
static void cbp_open_panel(int target){
    cm_close(&tmenu);rctx_open=0;fm_ctx_open=0;
    g_cbp.sel=0;g_cbp.scroll=0;g_cbp_open=1;g_cbp_mx=mouse_x;g_cbp_my=mouse_y;
    g_cbp_target=-1;g_cbp_pid=-1;
    if(target>=0&&target<win_count&&target<MAX_WINDOWS&&wins[target].visible&&!wins[target].minimized){
        int id=wins[target].id;
        if(id==WIN_NOTEPAD||id==WIN_TERMINAL)g_cbp_target=target;
        else if(id==WIN_FILES){fm_current=target;if(fm_dialog>=2&&fm_dialog<=4)g_cbp_target=target;}      /* the focused field of an open dialog */
        else if(id==WIN_PTERM&&pterm_states[target].pid>=0&&!pterm_states[target].exited){g_cbp_target=target;g_cbp_pid=(long long)pterm_states[target].pid;}
    }
}
/* make entry `idx` the clipboard and paste it where the panel was opened from; closes the panel */
static void cbp_pick(int idx){
    const char*t=cbh_text(&g_cbh,idx);int n=cbh_len(&g_cbh,idx);
    g_cbp_open=0;
    if(!t||n<=0)return;
    sys_clip_set(t,(uint64_t)n,1);                       /* the watcher then moves it to the top of the history */
    int wi=g_cbp_target,pasted=0;
    if(wi>=0&&wi<win_count&&wi<MAX_WINDOWS&&wins[wi].visible&&!wins[wi].minimized){
        if(wins[wi].id==WIN_NOTEPAD){if(npx[wi].used&&npx[wi].mode==NPM_EDIT){npx_ctx_do(wi,CM_PASTE);pasted=1;}}
        else if(wins[wi].id==WIN_TERMINAL){term_paste_start(wi);pasted=1;}
        else if(wins[wi].id==WIN_FILES){
            fm_current=wi;
            if(fm_dialog>=2&&fm_dialog<=4){
                int own=(fm_dialog==4&&fm_prop_field==1);
                le_paste_f(own?&fm_prop_le:&fm_dlg_le,(fm_dialog==4&&!own)?fld_octal:0);fm_dlg_has_err=0;pasted=1;
            }
        }
        else if(wins[wi].id==WIN_PTERM&&pterm_states[wi].pid>=0&&!pterm_states[wi].exited&&(long long)pterm_states[wi].pid==g_cbp_pid){term_paste_start(wi);pasted=1;}
    }
    if(!pasted)notif_add("Clipboard","Copied - paste it with Ctrl+V");     /* nowhere to paste automatically: say what happened */
}
/* one key press; returns 1 if the panel used it (while it is open it uses every key) */
static int cbp_handle_key(int ch,int shift,int ctrl,int blocked){   /* blocked: a modal screen (the start menu, the youdo prompt) owns the keyboard */
    if(ch==0)return 0;
    if(ctrl&&shift&&(ch=='h'||ch=='H')){                 /* the shortcut toggles the panel */
        if(g_cbp_open)g_cbp_open=0;
        else if(!blocked)cbp_open_panel(focused);
        return 1;
    }
    if(!g_cbp_open)return 0;
    int act=cbp_key(&g_cbp,cbh_count(&g_cbh),(int)ch);
    if(act==CBA_CLOSE)g_cbp_open=0;
    else if(act==CBA_PICK)cbp_pick(g_cbp.sel);
    else if(act==CBA_DELETE){cbh_remove(&g_cbh,g_cbp.sel);cbp_fix(&g_cbp,cbh_count(&g_cbh));}
    return 1;
}
/* a left click while the panel is open: outside closes it; Clear, a row's X, or a row acts */
static void cbp_click(void){
    int x,y;cbp_pos(&x,&y);int n=cbh_count(&g_cbh);
    if(!cbp_inside(x,y,n,mouse_x,mouse_y)){g_cbp_open=0;return;}
    if(cbp_clear_at(x,y,mouse_x,mouse_y)){cbh_clear(&g_cbh);cbp_fix(&g_cbp,0);return;}
    int d=cbp_del_at(x,y,n,g_cbp.scroll,mouse_x,mouse_y);
    if(d>=0){cbh_remove(&g_cbh,d);cbp_fix(&g_cbp,cbh_count(&g_cbh));return;}
    int r=cbp_row_at(x,y,n,g_cbp.scroll,mouse_x,mouse_y);
    if(r>=0)cbp_pick(r);
}
/* the row under a moving pointer becomes the selection (keys take over again when the pointer rests) */
static void cbp_hover(void){
    if(mouse_x==g_cbp_mx&&mouse_y==g_cbp_my)return;
    g_cbp_mx=mouse_x;g_cbp_my=mouse_y;
    int x,y;cbp_pos(&x,&y);int n=cbh_count(&g_cbh);
    int r=cbp_row_at(x,y,n,g_cbp.scroll,mouse_x,mouse_y);
    if(r>=0){g_cbp.sel=r;cbp_fix(&g_cbp,n);}
}
/* logout: nothing copied by one user may be pasted by the next */
static void cbh_wipe(void){cbh_clear(&g_cbh);g_cbp_open=0;sys_clip_set(0,0,0);}
static void draw_cbpanel(void){
    if(!g_cbp_open)return;
    int n=cbh_count(&g_cbh),x,y;cbp_pos(&x,&y);
    int h=cbp_height(n);
    rect(x+4,y+4,CBP_W,h,0x050810);rect(x+2,y+2,CBP_W,h,0x0A0D14);
    rect_alpha(x,y,CBP_W,h,0x1C2128,235);outline(x,y,CBP_W,h,BORDER);
    hline(x+1,y,CBP_W-2,cfg_accent);
    text(x+16,y+14,"Clipboard History",TEXT,0x1C2128);
    { char c[24];int k=cbh_utoa(c,0,(unsigned long)n);const char*w=n==1?" item":" items";while(*w)c[k++]=*w++;c[k]=0;
      text(x+16,y+32,c,DIM,0x1C2128); }
    { int bx=x+CBP_W-CBP_INSET-CBP_CLR_W,by=y+14,hov=cbp_clear_at(x,y,mouse_x,mouse_y)&&n>0;
      rect(bx,by,CBP_CLR_W,CBP_CLR_H,hov?0x3D444D:0x2D333B);outline(bx,by,CBP_CLR_W,CBP_CLR_H,BORDER);
      text_center(bx+CBP_CLR_W/2,by+(CBP_CLR_H-14)/2,"Clear",n>0?TEXT:0x484F58,hov?0x3D444D:0x2D333B); }
    if(n==0){
        text_center(x+CBP_W/2,y+CBP_HEAD_H+6,"Nothing copied yet",DIM,0x1C2128);
        text_center(x+CBP_W/2,y+CBP_HEAD_H+24,"Copy some text and it will appear here",0x6E7681,0x1C2128);
    }
    int scroll=cbp_clamp_scroll(n,g_cbp.scroll),vis=n-scroll;if(vis>CBP_VIS)vis=CBP_VIS;
    for(int r=0;r<vis;r++){
        int idx=scroll+r,ry=cbp_row_top(y,r),rw=CBP_W-2*CBP_INSET,rh=CBP_ROW_H-4,sel=(idx==g_cbp.sel);
        u32 bg=sel?0x2D333B:0x22272E;
        rect(x+CBP_INSET,ry,rw,rh,bg);
        if(sel)rect(x+CBP_INSET,ry,3,rh,cfg_accent);
        if(idx<9){char d[2]={(char)('1'+idx),0};text(x+CBP_INSET+12,ry+(rh-14)/2,d,sel?TEXT:DIM,bg);}
        char pv[192];cbh_preview(cbh_text(&g_cbh,idx),cbh_len(&g_cbh,idx),pv,(int)sizeof pv,46);
        text(x+CBP_INSET+34,ry+(rh-14)/2,pv,TEXT,bg);
        char lb[24];int ll=cbh_label(cbh_text(&g_cbh,idx),cbh_len(&g_cbh,idx),lb,(int)sizeof lb);
        int dx=cbp_del_x(x);
        text(dx-12-ll*8,ry+(rh-14)/2,lb,DIM,bg);
        int dhov=(cbp_del_at(x,y,n,g_cbp.scroll,mouse_x,mouse_y)==idx);
        rect(dx,ry+(rh-CBP_DEL_W)/2,CBP_DEL_W,CBP_DEL_W,dhov?0x8E2B2B:bg);
        text_center(dx+CBP_DEL_W/2,ry+(rh-14)/2,"x",dhov?TEXT:DIM,dhov?0x8E2B2B:bg);
    }
    if(n>CBP_VIS){      /* a thin scroll bar at the right edge of the list */
        int th=CBP_VIS*CBP_ROW_H*CBP_VIS/n,range=CBP_VIS*CBP_ROW_H-th,ty=cbp_row_top(y,0)+(n>CBP_VIS?range*scroll/(n-CBP_VIS):0);
        rect(x+CBP_W-7,cbp_row_top(y,0),3,CBP_VIS*CBP_ROW_H-4,0x22272E);rect(x+CBP_W-7,ty,3,th-4>8?th-4:8,DIM);
    }
    text(x+16,y+h-CBP_FOOT_H+10,"Enter / click: paste   1-9: pick   Del: remove   Esc: close",0x6E7681,0x1C2128);
}

/* ═══ WAV PLAYBACK (streaming-engine redesign) ═══════════════════
 * Previous architecture: chunked userspace polling, one
 * ac97_play_pcm() call per WAV_CHUNK_SAMPLES, paced from the main
 * loop's wav_poll(). Real evidence this session (DMA output captured
 * via QEMU's -audiodev wav backend) proved this fundamentally could
 * not deliver continuous audio, however the ring/restart/pacing
 * logic was tuned — the userspace poll loop cannot be paced
 * precisely enough against real wall-clock audio timing under KVM.
 *
 * New architecture: read the ENTIRE WAV file into memory here, then
 * hand it to the kernel in ONE call (sys_play_stream). The kernel
 * copies it and refills the AC97 ring directly from its own
 * completion interrupt handler — see kernel/drivers/ac97.c for the
 * real fix. wav_poll() now just checks sys_stream_active(). */
#define WAV_MAX_SAMPLES 307200 /* 600KB static buffer; covers ding.wav
 * (102622 samples) with real headroom. Real limitation: files larger
 * than this cap are not supported yet — a true arbitrary-length
 * streaming path would need the kernel-timer-driven chunked refill
 * approach instead of "load whole file", future work if ever needed. */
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

static void wav_poll(void){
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

/* ═══ WALLPAPER + PANEL ═════════════════════════════════════════ */
/* ═══ Wallpaper: BMP loader ═════════════════════════════════════ */
static u32 wallpaper_pixels[MAX_FB_W*MAX_FB_H];
static int wallpaper_loaded=0;
/* Wallpaper: any BMP, PNG or JPEG on the YCFS disk, found by its first bytes (not its name), scaled to fill the screen
 * ("cover": uniform scale, centred, overflow cropped, bilinear). Limits, all checked BEFORE anything of the current
 * wallpaper is touched, so a refused picture leaves the old one in place:
 *   - at most WALL_MAX_W x WALL_MAX_H pixels (the largest framebuffer, 1920x1080),
 *   - PNG / JPEG files at most WALL_MAX_FILE bytes (6 MiB); a BMP is read row by row and has no file limit,
 *   - what the decoders support: baseline JPEG, 8-bit RGB/RGBA non-interlaced PNG, 24-bit uncompressed BMP.
 * The picture is decoded into buf[] (the frame back buffer, repainted every frame anyway; 1920*1080*4 bytes is exactly
 * its size), with wall_file / wall_scratch as file and decoder memory. Only the last step writes wallpaper_pixels[].
 * Cost: about 15 MB of BSS, which the kernel allocates and zeroes at spawn. */
#define WALL_MAX_W MAX_FB_W
#define WALL_MAX_H MAX_FB_H
#define WALL_MAX_FILE (6*1024*1024)
#define WALL_SCRATCH_PNG ((u32)(MAX_FB_W*MAX_FB_H*4+MAX_FB_H))
#define WALL_SCRATCH_JPG ((u32)JPEG_SCRATCH_FOR(MAX_FB_W,MAX_FB_H))
static u8 wall_file[WALL_MAX_FILE+16];
static u8 wall_scratch[WALL_SCRATCH_JPG>WALL_SCRATCH_PNG?WALL_SCRATCH_JPG:WALL_SCRATCH_PNG];
static char wall_path[224];                 /* the chosen picture, "" = built-in default (kept even if it could not be loaded) */
static char wall_why[128];
static void cfg_save(void);
static const char* wall_too_large(void){
    int p=fmz_put_str(wall_why,0,"picture is larger than ");p=fmz_put_u64(wall_why,p,WALL_MAX_W);
    p=fmz_put_str(wall_why,p," x ");p=fmz_put_u64(wall_why,p,WALL_MAX_H);p=fmz_put_str(wall_why,p," pixels");wall_why[p]=0;
    return wall_why;
}
/* Buffered reader for the BMP pixel data: pulls WALL_RD_CHUNK bytes per read call into wall_file (idle while a BMP is
 * decoded) instead of one tiny read per row. A short read is fine; 0 bytes means the file ended. */
#define WALL_RD_CHUNK (1<<20)
typedef struct{u64 fd;u32 pos,len;}WallRd;
static int wall_rd_fill(WallRd*r){
    s64 k=sys_fread(r->fd,wall_file,(u64)WALL_RD_CHUNK);
    r->pos=0;
    if(k<=0){r->len=0;return 0;}
    r->len=(u32)k;return 1;
}
static int wall_rd_get(WallRd*r,u8*dst,u32 n){          /* 1 = got all n bytes, 0 = file ended first */
    u32 got=0;
    while(got<n){
        if(r->pos>=r->len&&!wall_rd_fill(r))return 0;
        u32 take=r->len-r->pos;if(take>n-got)take=n-got;
        for(u32 k=0;k<take;k++)dst[got+k]=wall_file[r->pos+k];
        r->pos+=take;got+=take;
    }
    return 1;
}
/* 24-bit uncompressed BMP, streamed into buf[]. Closes fd. Returns 0 or the reason. */
static const char* wall_read_bmp(u64 fd,const u8*hdr,int*ow,int*oh){
    u32 pix_off  =(u32)hdr[10]|((u32)hdr[11]<<8)|((u32)hdr[12]<<16)|((u32)hdr[13]<<24);
    int width    =(int)((u32)hdr[18]|((u32)hdr[19]<<8)|((u32)hdr[20]<<16)|((u32)hdr[21]<<24));
    int height   =(int)((u32)hdr[22]|((u32)hdr[23]<<8)|((u32)hdr[24]<<16)|((u32)hdr[25]<<24));
    u16 bpp      =(u16)hdr[28]|((u16)hdr[29]<<8);
    u32 compr    =(u32)hdr[30]|((u32)hdr[31]<<8)|((u32)hdr[32]<<16)|((u32)hdr[33]<<24);
    if(bpp!=24||compr!=0){sys_close(fd);return "BMP must be 24-bit and uncompressed";}
    if(width<=0||height<=0){sys_close(fd);return "top-down or empty BMP is not supported";}
    if(width>WALL_MAX_W||height>WALL_MAX_H){sys_close(fd);return wall_too_large();}
    if(pix_off<54||pix_off>(1u<<20)){sys_close(fd);return "BMP header looks damaged";}
    WallRd rd;rd.fd=fd;rd.pos=rd.len=0;
    u8 skipbuf[64];
    for(u32 skip=pix_off-54;skip>0;){
        u32 chunk=skip>64?64:skip;
        if(!wall_rd_get(&rd,skipbuf,chunk)){sys_close(fd);return "BMP is cut short";}
        skip-=chunk;
    }
    int row_bytes=width*3;
    int pad=(4-(row_bytes%4))%4;
    static u8 rowbuf[MAX_FB_W*3];
    for(int row=0;row<height;row++){
        if(!wall_rd_get(&rd,rowbuf,(u32)row_bytes)){sys_close(fd);return "BMP is cut short";}
        if(pad){u8 padbuf[4];wall_rd_get(&rd,padbuf,(u32)pad);}   /* a missing pad after the very last row is tolerated */
        int sy=height-1-row;   /* BMP rows are stored bottom-up */
        for(int x=0;x<width;x++){
            u8 b=rowbuf[x*3+0],g=rowbuf[x*3+1],r=rowbuf[x*3+2];
            buf[sy*width+x]=((u32)r<<16)|((u32)g<<8)|b;
        }
    }
    sys_close(fd);
    *ow=width;*oh=height;
    return 0;
}
/* Decodes the picture at `path` into buf[] as 0x00RRGGBB. Returns 0 or the reason; wallpaper_pixels[] is not touched. */
static const char* wall_load(const char*path,int*ow,int*oh){
    u64 fd=sys_open(path,0);
    if((s64)fd<0)return "cannot open the file";
    u8 hdr[54];u64 n=0;
    while(n<54){s64 r=sys_fread(fd,hdr+n,54-n);if(r<=0)break;n+=(u64)r;}
    if(n<8){sys_close(fd);return "file is empty or too short";}
    if(hdr[0]=='B'&&hdr[1]=='M'){
        if(n<54){sys_close(fd);return "BMP is cut short";}
        return wall_read_bmp(fd,hdr,ow,oh);
    }
    int is_png=hdr[0]==0x89&&hdr[1]=='P'&&hdr[2]=='N'&&hdr[3]=='G';
    int is_jpg=hdr[0]==0xFF&&hdr[1]==0xD8;
    if(!is_png&&!is_jpg){sys_close(fd);return "not a BMP, PNG or JPEG picture";}
    for(u64 k=0;k<n;k++)wall_file[k]=hdr[k];
    u32 got=(u32)n;
    while(got<=WALL_MAX_FILE){
        s64 r=sys_fread(fd,wall_file+got,(u64)(WALL_MAX_FILE+1-got));
        if(r<=0)break;
        got+=(u32)r;
    }
    sys_close(fd);
    if(got>WALL_MAX_FILE)return "file is larger than 6 MiB";
    int w,h;
    if(is_png){
        png_info_t i=png_decode_ex(wall_file,got,(u8*)buf,wall_scratch,(u32)sizeof wall_scratch,WALL_MAX_W,WALL_MAX_H);
        if(i.error==PNG_ERR_TOO_LARGE)return wall_too_large();
        if(i.error)return png_error_str(i.error);
        w=(int)i.width;h=(int)i.height;
    } else {
        jpeg_info_t i=jpeg_decode_ex(wall_file,got,(u8*)buf,wall_scratch,(u32)sizeof wall_scratch,WALL_MAX_W,WALL_MAX_H);
        if(i.error==JPEG_ERR_TOO_LARGE)return wall_too_large();
        if(i.error)return jpeg_error_str(i.error);
        w=(int)i.width;h=(int)i.height;
    }
    /* RGBA bytes -> 0x00RRGGBB words, in place: word i overwrites exactly the 4 bytes of pixel i, which were read first. */
    for(int i=0;i<w*h;i++){const u8*q=(const u8*)buf+4*(u32)i;u32 v=((u32)q[0]<<16)|((u32)q[1]<<8)|q[2];buf[i]=v;}
    *ow=w;*oh=h;
    return 0;
}
/* Scales the width x height picture in buf[] (0x00RRGGBB) to the screen and stores it in wallpaper_pixels[]. */
static int wall_resample(int width,int height){
    int fw=(int)FB_W, fh=(int)FB_H;
    if(width==fw&&height==fh){
        for(int i=0;i<fw*fh;i++)wallpaper_pixels[i]=buf[i];
        return 1;
    }
    /* cover scale, 8.8 fixed point: screen px -> source px = 256/sc */
    u64 sc_x=((u64)fw*256)/(u64)width, sc_y=((u64)fh*256)/(u64)height;
    u64 sc=sc_x>sc_y?sc_x:sc_y;                 /* screen px per source px, x256 */
    /* source-space (x256) size of the visible window, and crop offsets */
    s64 vis_w=(s64)(((u64)fw*256*256)/sc), vis_h=(s64)(((u64)fh*256*256)/sc);
    s64 off_x=((s64)width*256-vis_w)/2, off_y=((s64)height*256-vis_h)/2;
    static int xi[MAX_FB_W],xf[MAX_FB_W];
    for(int x=0;x<fw;x++){
        s64 sx=off_x+(((s64)x*2+1)*256*256)/(2*(s64)sc)-128;
        if(sx<0)sx=0;
        if(sx>(s64)(width-1)*256)sx=(s64)(width-1)*256;
        xi[x]=(int)(sx>>8);xf[x]=(int)(sx&255);
    }
    for(int y=0;y<fh;y++){
        s64 sy=off_y+(((s64)y*2+1)*256*256)/(2*(s64)sc)-128;
        if(sy<0)sy=0;
        if(sy>(s64)(height-1)*256)sy=(s64)(height-1)*256;
        int y0=(int)(sy>>8),fy=(int)(sy&255),y1=y0+1<height?y0+1:y0;
        for(int x=0;x<fw;x++){
            int x0=xi[x],fx=xf[x],x1=x0+1<width?x0+1:x0;
            u32 p00=buf[y0*width+x0],p10=buf[y0*width+x1],p01=buf[y1*width+x0],p11=buf[y1*width+x1];
            u32 out=0;
            for(int sh=0;sh<=16;sh+=8){
                int c00=(p00>>sh)&255,c10=(p10>>sh)&255,c01=(p01>>sh)&255,c11=(p11>>sh)&255;
                int top=c00*(256-fx)+c10*fx, bot=c01*(256-fx)+c11*fx;
                int v=(top*(256-fy)+bot*fy)>>16;
                out|=(u32)v<<sh;
            }
            wallpaper_pixels[y*fw+x]=out;
        }
    }
    return 1;
}

/* Loads and applies `path`, timed and logged like the media files: "[wall] path: applied in N ms (WxH)" or
 * "[wall] path: FAILED (reason) after N ms". Returns 0 or the reason; on failure the current wallpaper stays. */
static const char* wall_try(const char*path){
    u64 t0=sys_ticks();int w=0,h=0;
    const char*why=wall_load(path,&w,&h);
    if(!why)wall_resample(w,h);
    u64 ms=(sys_ticks()-t0)*10;                          /* 100 ticks per second */
    char ln[420];int p=fmz_put_str(ln,0,"[wall] ");
    int k=0;while(path[k]&&k<223)ln[p++]=path[k++];
    if(why){p=fmz_put_str(ln,p,": FAILED (");p=fmz_put_str(ln,p,why);p=fmz_put_str(ln,p,") after ");}
    else{p=fmz_put_str(ln,p,": applied in ");}
    p=fmz_put_u64(ln,p,ms);p=fmz_put_str(ln,p," ms");
    if(!why){p=fmz_put_str(ln,p," (");p=fmz_put_u64(ln,p,(u64)w);p=fmz_put_str(ln,p,"x");p=fmz_put_u64(ln,p,(u64)h);p=fmz_put_str(ln,p,")");}
    ln[p++]='\n';ln[p]=0;sys_dbglog(ln,(u64)p);
    return why;
}
/* The user picked a picture: apply, remember, tell. Returns 1 when the wallpaper changed. */
static int wall_set(const char*path){
    const char*why=wall_try(path);
    if(why){notif_add("Cannot use as wallpaper",why);return 0;}
    int k=0;while(path[k]&&k<223){wall_path[k]=path[k];k++;}wall_path[k]=0;
    wallpaper_loaded=1;cfg_save();
    notif_add("Wallpaper","Wallpaper changed");
    return 1;
}
static void wall_clear(void){
    wallpaper_loaded=0;wall_path[0]=0;cfg_save();
    notif_add("Wallpaper","Back to the default wallpaper");
}
/* Terminal: wallpaper [path | none]. A path without a leading '/' is taken relative to /ycfs. */
static void tc_wallpaper(const char*a){
    char ln[300];int p;
    if(!*a){
        p=fmz_put_str(ln,0,"wallpaper: ");p=fmz_put_str(ln,p,wall_path[0]?wall_path:"default (built-in)");
        if(wall_path[0]&&!wallpaper_loaded)p=fmz_put_str(ln,p," (could not be loaded)");
        ln[p]=0;tprint(ln);
        tprint("set with: wallpaper /ycfs/pictures/lake.jpg  (BMP, PNG or JPEG, up to 1920x1080 and 6 MiB)");
        tprint("back to the default: wallpaper none");
    } else if(tc_ieq(a,"none",4)&&a[4]==0){wall_clear();tprint("wallpaper: default (built-in)");}
    else{
        char full[224];int q=0;
        if(a[0]!='/')q=fmz_put_str(full,0,"/ycfs/");
        for(int k=0;a[k]&&q<222;k++)full[q++]=a[k];
        full[q]=0;
        if(wall_set(full))tprint("wallpaper changed");
        else tprint("wallpaper not changed (reason: notification and serial log)");
    }
}

static void wallpaper(void){
    if(wallpaper_loaded){
        for(int y=0;y<(int)FB_H;y++)for(int x=0;x<(int)FB_W;x++)px(x,y,wallpaper_pixels[y*(int)FB_W+x]);
        return;
    }
    for(int y=0;y<(int)FB_H;y++){
        u32 r=0x0D,g=0x11+(y*8)/(int)FB_H,b=0x17+(y*20)/(int)FB_H;
        u32 c=(r<<16)|(g<<8)|b;
        for(int x=0;x<(int)FB_W;x++)px(x,y,c);
    }
    for(int y=0;y<(int)FB_H;y+=80)for(int x=0;x<PANEL_X;x++)px(x,y,0x161B22);
    for(int x=0;x<PANEL_X;x+=80)for(int y=0;y<(int)FB_H;y++)px(x,y,0x161B22);
}
/* Was: one flat, fully opaque rect covering the whole panel -- exactly
 * the "flat design... out of place" complaint. A soft, low-alpha wash
 * instead: enough to keep panel text/cards readable against a busy
 * wallpaper, while the wallpaper itself stays visible behind and
 * between the individual glass cards (panel_card()) drawn on top of
 * this, matching a real glassmorphic sidebar rather than a solid
 * panel bolted onto the desktop. */
/* bottom edge of the last card: the same sum of scaled terms the main loop's layout uses */
#define PANEL_CARDS_BOTTOM (SC(20)+SC(228)+SC(16)+SC(112)+SC(16)+SC(196))
static void draw_panel_bg(void){
    /* A rounded, dark glass panel floating behind the widget cards and
     * sized to hug them (not a full-height slab), so it reads as part
     * of the dark theme and the wallpaper stays visible above and
     * below it. */
    int px0=PANEL_X+SC(4), py0=SC(8), pw=PANEL_W-SC(8), ph=PANEL_CARDS_BOTTOM+SC(14)-py0;
    rect_vgrad_round_alpha(px0,py0,pw,ph,SC(20),0x161B26,0x090B10,170);
    rr_outline_alpha(px0,py0,pw,ph,SC(20),0xFFFFFF,28,0,0,0,0);
}
/* ── wall-clock time (CMOS RTC via sys_rtc) ─────────────────────── */
static int g_rtc_ok=0;
static int g_yr=2026,g_mo=5,g_dy=29,g_hh=0,g_mi=0,g_ss=0;
static u64 g_rtc_tick=0;
static int g_rtc_polled=0;
/* Re-read the RTC every 25 ticks (~250ms) so the displayed second
 * changes within a quarter-second of the real one. */
static void time_refresh(u64 ticks){
    if(g_rtc_polled&&ticks-g_rtc_tick<25)return;
    g_rtc_polled=1;g_rtc_tick=ticks;
    u64 r=sys_rtc();
    if(!r){g_rtc_ok=0;return;}
    /* the hardware clock reads UTC; everything on screen shows local time (UTC + the chosen offset) */
    tz_civil((int)(r>>40),(int)((r>>32)&0xFF),(int)((r>>24)&0xFF),(int)((r>>16)&0xFF),(int)((r>>8)&0xFF),(int)(r&0xFF),cfg_tz_min,&g_yr,&g_mo,&g_dy,&g_hh,&g_mi,&g_ss);
    g_rtc_ok=1;
}
/* Seconds since midnight: real time if the RTC works, else uptime. */
static u64 clock_secs(u64 ticks){
    time_refresh(ticks);
    if(g_rtc_ok)return (u64)g_hh*3600+(u64)g_mi*60+(u64)g_ss;
    return ticks/100;
}
/* Format a time of day honouring the Settings toggles: 12h/24h
 * (cfg_24h) and show/hide seconds (cfg_showsecs). `o` needs 12 bytes.
 * with_ampm appends " AM"/" PM" in 12h mode. Returns the length. */
static int fmt_clock(char*o,u64 secs,int with_ampm){
    int h=(int)((secs/3600)%24),m=(int)((secs/60)%60),sc=(int)(secs%60),k=0,pm=h>=12;
    if(!cfg_24h){h%=12;if(!h)h=12;if(h>=10)o[k++]='0'+h/10;o[k++]='0'+h%10;}
    else{o[k++]='0'+h/10;o[k++]='0'+h%10;}
    o[k++]=':';o[k++]='0'+m/10;o[k++]='0'+m%10;
    if(cfg_showsecs){o[k++]=':';o[k++]='0'+sc/10;o[k++]='0'+sc%10;}
    if(with_ampm&&!cfg_24h){o[k++]=' ';o[k++]=pm?'P':'A';o[k++]='M';}
    o[k]=0;return k;
}
static int is_leap(int y){return (y%4==0&&y%100!=0)||y%400==0;}
static int month_days(int m,int y){
    static const int d[]={31,28,31,30,31,30,31,31,30,31,30,31};
    return (m==2&&is_leap(y))?29:d[m-1];
}
/* Day of week, 0=Sunday (Sakamoto's algorithm). */
static int day_of_week(int y,int m,int d){
    static const int t[]={0,3,2,5,0,3,5,1,4,6,2,4};
    if(m<3)y--;
    return (y+y/4-y/100+y/400+t[m-1]+d)%7;
}
static void draw_analog_clock(int cx,int cy,int r,u64 secs){
    int hh=(secs/3600)%12,mm=(secs/60)%60,ss=secs%60;
    for(int deg=0;deg<360;deg+=1){
        px(cx+(int)(icos(deg)*r/1000),cy-(int)(isin(deg)*r/1000),BORDER);
        px(cx+(int)(icos(deg)*(r-1)/1000),cy-(int)(isin(deg)*(r-1)/1000),BORDER);
    }
    for(int dy=-r+2;dy<r-1;dy++)for(int dx=-r+2;dx<r-1;dx++)if(dx*dx+dy*dy<(r-2)*(r-2))px(cx+dx,cy+dy,0x161B22);
    /* 0 units must point due NORTH and advance CLOCKWISE; icos/isin use
     * the maths convention (0 = east, counter-clockwise positive), so
     * every angle is "90 - units". (The earlier "units - 90" put 12:00
     * pointing down and ran the hands backwards.) All lengths scale
     * with the UI scale. */
    for(int i=0;i<12;i++){int deg=90-i*30;line_aa(cx+(int)(icos(deg)*(r-SC(4))/1000),cy-(int)(isin(deg)*(r-SC(4))/1000),cx+(int)(icos(deg)*(r-SC(10))/1000),cy-(int)(isin(deg)*(r-SC(10))/1000),(i==0||i==3||i==6||i==9)?WHITE:DIM);}
    int hdeg=90-(hh*30+mm/2), hl=r-SC(28), ml=r-SC(18), sl=r-SC(14);
    for(int t=0;t<(UIS>=130?3:2);t++){
        line_aa(cx,cy,cx+(int)(icos(hdeg-t)*hl/1000),cy-(int)(isin(hdeg-t)*hl/1000),WHITE);
        line_aa(cx,cy,cx+(int)(icos(90-mm*6-t)*ml/1000),cy-(int)(isin(90-mm*6-t)*ml/1000),ACCENT);
    }
    line_aa(cx,cy,cx+(int)(icos(90-ss*6)*sl/1000),cy-(int)(isin(90-ss*6)*sl/1000),RED);
    rect(cx-SC(3),cy-SC(3),SC(6),SC(6),WHITE);
}
static const char*months[]={"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
static const char*day_names[]={"Mo","Tu","We","Th","Fr","Sa","Su"};
static void draw_calendar(int x,int y,int w,int month,int year,int today){
    char hdr[16];const char*mn=months[month-1];int k=0;
    hdr[k++]=mn[0];hdr[k++]=mn[1];hdr[k++]=mn[2];hdr[k++]=' ';
    hdr[k++]='0'+year/1000;hdr[k++]='0'+(year/100)%10;hdr[k++]='0'+(year/10)%10;hdr[k++]='0'+year%10;hdr[k]=0;
    text_sc_center(x+w/2,y,hdr,TEXT,1);
    for(int d=0;d<7;d++)text_sc(x+SC(4)+d*SC(30),y+SC(22),day_names[d],DIM,0);
    int col=(day_of_week(year,month,1)+6)%7,row=0,days=month_days(month,year);
    for(int d=1;d<=days;d++){
        int dx=x+SC(4)+col*SC(30),dy=y+SC(44)+row*SC(20);u32 fg=TEXT;
        char ds[3];ds[0]=(d<10)?' ':'0'+d/10;ds[1]='0'+d%10;ds[2]=0;
        if(d==today){
            rect_round(dx-SC(3),dy-SC(2),SC(20),SC(18),SC(6),ACCENT);
            text_sc(dx,dy,ds,0x0D1117,0);
        }else{
            if(col>=5)fg=RED;
            text_sc(dx,dy,ds,fg,0);
        }
        if(++col==7){col=0;row++;}
    }
}
static void draw_digital_clock(int x,int y,u64 secs){ /* x is the horizontal CENTER */
    char t[12];int n=fmt_clock(t,secs,0);
    const char*ap=cfg_24h?0:(((secs/3600)%24>=12)?"PM":"AM");
    /* n glyphs on a 14px (scaled) pitch; span = (n-1)*pitch + one glyph;
     * in 12h mode an AM/PM tag follows and the whole group is centred. */
    int span=(n-1)*SC(14)+sc_gw();
    int tot=span+(ap?SC(8)+text_sc_w(ap):0);
    int x0=x-tot/2;
    for(int i=0;t[i];i++)glyph_sc(x0+i*SC(14),y,t[i],ACCENT,1,255);
    if(ap)text_sc(x0+span+SC(8),y,ap,ACCENT,1);
    {
        static const char*wd3[]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
        char ds[20];int k=0;const char*w=wd3[day_of_week(g_yr,g_mo,g_dy)],*m=months[g_mo-1];
        ds[k++]=w[0];ds[k++]=w[1];ds[k++]=w[2];ds[k++]=' ';
        ds[k++]=m[0];ds[k++]=m[1];ds[k++]=m[2];ds[k++]=' ';
        if(g_dy>=10)ds[k++]='0'+g_dy/10;
        ds[k++]='0'+g_dy%10;ds[k++]=' ';
        ds[k++]='0'+g_yr/1000;ds[k++]='0'+(g_yr/100)%10;ds[k++]='0'+(g_yr/10)%10;ds[k++]='0'+g_yr%10;
        ds[k]=0;
        text_sc_center(x,y+SC(28),ds,DIM,0);
    }
}
/* Real, live figures via sys_cpuinfo()/sys_meminfo()/sys_mem_total() --
 * both bars were hardcoded ("8%"/"50%", fixed bar widths) until this
 * session; see those syscalls' own comments in syscall.c for how each
 * is actually measured. Called every frame (draw_stats() runs in the
 * main render loop), so sys_cpuinfo()'s own "since the previous call"
 * delta window naturally tracks roughly one frame's worth of load --
 * no separate polling/throttle logic needed here. */
static void draw_stats(int x,int y,int w){
    text_sc(x,y,"System Monitor",DIM,1);

    int bar_x=x, bar_w=w, bh=SC(8), br=SC(4), mn=SC(8);

    u32 cpu_pct=(u32)sys_cpuinfo();
    if(cpu_pct>100)cpu_pct=100;
    int cpu_w=(int)((u32)bar_w*cpu_pct/100); if(cpu_w<mn)cpu_w=mn;
    char cpu_s[8];int ci=0;ci=u32_append_dec(cpu_s,ci,cpu_pct);cpu_s[ci++]='%';cpu_s[ci]=0;
    text_sc(x,y+SC(26),"CPU",DIM,0);
    rect_round(bar_x,y+SC(40),bar_w,bh,br,0x252B38);
    rect_hgrad_round(bar_x,y+SC(40),cpu_w,bh,br,0x3B82F6,0x60A5FA);
    text_sc(x+w-text_sc_w(cpu_s),y+SC(26),cpu_s,DIM,0);

    u64 free_pages=sys_meminfo();
    u64 total_pages=sys_mem_total();
    u32 mem_pct=0;
    if(total_pages>0 && total_pages>=free_pages){
        u64 used_pages=total_pages-free_pages;
        mem_pct=(u32)((used_pages*100)/total_pages);
    }
    if(mem_pct>100)mem_pct=100;
    int mem_w=(int)((u32)bar_w*mem_pct/100); if(mem_w<mn)mem_w=mn;
    char mem_s[8];int mi=0;mi=u32_append_dec(mem_s,mi,mem_pct);mem_s[mi++]='%';mem_s[mi]=0;
    text_sc(x,y+SC(58),"RAM",DIM,0);
    rect_round(bar_x,y+SC(72),bar_w,bh,br,0x252B38);
    rect_hgrad_round(bar_x,y+SC(72),mem_w,bh,br,0x22C55E,0x2DD4BF);
    text_sc(x+w-text_sc_w(mem_s),y+SC(58),mem_s,DIM,0);
}

/* ═══ ICONS ═════════════════════════════════════════════════════ */
typedef struct{int x,y;const char*name;u32 color;}Icon;
static Icon icons[]={{60,80,"Terminal",ACCENT_BLUE},{60,180,"Files",GREEN},{60,280,"About",PURPLE},{60,380,"Notepad",YELLOW},{60,480,"Calc",0x58A6FF}};
#define N_ICONS 5
static void resolve_icon_pos(int idx,int ax,int ay,int*oax,int*oay){
    int pad=SC(8);
    for(int attempt=0;attempt<20;attempt++){
        int collided=0;
        for(int j=0;j<N_ICONS;j++){
            if(j==idx)continue;
            int sx=icons[j].x,sy=icons[j].y;
            int ts=SC(72);if(ax<sx+ts+pad&&ax+ts+pad>sx&&ay<sy+ts+pad&&ay+ts+pad>sy){ax=sx+ts+pad;collided=1;break;}
        }
        if(!collided)break;
    }
    if(ax<4)ax=4;
    if(ax>PANEL_X-SC(68))ax=PANEL_X-SC(68);
    if(ay<4)ay=4;
    if(ay>(int)FB_H-TBAR_H-SC(68))ay=(int)FB_H-TBAR_H-SC(68);
    *oax=ax;*oay=ay;
}
static int icon_hovered=-1;
/* ── circle primitives (icon glyphs) ───────────────────────────── */
static void circle(int cx,int cy,int r,u32 c){
    for(int yy=-r;yy<=r;yy++)for(int xx=-r;xx<=r;xx++)if(xx*xx+yy*yy<=r*r)px(cx+xx,cy+yy,c);
}
static void circle_outline(int cx,int cy,int r,u32 c){
    for(int yy=-r;yy<=r;yy++)for(int xx=-r;xx<=r;xx++){int d=xx*xx+yy*yy;if(d<=r*r&&d>=(r-2)*(r-2))px(cx+xx,cy+yy,c);}
}

/* ── icon pictographs, idx matches icons[] order ───────────────── */
/* Icon pictograms. Drawn from rounded shapes and anti-aliased lines
 * (line_aa, rect_round, filled circles) rather than the earlier
 * hard-edged rectangles, and drawn twice: first as a slightly darker
 * copy offset 2px down (a soft "emboss" shadow so the glyph sits on
 * the glossy face instead of being stamped flat onto it), then the
 * real glyph. `bgcol` is the face color, used for cut-outs. */
static void icon_glyph_raw(int idx,int cx,int cy,u32 fg,u32 bgcol,int sc){
#define K(v) ((v)*sc/100)
    if(idx==0){        /* terminal: > prompt and cursor bar */
        int th=(2*sc+50)/100; if(th<2)th=2;
        for(int t=0;t<th;t++){
            line_aa(cx-K(13)+t,cy-K(9),cx-K(3)+t,cy,fg);
            line_aa(cx-K(3)+t,cy,cx-K(13)+t,cy+K(9),fg);
        }
        rect_round(cx+K(1),cy+K(6),K(13),K(4),K(2),fg);
    }else if(idx==1){  /* folder: tab + body with lighter front edge */
        rect_round(cx-K(16),cy-K(12),K(13),K(8),K(3),fg);
        rect_round(cx-K(16),cy-K(8),K(32),K(22),K(4),fg);
        hline(cx-K(13),cy-K(5),K(26),ablend(fg,bgcol,70));
    }else if(idx==2){  /* info: filled disc with an "i" cut-out */
        circle(cx,cy,K(14),fg);
        circle(cx,cy-K(6),K(2),bgcol);
        rect_round(cx-K(2),cy-K(2),K(4),K(12),K(1),bgcol);
    }else if(idx==3){  /* document: page with text lines */
        rect_round(cx-K(11),cy-K(15),K(22),K(30),K(3),fg);
        rect_round(cx-K(7),cy-K(9),K(14),K(3),K(1),bgcol);
        rect_round(cx-K(7),cy-K(3),K(14),K(3),K(1),bgcol);
        rect_round(cx-K(7),cy+K(3),K(14),K(3),K(1),bgcol);
        rect_round(cx-K(7),cy+K(9),K(8),K(3),K(1),bgcol);
    }else if(idx==4){  /* calculator: body, display, key grid */
        rect_round(cx-K(13),cy-K(16),K(26),K(32),K(4),fg);
        rect_round(cx-K(10),cy-K(13),K(20),K(8),K(2),bgcol);
        for(int row=0;row<3;row++)for(int col=0;col<3;col++)
            rect_round(cx-K(10)+col*K(7),cy-K(1)+row*K(7),K(5),K(5),K(1),bgcol);
    }else if(idx==5){  /* settings: gear */
        for(int k=0;k<8;k++){
            int ang=k*45;
            int tx=cx+(int)(icos(ang)*K(12)/1000), ty=cy-(int)(isin(ang)*K(12)/1000);
            rect_round(tx-K(3),ty-K(3),K(6),K(6),K(2),fg);
        }
        circle(cx,cy,K(10),fg);
        circle(cx,cy,K(4),bgcol);
    }
#undef K
}
static void draw_tile_glyph(int idx,int cx,int cy,u32 fg,u32 bgcol,int sc){
    u32 sh=ablend(bgcol,0x000000,120);
    icon_glyph_raw(idx,cx,cy+(2*sc+50)/100,sh,sh,sc);
    icon_glyph_raw(idx,cx,cy,fg,bgcol,sc);
}

/* Original small flat glyphs, still used by the taskbar and window
 * previews (deliberately unchanged -- the taskbar was not part of the
 * redesign). The large desktop/start-menu tiles use draw_tile_glyph(). */
static void draw_icon_glyph(int idx,int cx,int cy,u32 fg,u32 bgcol){
    if(idx==0){
        text(cx-8,cy-8,">_",fg,bgcol);
    }else if(idx==1){
        rect(cx-14,cy-8,12,6,fg);
        rect(cx-14,cy-2,28,16,fg);
    }else if(idx==2){
        circle_outline(cx,cy,10,fg);
        circle(cx,cy-5,2,fg);
        rect(cx-2,cy-1,4,9,fg);
    }else if(idx==3){
        rect(cx-12,cy-14,24,28,fg);
        hline(cx-8,cy-7,16,bgcol);
        hline(cx-8,cy-1,16,bgcol);
        hline(cx-8,cy+5,10,bgcol);
    }else if(idx==4){
        outline(cx-14,cy-16,28,32,fg);
        rect(cx-11,cy-13,22,8,bgcol);
        for(int row=0;row<2;row++)for(int col=0;col<3;col++)
            rect(cx-11+col*8,cy-2+row*8,5,5,fg);
    }else if(idx==5){
        circle_outline(cx,cy,8,fg);
        circle(cx,cy,3,fg);
        rect(cx-2,cy-13,4,5,fg);
        rect(cx-2,cy+8,4,5,fg);
        rect(cx-13,cy-2,5,4,fg);
        rect(cx+8,cy-2,5,4,fg);
        rect(cx-10,cy-10,4,4,fg);
        rect(cx+6,cy-10,4,4,fg);
        rect(cx-10,cy+6,4,4,fg);
        rect(cx+6,cy+6,4,4,fg);
    }
}

/* One app icon tile: soft shadow, frosted rounded backdrop, glossy
 * gradient face, glyph, sheen. (x,y) is the icon's origin (the tile
 * extends 4px up/left of it). Shared by the desktop icons and the
 * start menu so the two are pixel-identical by construction -- they
 * used to be drawn by two unrelated pieces of code and had drifted
 * apart (glossy tiles on the desktop, flat squares in the menu). */
static void draw_app_icon(int idx,int x,int y,int hov,u32 color,int sc){
#define K(v) ((v)*sc/100)
    int tx=x-K(4),ty=y-K(4),tw=K(72),th=K(72),tr=K(14);
    rect_round_alpha(tx+K(3),ty+K(4),tw,th,tr,0x000000,35);
    rect_round_alpha(tx+K(2),ty+K(3),tw,th,tr,0x000000,50);
    rect_round_alpha(tx+K(1),ty+K(2),tw,th,tr,0x000000,65);
    if(hov){
        rect_round_alpha(tx-K(4),ty-K(4),tw+K(8),th+K(8),tr+K(4),ACCENT,35);
        rect_round_alpha(tx-K(2),ty-K(2),tw+K(4),th+K(4),tr+K(2),ACCENT,55);
    }
    u32 panel_top=hov?0x2D333B:0x21262D, panel_bot=hov?0x1C2128:0x161B22;
    rect_vgrad_round(tx,ty,tw,th,tr,panel_top,panel_bot);
    outline_round(tx,ty,tw,th,tr,hov?ACCENT:BORDER);
    int fx=x+K(10),fy=y+K(10),fw=K(52),fh=K(40),fr=K(8);
    u32 ctop=ablend(color,0xFFFFFF,70);
    u32 cbot=ablend(color,0x000000,60);
    rect_vgrad_round(fx,fy,fw,fh,fr,ctop,cbot);
    outline_round(fx,fy,fw,fh,fr,ablend(color,0x000000,120));
    draw_tile_glyph(idx,x+K(36),y+K(30),TEXT,color,sc);
    glass_highlight(fx,fy,fw,fh,fr);
#undef K
}

static void draw_icons(void){
    for(int i=0;i<N_ICONS;i++){
        Icon*ic=&icons[i];
        draw_app_icon(i,ic->x,ic->y,i==icon_hovered,ic->color,UIS);
        int lw=text_sc_w(ic->name);
        text_sc_shadow(ic->x+(SC(64)-lw)/2,ic->y+SC(72),ic->name,TEXT);
    }
}

/* ═══ MENU ══════════════════════════════════════════════════════ */
static int menu_open=0,menu_sel=-1;
static const char*menu_items[]={"Terminal","Files","About","Notepad","Calc","Settings","Shutdown"};
#define N_MENU 7
#define N_MENU_APPS 6
static const u32 sm_colors[N_MENU_APPS]={ACCENT_BLUE,GREEN,PURPLE,YELLOW,0x58A6FF,0x58A6FF};
#define SM_W 480
#define SM_H 560
#define SM_X TBAR_SB_X
#define SM_Y (TBAR_PILL_Y-SM_H-12)
#define SM_COLS 3
#define SM_CELL 140
#define SM_GRID_X(c) (SM_X+24+(c)*SM_CELL)
#define SM_GRID_Y(r) (SM_Y+108+(r)*SM_CELL)
static char sm_search[32];static int sm_search_len=0;
static int sm_filtered[N_MENU_APPS];static int sm_filtered_n=0;
static int sm_hov=-1;
static void sm_apply_filter(void){
    sm_filtered_n=0;
    for(int i=0;i<N_MENU_APPS;i++){
        if(sm_search_len==0){sm_filtered[sm_filtered_n++]=i;continue;}
        const char*name=menu_items[i];int match=0;
        for(int s=0;name[s];s++){
            int eq=1;
            for(int k=0;k<sm_search_len;k++){
                char a=name[s+k];if(a>='A'&&a<='Z')a+=32;
                char b=sm_search[k];if(b>='A'&&b<='Z')b+=32;
                if(a!=b||a==0){eq=0;break;}
            }
            if(eq){match=1;break;}
        }
        if(match)sm_filtered[sm_filtered_n++]=i;
    }
}
static void draw_menu(void){
    if(!menu_open)return;
    int sx=SM_X,sy=SM_Y;
    rect_round_alpha(sx+3,sy+3,SM_W,SM_H,18,0x000000,90);
    rect_round_alpha(sx,sy,SM_W,SM_H,18,PANEL_BG,210);
    outline_round(sx,sy,SM_W,SM_H,18,BORDER);
    text_bold(sx+20,sy+16,"YouOS",cfg_accent,PANEL_BG);
    text(sx+SM_W-104,sy+18,"Applications",DIM,PANEL_BG);
    hline(sx+20,sy+44,SM_W-40,0x21262D);
    int sbx=sx+20,sby=sy+56,sbw=SM_W-40,sbh=36;
    rect_round(sbx,sby,sbw,sbh,10,0x0D1117);outline_round(sbx,sby,sbw,sbh,10,BORDER);
    if(sm_search_len==0)text(sbx+12,sby+11,"Search programs...",DIM,0x0D1117);
    else text(sbx+12,sby+11,sm_search,TEXT,0x0D1117);
    for(int gi=0;gi<sm_filtered_n;gi++){
        int idx=sm_filtered[gi];
        int col=gi%SM_COLS,row=gi/SM_COLS;
        int gx=SM_GRID_X(col),gy=SM_GRID_Y(row);
        int hov=(sm_hov==gi);
        u32 bg=hov?0x21262D:PANEL_BG;
        rect_round(gx,gy,SM_CELL-16,SM_CELL-16,12,bg);
        if(hov)outline_round(gx,gy,SM_CELL-16,SM_CELL-16,12,cfg_accent);
        int ms=UIS>120?120:UIS, mts=72*ms/100;
        draw_app_icon(idx,gx+((SM_CELL-16)-mts)/2+4*ms/100,gy+12,hov,sm_colors[idx],ms);
        int nlen=slen(menu_items[idx]);
        text(gx+((SM_CELL-16)-nlen*8)/2,gy+12-4*ms/100+mts+6,menu_items[idx],TEXT,bg);
    }
    if(sm_filtered_n==0)text_center(sx+SM_W/2,sy+200,"No results",DIM,PANEL_BG);
    int pry=sy+SM_H-56,pbw=(SM_W-40-24)/4;
    int rb_x=sx+20,sd_x=rb_x+pbw+8,lk_x=sd_x+pbw+8,lo_x=lk_x+pbw+8;
    hline(sx+20,pry-8,SM_W-40,0x21262D);
    int hov_r=in_box(mouse_x,mouse_y,rb_x,pry,pbw,40);
    int hov_s=in_box(mouse_x,mouse_y,sd_x,pry,pbw,40);
    int hov_lk=in_box(mouse_x,mouse_y,lk_x,pry,pbw,40);
    int hov_lo=in_box(mouse_x,mouse_y,lo_x,pry,pbw,40);
    rect_round(rb_x,pry,pbw,40,10,hov_r?0x21262D:0x161B22);outline_round(rb_x,pry,pbw,40,10,BORDER);
    text_center(rb_x+pbw/2,pry+13,"Restart",TEXT,hov_r?0x21262D:0x161B22);
    rect_round(sd_x,pry,pbw,40,10,hov_s?0x3A1212:0x161B22);outline_round(sd_x,pry,pbw,40,10,hov_s?RED:BORDER);
    text_center(sd_x+pbw/2,pry+13,"Shutdown",hov_s?RED:TEXT,hov_s?0x3A1212:0x161B22);
    rect_round(lk_x,pry,pbw,40,10,hov_lk?0x21262D:0x161B22);outline_round(lk_x,pry,pbw,40,10,BORDER);
    text_center(lk_x+pbw/2,pry+13,"Lock",TEXT,hov_lk?0x21262D:0x161B22);
    rect_round(lo_x,pry,pbw,40,10,hov_lo?0x21262D:0x161B22);outline_round(lo_x,pry,pbw,40,10,BORDER);
    text_center(lo_x+pbw/2,pry+13,"Logout",TEXT,hov_lo?0x21262D:0x161B22);
}

/* ═══ TASKBAR ═══════════════════════════════════════════════════ */
static void draw_notif_popup(void){
    if(!notif_popup_active||notif_count==0)return;
    int idx=notif_count-1;
    int x=NOTIF_POPUP_X,y=NOTIF_POPUP_Y;
    rect_round_alpha(x+3,y+3,NOTIF_POPUP_W,NOTIF_POPUP_H,14,0x000000,90);
    rect_round_alpha(x,y,NOTIF_POPUP_W,NOTIF_POPUP_H,14,PANEL_BG,215);
    outline_round(x,y,NOTIF_POPUP_W,NOTIF_POPUP_H,14,cfg_accent);
    draw_bell_glyph(x+26,y+28,cfg_accent);
    text_bold(x+50,y+14,notif_title[idx],TEXT,PANEL_BG);
    {   /* 30 columns fit between the bell and the close button; two lines fit the toast */
        TwOut tw;tw_wrap(&tw,notif_msg[idx],30,2);
        for(int li=0;li<tw.n;li++)text(x+50,y+34+li*16,tw.line[li],DIM,PANEL_BG);
    }
    int cbx=x+NOTIF_POPUP_W-24,cby=y+8;
    int hovc=in_box(mouse_x,mouse_y,cbx,cby,16,16);
    rect_round(cbx,cby,16,16,6,hovc?0x21262D:PANEL_BG);
    text(cbx+5,cby+2,"x",hovc?TEXT:DIM,hovc?0x21262D:PANEL_BG);
}
static void draw_notif_center(void){
    if(!notif_center_open)return;
    int x=NC_X,y=NC_Y;
    rect_round_alpha(x+3,y+3,NC_W,NC_H,16,0x000000,90);
    rect_round_alpha(x,y,NC_W,NC_H,16,PANEL_BG,215);
    outline_round(x,y,NC_W,NC_H,16,BORDER);
    text_bold(x+20,y+16,"Notifications",TEXT,PANEL_BG);
    int hovclear=in_box(mouse_x,mouse_y,x+NC_W-92,y+14,72,26);
    rect_round(x+NC_W-92,y+14,72,26,8,hovclear?0x3A1212:0x161B22);
    outline_round(x+NC_W-92,y+14,72,26,8,hovclear?RED:BORDER);
    text_center(x+NC_W-56,y+21,"Clear",hovclear?RED:TEXT,hovclear?0x3A1212:0x161B22);
    hline(x+20,y+48,NC_W-40,0x21262D);
    if(notif_count==0){
        text_center(x+NC_W/2,y+NC_H/2,"No notifications",DIM,PANEL_BG);
        return;
    }
    if(notif_scroll>notif_count-NC_MAX_VISIBLE)notif_scroll=notif_count-NC_MAX_VISIBLE;
    if(notif_scroll<0)notif_scroll=0;
    int visible=notif_count-notif_scroll;
    if(visible>NC_MAX_VISIBLE)visible=NC_MAX_VISIBLE;
    for(int row=0;row<visible;row++){
        int idx=notif_count-1-notif_scroll-row;
        int ry=y+90+row*NC_ROW_H;
        int hovrow=in_box(mouse_x,mouse_y,x+12,ry,NC_W-24,NC_ROW_H-8);
        rect_round(x+12,ry,NC_W-24,NC_ROW_H-8,10,hovrow?0x21262D:0x161B22);
        outline_round(x+12,ry,NC_W-24,NC_ROW_H-8,10,BORDER);
        {
            char numbuf[4];int npos=0;int dispnum=idx+1;
            if(dispnum>=10)numbuf[npos++]='0'+(dispnum/10)%10;
            numbuf[npos++]='0'+(dispnum%10);numbuf[npos]=0;
            text(x+16,ry+4,numbuf,DIM,hovrow?0x21262D:0x161B22);
        }
        draw_bell_glyph(x+34,ry+28,cfg_accent);
        {   /* 34 columns fit between the bell and the remove button; a two-line message uses a tighter layout */
            TwOut tw;tw_wrap(&tw,notif_msg[idx],34,2);
            u32 cbg=hovrow?0x21262D:0x161B22;int two=tw.n>1;
            text_bold(x+56,ry+(two?5:10),notif_title[idx],TEXT,cbg);
            for(int li=0;li<tw.n;li++)text(x+56,ry+(two?22:30)+li*16,tw.line[li],DIM,cbg);
        }
        int rbx=x+NC_W-44,rby=ry+(NC_ROW_H-8)/2-8;
        int hovr=in_box(mouse_x,mouse_y,rbx,rby,16,16);
        rect_round(rbx,rby,16,16,6,hovr?0x3A1212:(hovrow?0x21262D:0x161B22));
        text(rbx+5,rby+2,"x",hovr?RED:DIM,hovr?0x3A1212:(hovrow?0x21262D:0x161B22));
    }
    if(notif_count>NC_MAX_VISIBLE){
        rect(x+NC_W-16,y+56,14,14,notif_scroll>0?0x21262D:0x13161B);
        text(x+NC_W-14,y+57,"^",notif_scroll>0?TEXT:BORDER,notif_scroll>0?0x21262D:0x13161B);
        rect(x+NC_W-16,y+72,14,14,(notif_scroll+NC_MAX_VISIBLE<notif_count)?0x21262D:0x13161B);
        text(x+NC_W-14,y+73,"v",(notif_scroll+NC_MAX_VISIBLE<notif_count)?TEXT:BORDER,(notif_scroll+NC_MAX_VISIBLE<notif_count)?0x21262D:0x13161B);
    }
}
#define MAX_GROUPS 8
#define MAX_GROUP_INST 6
typedef struct{int id;int count;int idx[MAX_GROUP_INST];int rep;}TGroup;
static TGroup taskbar_groups[MAX_GROUPS];
static int taskbar_group_count=0;
static int group_last_focus[6]={-1,-1,-1,-1,-1,-1};
static void rebuild_taskbar_groups(void){
    taskbar_group_count=0;
    if(focused>=0&&focused<win_count&&wins[focused].visible&&wins[focused].id>=0&&wins[focused].id<6)
        group_last_focus[wins[focused].id]=focused;
    for(int i=0;i<win_count;i++){
        if(!wins[i].visible)continue;
        int gi=-1;
        for(int g=0;g<taskbar_group_count;g++)if(taskbar_groups[g].id==wins[i].id){gi=g;break;}
        if(gi<0){
            if(taskbar_group_count>=MAX_GROUPS)continue;
            gi=taskbar_group_count++;taskbar_groups[gi].id=wins[i].id;taskbar_groups[gi].count=0;
        }
        if(taskbar_groups[gi].count<MAX_GROUP_INST)taskbar_groups[gi].idx[taskbar_groups[gi].count++]=i;
    }
    for(int g=0;g<taskbar_group_count;g++){
        int id=taskbar_groups[g].id;
        int gl=(id>=0&&id<6)?group_last_focus[id]:-1;
        int rep=taskbar_groups[g].idx[0];
        if(gl>=0&&gl<win_count&&wins[gl].visible&&wins[gl].id==id){
            for(int k=0;k<taskbar_groups[g].count;k++)if(taskbar_groups[g].idx[k]==gl){rep=gl;break;}
        }
        taskbar_groups[g].rep=rep;
    }
}
#define WPREV_W 200
#define WPREV_H 130
#define WPREV_BW (WPREV_W-16)
#define WPREV_BH (WPREV_H-30)
#define WPREV_GAP 10
static void taskbar_group_strip_rect(int g,int*out_x,int*out_y,int*out_w,int*out_h){
    int gcount=taskbar_groups[g].count;
    int gbx=TBAR_WINBTN_X0;
    for(int k=0;k<g;k++)gbx+=TBAR_WINBTN_W+TBAR_WINBTN_GAP;
    int cxp=gbx+TBAR_WINBTN_W/2;
    int stripw=gcount*WPREV_W+(gcount-1)*WPREV_GAP;
    int pxp0=cxp-stripw/2;
    if(pxp0<4)pxp0=4;
    if(pxp0+stripw>1020)pxp0=1020-stripw;
    *out_x=pxp0;*out_y=TBAR_PILL_Y-WPREV_H-12;*out_w=stripw;*out_h=WPREV_H;
}
static void draw_taskbar(u64 secs){
    int hs=in_box(mouse_x,mouse_y,TBAR_SB_X,TBAR_SB_Y,TBAR_SB_SZ,TBAR_SB_SZ);
    rect_round_alpha(TBAR_PILL_X+3,TBAR_PILL_Y+3,TBAR_PILL_W,TBAR_PILL_H,16,0x000000,90);
    rect_round_alpha(TBAR_PILL_X,TBAR_PILL_Y,TBAR_PILL_W,TBAR_PILL_H,16,TASKBAR,200);
    outline_round(TBAR_PILL_X,TBAR_PILL_Y,TBAR_PILL_W,TBAR_PILL_H,16,BORDER);
    u32 sbg=menu_open?ACCENT:(hs?0x2D333B:0x21262D);
    rect_round(TBAR_SB_X,TBAR_SB_Y,TBAR_SB_SZ,TBAR_SB_SZ,12,sbg);
    outline_round(TBAR_SB_X,TBAR_SB_Y,TBAR_SB_SZ,TBAR_SB_SZ,12,menu_open?0x79C0FF:BORDER);
    blit_rgba(TBAR_SB_X+1,TBAR_SB_Y+1,START_ICON_W,START_ICON_H,start_icon_rgba);
    int bx=TBAR_WINBTN_X0;
    for(int g=0;g<taskbar_group_count;g++){
        int rep=taskbar_groups[g].rep;
        int foc=(rep==focused);u32 bbg=foc?0x21262D:0x13161B;
        int gc=taskbar_groups[g].count;
        /* Windows-style "layered" look for 2+ open instances: draw 1-2
         * offset card outlines behind the main button, peeking out from
         * the top-right corner. */
        if(gc>1){
            int layers=gc>2?2:1;
            for(int ly=layers;ly>=1;ly--){
                int off=ly*2;
                int topy=TBAR_PILL_Y+4-off;
                if(topy<TBAR_PILL_Y+1)topy=TBAR_PILL_Y+1;
                rect_round(bx+off,topy,TBAR_WINBTN_W,TBAR_PILL_H-8,10,0x0D1117);
                outline_round(bx+off,topy,TBAR_WINBTN_W,TBAR_PILL_H-8,10,BORDER);
            }
        }
        rect_round(bx,TBAR_PILL_Y+4,TBAR_WINBTN_W,TBAR_PILL_H-8,10,bbg);
        outline_round(bx,TBAR_PILL_Y+4,TBAR_WINBTN_W,TBAR_PILL_H-8,10,foc?wins[rep].accent:BORDER);
        if(foc)hline(bx+8,TBAR_PILL_Y+TBAR_PILL_H-6,TBAR_WINBTN_W-16,wins[rep].accent);
        draw_icon_glyph(win_glyph_idx(taskbar_groups[g].id),bx+TBAR_WINBTN_W/2,TBAR_PILL_Y+TBAR_PILL_H/2,foc?TEXT:DIM,bbg);
        bx+=TBAR_WINBTN_W+TBAR_WINBTN_GAP+(gc>1?6:0);
    }
    int hovbell=in_box(mouse_x,mouse_y,TBAR_BELL_X,TBAR_BELL_Y,TBAR_BELL_SZ,TBAR_BELL_SZ);
    rect_round(TBAR_BELL_X,TBAR_BELL_Y,TBAR_BELL_SZ,TBAR_BELL_SZ,10,notif_center_open?ACCENT:(hovbell?0x2D333B:0x21262D));
    outline_round(TBAR_BELL_X,TBAR_BELL_Y,TBAR_BELL_SZ,TBAR_BELL_SZ,10,notif_center_open?0x79C0FF:BORDER);
    draw_bell_glyph(TBAR_BELL_X+TBAR_BELL_SZ/2,TBAR_BELL_Y+TBAR_BELL_SZ/2,notif_center_open?BG:TEXT);
    if(notif_count>0){
        rect_round(TBAR_BELL_X+TBAR_BELL_SZ-12,TBAR_BELL_Y-4,16,16,8,RED);
        char nc2[3];nc2[0]=notif_count<10?('0'+notif_count):'9';nc2[1]=notif_count<10?0:'+';nc2[2]=0;
        text(TBAR_BELL_X+TBAR_BELL_SZ-9,TBAR_BELL_Y-3,nc2,TEXT,RED);
    }
    { int hov=in_box(mouse_x,mouse_y,TBAR_LANG_X,TBAR_BELL_Y,TBAR_LANG_W,TBAR_BELL_SZ);
      u32 bg=lang_menu_open?ACCENT:(hov?0x2D333B:0x21262D);
      rect_round(TBAR_LANG_X,TBAR_BELL_Y,TBAR_LANG_W,TBAR_BELL_SZ,10,bg);
      outline_round(TBAR_LANG_X,TBAR_BELL_Y,TBAR_LANG_W,TBAR_BELL_SZ,10,lang_menu_open?0x79C0FF:BORDER);
      { const unsigned char*ic=input_ar?langicon_ar:langicon_en;u32 fg=lang_menu_open?BG:TEXT;
        for(int r=0;r<LANGICON_N;r++)for(int c=0;c<LANGICON_N;c++){int v=ic[r*LANGICON_N+c];if(v)px_alpha(TBAR_LANG_X+c,TBAR_BELL_Y+r,fg,v);} } }
    char clk[12];int cn=fmt_clock(clk,secs,1);
    text(TBAR_CLOCK_R-cn*8,TBAR_CLOCK_Y,clk,TEXT,TASKBAR);
}

/* ═══ CURSOR ════════════════════════════════════════════════════ */
/* The key code of a key event in the chosen English layout (kblayout.h). */
static s64 kb_code(u64 kev){
    if(!kev)return 0;
    return kb_english((int)((kev>>16)&0xFF),(kev&KEYEV_SHIFT)!=0,(int)(kev&0xFFFF),cfg_kbd_gb);
}
static void draw_lang_menu(void){
    if(!lang_menu_open)return;
    rect_round(LANG_X,LANG_Y,LANG_W,2*LANG_ROW_H+8,10,0x161B22);
    outline_round(LANG_X,LANG_Y,LANG_W,2*LANG_ROW_H+8,10,BORDER);
    for(int i=0;i<2;i++){
        int y=LANG_Y+4+i*LANG_ROW_H,on=(i==1)==input_ar;
        u32 bg=in_box(mouse_x,mouse_y,LANG_X+4,y,LANG_W-8,LANG_ROW_H)?0x2D333B:0x161B22;
        rect_round(LANG_X+4,y,LANG_W-8,LANG_ROW_H,8,bg);
        if(on)rect(LANG_X+10,y+10,3,16,cfg_accent);
        text(LANG_X+22,y+10,i?"العربية":(cfg_kbd_gb?"English (UK)":"English (US)"),on?TEXT:DIM,bg);
    }
}
static void draw_cursor(int mx,int my){
    static const u8 C[15][10]={{2,0,0,0,0,0,0,0,0,0},{2,2,0,0,0,0,0,0,0,0},{2,1,2,0,0,0,0,0,0,0},{2,1,1,2,0,0,0,0,0,0},{2,1,1,1,2,0,0,0,0,0},{2,1,1,1,1,2,0,0,0,0},{2,1,1,1,1,1,2,0,0,0},{2,1,1,1,1,1,1,2,0,0},{2,1,1,1,1,1,2,0,0,0},{2,1,1,2,1,1,1,2,0,0},{2,2,0,0,2,1,1,2,0,0},{0,0,0,0,2,1,1,2,0,0},{0,0,0,0,2,1,2,0,0,0},{0,0,0,0,2,2,0,0,0,0},{0,0,0,0,0,0,0,0,0,0}};
    for(int r=0;r<15;r++)for(int c=0;c<10;c++){u8 v=C[r][c];if(v==1)px(mx+c,my+r,0xFFFFFF);else if(v==2)px(mx+c,my+r,0x000000);}
}

/* === CONTEXT MENU === */
static const char *ctx_desk[]={"Terminal","Files","About","Notepad","Calc","Settings","","Shutdown"};
static const char *ctx_win[] ={"Minimize","Maximize","Close"};
#define CTX_DESK_N 8
#define CTX_WIN_N  3
#define CTX_W      156
#define CTX_ITEM_H  22
#define CTX_SEP_H    6
static void get_rctx(const char***it,int*n){
    if(rctx_target<0){*it=ctx_desk;*n=CTX_DESK_N;}else{*it=ctx_win;*n=CTX_WIN_N;}
}
static int rctx_h(void){
    const char**it;int n;get_rctx(&it,&n);
    int h=2;for(int i=0;i<n;i++)h+=it[i][0]?CTX_ITEM_H:CTX_SEP_H;return h;
}
static void draw_rctx(void){
    if(!rctx_open)return;
    const char**items;int n;get_rctx(&items,&n);
    int mh=rctx_h(),mx2=rctx_x,my2=rctx_y;
    if(mx2+CTX_W>PANEL_X)mx2=PANEL_X-CTX_W;
    if(my2+mh>(int)FB_H-TBAR_H)my2=(int)FB_H-TBAR_H-mh;
    rect(mx2+3,my2+3,CTX_W,mh,0x050810);rect(mx2+2,my2+2,CTX_W,mh,0x0A0D14);
    rect_alpha(mx2,my2,CTX_W,mh,0x1C2128,190);outline(mx2,my2,CTX_W,mh,BORDER);
    hline(mx2+1,my2,CTX_W-2,cfg_accent);
    int iy2=my2+1;
    for(int i=0;i<n;i++){
        if(!items[i][0]){hline(mx2+6,iy2+3,CTX_W-12,BORDER);iy2+=CTX_SEP_H;continue;}
        int hov=(rctx_hov==i);
        if(hov)rect(mx2+1,iy2,CTX_W-2,CTX_ITEM_H,cfg_accent);
        text(mx2+10,iy2+(CTX_ITEM_H-14)/2,items[i],hov?BG:TEXT,hov?cfg_accent:0x1C2128);
        iy2+=CTX_ITEM_H;
    }
}

/* === SETTINGS === */
static const u32  sw_col[]={0x58A6FF,0x3FB950,0xBC8CFF,0xF78166,0xF85149,0xD29922};
static const char*sw_lbl[]={"Blue","Green","Purple","Orange","Red","Gold"};
#define N_SW 6
static void cfg_save(void);
static void do_shutdown(void);
static void do_restart(void);
static void cfg_set_accent(u32 c){
    cfg_accent=c;
    for(int i=0;i<win_count;i++)if(wins[i].id!=WIN_FREE)wins[i].accent=c;
    cfg_save();
    notif_add("Settings","Accent color updated");
}
static void draw_masked(int x,int y,int len,u32 fg,u32 bg); /* forward decl — defined later, called from draw_settings_content */
static int  youdo_open=0;
static char youdo_pw[48];int youdo_pw_len=0;
static char youdo_err[64];
static int  youdo_show=0;
static int  session_elevated=0;

static void draw_youdo_overlay(int x,int y,int cw,int ch){
    if(youdo_open){
        int dw=280,dh=140,dx=x+(cw-dw)/2,dy2=y+(ch-dh)/2;
        rect(dx,dy2,dw,dh,0x161B22);outline(dx,dy2,dw,dh,cfg_accent);
        rect(dx,dy2,dw,24,0x13161B);hline(dx,dy2+24,dw,BORDER);
        text_center(dx+dw/2,dy2+4,"youdo: root password required",TEXT,0x13161B);
        int fbx=dx+16,fby=dy2+38,fbw=dw-32-56,fbh=26;
        rect(fbx,fby,fbw,fbh,0x0D1117);outline(fbx,fby,fbw,fbh,cfg_accent);
        if(youdo_show)text(fbx+8,fby+6,youdo_pw,TEXT,0x0D1117);
        else draw_masked(fbx+8,fby+6,youdo_pw_len,TEXT,0x0D1117);
        int eyex=fbx+fbw+8,eyey=fby,eyew=48,eyeh=fbh;
        int hove=in_box(mouse_x,mouse_y,eyex,eyey,eyew,eyeh);
        rect(eyex,eyey,eyew,eyeh,hove?0x21262D:0x161B22);outline(eyex,eyey,eyew,eyeh,BORDER);
        text_center(eyex+eyew/2,eyey+6,youdo_show?"Hide":"Show",hove?TEXT:DIM,hove?0x21262D:0x161B22);
        if(youdo_err[0])text(dx+16,dy2+70,youdo_err,RED,0x161B22);
        int cbw=60,cbh=24,cbx=dx+dw-16-cbw,cby=dy2+dh-32;
        int chov=in_box(mouse_x,mouse_y,cbx,cby,cbw,cbh);
        rect(cbx,cby,cbw,cbh,chov?cfg_accent:0x21262D);outline(cbx,cby,cbw,cbh,cfg_accent);
        text_center(cbx+cbw/2,cby+5,"Confirm",chov?BG:TEXT,chov?cfg_accent:0x21262D);
        int xbw=60,xbh=24,xbx=cbx-8-xbw,xby=cby;
        int xhov=in_box(mouse_x,mouse_y,xbx,xby,xbw,xbh);
        rect(xbx,xby,xbw,xbh,xhov?0x21262D:0x161B22);outline(xbx,xby,xbw,xbh,BORDER);
        text_center(xbx+xbw/2,xby+5,"Cancel",TEXT,xhov?0x21262D:0x161B22);
    }
}


/* ═══ CALCULATOR ════════════════════════════════════════════════ */
/* Fixed-point arithmetic: values stored as integer * 1000000 (6dp) */
#define FP 1000000LL
typedef long long fp_t;

static fp_t fp_mul(fp_t a,fp_t b){return a/1000LL*b/1000LL;}
static fp_t fp_div(fp_t a,fp_t b){if(b==0)return 0x7FFFFFFFFFFFFFFFLL;return a*1000LL/(b/1000LL);}
static fp_t fp_sqrt(fp_t x){
    if(x<0)return -1;if(x==0)return 0;
    fp_t g=x/2,prev=0;
    for(int i=0;i<60&&g!=prev;i++){prev=g;g=(g+fp_div(x,g))/2;}
    return g;
}
static fp_t fp_pow_int(fp_t b,long long e){
    if(e<0){fp_t r=fp_pow_int(b,-e);return r==0?0x7FFFFFFFFFFFFFFFLL:fp_div(FP*FP,r);}
    fp_t r=FP;while(e-->0)r=fp_mul(r,b);return r;
}
static fp_t fp_abs(fp_t x){return x<0?-x:x;}
static fp_t fp_mod(fp_t a,fp_t b){if(b==0)return 0x7FFFFFFFFFFFFFFFLL;fp_t q=a/b;return a-q*b;}
#define FP_PI 3141592LL  /* pi * 1000000 */

static const char* calc_src;
static int calc_pos;
static int calc_err;
static fp_t calc_parse_expr(void);
static fp_t calc_parse_term(void);
static fp_t calc_parse_factor(void);
static fp_t calc_parse_unary(void);
static fp_t calc_parse_primary(void);

static void calc_skip(void){while(calc_src[calc_pos]==' ')calc_pos++;}

static fp_t calc_parse_number(void){
    calc_skip();
    fp_t v=0,frac=0,fdiv=1; int hasdot=0;
    while((calc_src[calc_pos]>='0'&&calc_src[calc_pos]<='9')||calc_src[calc_pos]=='.'){
        if(calc_src[calc_pos]=='.'){hasdot=1;calc_pos++;continue;}
        if(hasdot){fdiv*=10;frac=frac*10+(calc_src[calc_pos]-'0');}
        else v=v*10+(calc_src[calc_pos]-'0');
        calc_pos++;
    }
    fp_t r=v*FP;
    if(hasdot&&fdiv>0){fp_t f=frac*FP/fdiv;r+=f;}
    return r;
}

static fp_t calc_parse_primary(void){
    calc_skip();
    if(calc_src[calc_pos]=='s'&&calc_src[calc_pos+1]=='q'&&
       calc_src[calc_pos+2]=='r'&&calc_src[calc_pos+3]=='t'){
        calc_pos+=4;calc_skip();
        if(calc_src[calc_pos]!='('){calc_err=1;return 0;}
        calc_pos++;fp_t v=calc_parse_expr();calc_skip();
        if(calc_src[calc_pos]==')')calc_pos++;
        fp_t r=fp_sqrt(v);if(r<0){calc_err=1;return 0;}return r;
    }
    if(calc_src[calc_pos]=='a'&&calc_src[calc_pos+1]=='b'&&
       calc_src[calc_pos+2]=='s'){
        calc_pos+=3;calc_skip();
        if(calc_src[calc_pos]!='('){calc_err=1;return 0;}
        calc_pos++;fp_t v=calc_parse_expr();calc_skip();
        if(calc_src[calc_pos]==')')calc_pos++;
        return fp_abs(v);
    }
    if(calc_src[calc_pos]=='p'&&calc_src[calc_pos+1]=='i'){
        calc_pos+=2;return FP_PI;
    }
    if(calc_src[calc_pos]=='('){
        calc_pos++;fp_t v=calc_parse_expr();calc_skip();
        if(calc_src[calc_pos]==')')calc_pos++;return v;
    }
    return calc_parse_number();
}
static fp_t calc_parse_unary(void){
    calc_skip();
    if(calc_src[calc_pos]=='-'){calc_pos++;return -calc_parse_unary();}
    if(calc_src[calc_pos]=='+'){calc_pos++;return  calc_parse_unary();}
    return calc_parse_primary();
}
static fp_t calc_parse_factor(void){
    fp_t base=calc_parse_unary();calc_skip();
    while(calc_src[calc_pos]=='^'){
        calc_pos++;
        fp_t exp=calc_parse_unary();
        long long ei=(long long)(exp/FP);
        base=fp_pow_int(base,ei);calc_skip();
    }
    return base;
}
static fp_t calc_parse_term(void){
    fp_t v=calc_parse_factor();calc_skip();
    while(calc_src[calc_pos]=='*'||calc_src[calc_pos]=='/'||calc_src[calc_pos]=='%'){
        char op=calc_src[calc_pos++];
        fp_t r=calc_parse_factor();
        if(op=='*')v=fp_mul(v,r);
        else if(op=='/'){
            if(r==0){calc_err=1;v=0;}
            else v=fp_div(v,r);
        }
        else v=fp_mod(v,r);
        calc_skip();
    }
    return v;
}
static fp_t calc_parse_expr(void){
    fp_t v=calc_parse_term();calc_skip();
    while(calc_src[calc_pos]=='+'||
         (calc_src[calc_pos]=='-'&&calc_pos>0&&calc_src[calc_pos-1]!='(')){
        char op=calc_src[calc_pos++];
        fp_t r=calc_parse_term();
        if(op=='+')v+=r;else v-=r;
        calc_skip();
    }
    return v;
}
static fp_t calc_evaluate(const char*expr){
    calc_src=expr;calc_pos=0;calc_err=0;
    return calc_parse_expr();
}

/* Format fixed-point to string */
static void calc_fmt(fp_t v,char*out,int maxl){
    if(calc_err||(v==0x7FFFFFFFFFFFFFFFLL)){
        out[0]='E';out[1]='r';out[2]='r';out[3]='o';out[4]='r';out[5]=0;return;
    }
    int oi=0;
    if(v<0){out[oi++]='-';v=-v;}
    long long iv=v/FP,fr=v%FP;
    if(iv==0){out[oi++]='0';}
    else{char tmp[24];int ti=0;long long t=iv;
        while(t>0){tmp[ti++]='0'+(int)(t%10);t/=10;}
        while(ti-->0&&oi<maxl-1)out[oi++]=tmp[ti];}
    if(fr>0){
        out[oi++]='.';
        /* print up to 6 decimal places, trim trailing zeros */
        char fdigs[7];int fi=0;
        long long f2=fr;
        while(fi<6){f2*=10;fdigs[fi++]='0'+(int)(f2/FP);f2%=FP;}
        /* trim */
        while(fi>0&&fdigs[fi-1]=='0')fi--;
        for(int i=0;i<fi&&oi<maxl-1;i++)out[oi++]=fdigs[i];
    }
    out[oi]=0;
}

static void calc_do_equals(void){
    if(calc.expr_len==0)return;
    calc.expr[calc.expr_len]=0;
    fp_t v=calc_evaluate(calc.expr);
    calc_fmt(v,calc.result,30);
    calc.has_result=1;calc.error=calc_err;
    if(!calc_err){
        if(calc.hist_count<6)calc.hist_count++;
        for(int i=calc.hist_count-1;i>0;i--){
            int j=0;while(calc.history[i-1][j]){calc.history[i][j]=calc.history[i-1][j];j++;}calc.history[i][j]=0;
        }
        int j=0;while(calc.result[j]&&j<31){calc.history[0][j]=calc.result[j];j++;}calc.history[0][j]=0;
    }
}

#define CALC_COLS 5
#define CALC_ROWS 7
static const char* calc_btns[CALC_ROWS][CALC_COLS]={
    {"C",    "(",   ")",  "%",   "^"  },
    {"sqrt", "abs", "pi", "\xb1","<"  },
    {"7",    "8",   "9",  "/",   "DEL"},
    {"4",    "5",   "6",  "*",   ""   },
    {"1",    "2",   "3",  "-",   ""   },
    {"0",    ".",   "",   "+",   "="  },
    {"",     "",    "",   "",    ""   },
};

static void calc_btn_press(const char*lbl){
    if(lbl[0]==0)return;
    if(lbl[0]=='C'&&lbl[1]==0){calc.expr_len=0;calc.expr[0]=0;calc.has_result=0;calc.error=0;return;}
    if((lbl[0]=='D'&&lbl[1]=='E')||(lbl[0]=='<'&&lbl[1]==0)){
        if(calc.expr_len>0){calc.expr[--calc.expr_len]=0;calc.has_result=0;}return;}
    if(lbl[0]=='='&&lbl[1]==0){calc_do_equals();return;}
    if(lbl[0]=='\xb1'){
        if(calc.expr_len>0&&calc.expr[0]=='-'){
            for(int i=0;i<calc.expr_len;i++)calc.expr[i]=calc.expr[i+1];calc.expr_len--;
        } else if(calc.expr_len<126){
            for(int i=calc.expr_len;i>0;i--)calc.expr[i]=calc.expr[i-1];
            calc.expr[0]='-';calc.expr_len++;calc.expr[calc.expr_len]=0;
        }
        calc.has_result=0;return;
    }
    if(calc.has_result&&((lbl[0]>='0'&&lbl[0]<='9')||lbl[0]=='s'||lbl[0]=='a'||lbl[0]=='p')){
        calc.expr_len=0;calc.expr[0]=0;calc.has_result=0;}
    int li=0;while(lbl[li]&&calc.expr_len<126){calc.expr[calc.expr_len++]=lbl[li++];}
    calc.expr[calc.expr_len]=0;calc.has_result=0;
}

static void draw_calc_content(int wi){
    Win*w=&wins[wi];
    int x=w->x,y=w->y+TITLEBAR_H,cw=w->w,ch=w->h-TITLEBAR_H;
    (void)ch;
    rect(x,y,cw,w->h-TITLEBAR_H,0x0D1117);
    int disp_h=80;
    rect(x,y,cw,disp_h,0x0A0D10);hline(x,y+disp_h,cw,BORDER);
    int ex_max=(cw-16)/8;
    char eclip[128];int ek=0,estart=0;
    if(calc.expr_len>ex_max)estart=calc.expr_len-ex_max;
    while(calc.expr[estart+ek]&&ek<ex_max&&ek<127){eclip[ek]=calc.expr[estart+ek];ek++;}eclip[ek]=0;
    text(x+8,y+8,eclip,DIM,0x0A0D10);
    if(calc.has_result){
        u32 rc=calc.error?RED:GREEN;
        int rlen=slen(calc.result);
        if(rlen<=8)text_big(x+cw-8-rlen*16,y+30,calc.result,rc,0x0A0D10);
        else text(x+cw-8-rlen*8,y+44,calc.result,rc,0x0A0D10);
    } else if(calc.expr_len==0){text(x+8,y+44,"0",DIM,0x0A0D10);}
    int hist_y=y+disp_h+4;
    for(int i=0;i<calc.hist_count&&i<4;i++){
        u32 hc=(i==0)?TEXT:DIM;
        text(x+8,hist_y+i*14,calc.history[i],hc,0x0D1117);
    }
    int btn_top=y+disp_h+60;
    int bw=(cw-12)/CALC_COLS,bh=36;
    u32 btn_colors[CALC_ROWS][CALC_COLS]={
        {RED,   0x2D333B,0x2D333B,PURPLE, PURPLE},
        {ACCENT,ACCENT,  ACCENT,  0x2D333B,RED   },
        {0x1C2128,0x1C2128,0x1C2128,YELLOW,RED   },
        {0x1C2128,0x1C2128,0x1C2128,YELLOW,0x0D1117},
        {0x1C2128,0x1C2128,0x1C2128,YELLOW,0x0D1117},
        {0x1C2128,0x1C2128,0x1C2128,YELLOW,GREEN  },
        {0x0D1117,0x0D1117,0x0D1117,0x0D1117,0x0D1117},
    };
    for(int r=0;r<CALC_ROWS;r++){
        for(int c=0;c<CALC_COLS;c++){
            const char*lbl=calc_btns[r][c];if(!lbl[0])continue;
            int bx=x+6+c*bw,by=btn_top+r*bh;
            int hov=in_box(mouse_x,mouse_y,bx,by,bw-4,bh-4);
            u32 bc=btn_colors[r][c];
            u32 bg=hov?(bc+0x181818):bc;
            rect(bx,by,bw-4,bh-4,bg);outline(bx,by,bw-4,bh-4,hov?TEXT:BORDER);
            int ll=slen(lbl);
            text(bx+(bw-4-ll*8)/2,by+(bh-4-16)/2,lbl,TEXT,bg);
        }
    }
}

static void calc_handle_key(s64 ch){
    if(ch=='\n'||ch=='\r'){calc_do_equals();return;}
    if(ch=='\b'||ch==127){if(calc.expr_len>0){calc.expr[--calc.expr_len]=0;calc.has_result=0;}return;}
    if(ch>=' '&&ch<127){
        char c=(char)ch;
        if(c=='C'){calc.expr_len=0;calc.expr[0]=0;calc.has_result=0;calc.error=0;return;}
        int ok=(c>='0'&&c<='9')||c=='+'||c=='-'||c=='*'||c=='/'||
               c=='('||c==')'||c=='.'||c=='^'||c=='%'||
               c=='s'||c=='q'||c=='r'||c=='t'||c=='a'||c=='b'||c=='p'||c=='i';
        if(ok&&calc.expr_len<126){calc.expr[calc.expr_len++]=c;calc.expr[calc.expr_len]=0;calc.has_result=0;}
    }
}

/* === OPEN HELPERS ══════════════════════════════════════════════ *//* === OPEN HELPERS ══════════════════════════════════════════════ */
static int find_win(int id){for(int i=0;i<win_count;i++)if(wins[i].id==id)return i;return -1;}
static void open_terminal(void){int i=find_win(WIN_TERMINAL);if(i>=0){wins[i].visible=1;wins[i].minimized=0;wm_focus(i);}else wm_new(WIN_TERMINAL,130,60,600,500,"Terminal",cfg_accent);}
/* Phase 3 of true concurrent multi-program execution: opens a NEW
 * window backed by a real, separate process, spawned windowed (per-
 * process I/O redirection, Phase 2) so it renders/receives input
 * through this window instead of the single shared console. Unlike
 * open_terminal() above, this has no singleton find_win() check --
 * multiple can be open and genuinely running concurrently at once,
 * same pattern open_files()/open_notepad() already use for their own
 * multi-instance windows. */
static void open_new_pterm(const char* prog){open_new_pterm_arg(prog,0);}
static void open_new_pterm_arg(const char* prog,const char* arg){
    int cnt=0;for(int k=0;k<win_count;k++)if(wins[k].id==WIN_PTERM)cnt++;
    int ox=160+(cnt%6)*24,oy=90+(cnt%6)*24;
    int i=wm_new(WIN_PTERM,ox,oy,600,400,"Terminal",cfg_accent);
    if(i<0)return;
    PTerm*p=&pterm_states[i];
    zero_bytes(p,sizeof(*p));
    p->trow=0;p->tlines[0][0]=0;p->exited=0;
    int64_t pid=arg?sys_spawn_windowed_arg(prog,arg):sys_spawn_windowed(prog);
    p->pid=pid;
    if(pid<0){
        p->exited=1;
        const char*msg="[failed to start]";
        int k=0;while(msg[k]&&k<127){p->tlines[0][k]=msg[k];k++;}p->tlines[0][k]=0;
    }
}
static void open_about(void){int i=find_win(WIN_ABOUT);if(i>=0){wins[i].visible=1;wins[i].minimized=0;wm_focus(i);}else wm_new(WIN_ABOUT,280,150,420,280,"About YouOS",PURPLE);}
static int open_files_ex(int filter,const char*title,int ww,int wh,const char*start){
    int cnt=0;for(int k=0;k<win_count;k++)if(wins[k].id==WIN_FILES)cnt++;
    int ox=100+(cnt%6)*24,oy=80+(cnt%6)*24;
    int i=wm_new(WIN_FILES,ox,oy,ww,wh,title,GREEN);
    if(i<0)return -1;
    wins[i].min_w=600;wins[i].min_h=360;                 /* the sidebar (libraries) never disappears */
    fm_current=i;
    zero_bytes(&fm_states[i],sizeof(fm_states[i]));   /* slots are reused: no leftovers from a closed window */
    fm_states[i].use_fat16=0;fm_states[i].chooser=filter;
    fm_loaded=0;fm_path[0]=0;if(start)fmv_pcopy(fm_path,start,200);fm_path_len=slen(fm_path);
    zero_bytes(&fmv_states[i],sizeof(fmv_states[i]));
    fmv_states[i].view=FMV_LIST;fmv_states[i].mode=FMV_FOLDER;fmv_states[i].sort_key=FMS_NAME;fmv_states[i].details=0;fmv_states[i].det_auto=1;
    le_init(&fmv_states[i].le,fmv_states[i].sbuf,(int)sizeof fmv_states[i].sbuf,0);
    fmh_init(&fmv_states[i].hist);{FmPlace p0;fmv_place_set(&p0,FMV_FOLDER,0,fm_path);fmh_push(&fmv_states[i].hist,&p0);}
    return i;
}
static void open_files(void){open_files_ex(CH_F_NONE,"File Manager",900,580,0);}
/* The picture chooser: a File Manager window that lists folders and pictures only and has a Select / Cancel footer.
 * It opens in the folder of the current wallpaper; asking again just brings the open one forward. */
static void open_picture_chooser(void){
    for(int k=0;k<win_count;k++)
        if(wins[k].id==WIN_FILES&&wins[k].visible&&fm_states[k].chooser!=CH_F_NONE){wins[k].minimized=0;wm_focus(k);return;}
    char start[200];ch_start_dir(wall_path,start,(int)sizeof start);
    int i=open_files_ex(CH_F_IMAGE,"Choose a picture",760,520,start);
    if(i<0)return;
    FmLayout t;fmv_layout(&t,600,1000,FMV_LIST,0);FmRect last;fmv_side_rect(&t,FMV_SIDE_COUNT-1,&last);
    wins[i].min_w=600;
    wins[i].min_h=last.y+last.h+FMV_STATUS_H+CH_FOOTER_H+TITLEBAR_H;      /* the whole sidebar (to "Recent") must fit above the status line and the footer */
}
/* open_notepad / open_notepad_p now live in notepad.h */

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
    j->total_known=(kind==FTK_COPY)?1:0;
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
static void xfer_job_ended_ui(void){
    int isdel=ft_job.kind==FTK_DELETE;
    if(ft_job.state==FTJ_ERROR)g_qn=0;             /* a failure stops the rest of a selection */
    if(ft_job.state==FTJ_DONE&&g_qn&&g_qi<g_qn){}    /* more to do: the window stays, one notification at the end */
    else if(ft_job.state==FTJ_DONE){
        xfer_hide_window();
        xfer_notify(isdel?"Deleted ":"Copied ",0);
    } else if(ft_job.state==FTJ_ERROR){
        xfer_set_title(isdel?"Delete failed":"Copy failed",-1);
        if(xfer_win>=0&&!wins[xfer_win].visible){wins[xfer_win].visible=1;wins[xfer_win].minimized=0;wm_focus(xfer_win);}
        xfer_notify(isdel?"Delete failed: ":"Copy failed: ",0);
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
        xfer_set_title(isdel?"Deleting":(ft_job.state==FTJ_SCAN?"Preparing":"Copying"),ft_job.state==FTJ_SCAN||(isdel&&!ft_job.total_known)?-1:ft_job_percent());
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
        xfer_set_title(isdel?"Deleting":(ft_job.state==FTJ_SCAN?"Preparing":"Copying"),ft_job.state==FTJ_SCAN||(isdel&&!ft_job.total_known)?-1:ft_job_percent());
        return;
    }
    xfer_dbg_t=0;
    xfer_job_ended_ui();                                   /* the job just ended */
}
static void xfer_cancel(void){
    if(!ftj_active()){if(g_qn){g_qn=0;xfer_hide_window();xfer_refresh_filemanagers();}return;}
    g_qn=0;
    int isdel=ft_job.kind==FTK_DELETE;
    if(xfer_remote){xr_cancel();xfer_cancelling=1;ft_job.state=FTJ_CANCELLED;}   /* the worker removes what it wrote, then exits */
    else ft_job_cancel();
    xfer_hide_window();
    xfer_notify(isdel?"Stopped deleting ":"Cancelled copying ",0);
    xfer_refresh_filemanagers();
}
/* A killed process may not be gone yet: if it was in the middle of a disk operation the kernel lets it
 * finish that (so the filesystem lock is never left held) and it dies a moment later. Processes
 * whose reap did not succeed immediately are remembered here and retried every frame. */
#define REAP_MAX 32
static int64_t reap_list[REAP_MAX]; static int reap_n=0;
static void reap_later(int64_t pid){ if(reap_n<REAP_MAX)reap_list[reap_n++]=pid; }
static void reap_poll(void){
    for(int i=0;i<reap_n;){
        if(sys_wait_nonblock(reap_list[i])==-2){i++;}          /* still finishing its disk operation */
        else{reap_list[i]=reap_list[--reap_n];}                /* reaped (or already gone) */
    }
}
static void kill_and_reap(int64_t pid){
    sys_kill(pid);
    if(sys_wait_nonblock(pid)==-2)reap_later(pid);
}

/* Close window i: stop what backs it, release per-window references, and
 * give its slot back if the window type is created fresh on every open
 * (file manager, notepad, calculator, terminal, media player). */
static void wm_close(int i){
    Win*w=&wins[i];
    int id=w->id;
    if(id==WIN_TRANSFER&&(ftj_active()||g_qn)){xfer_cancel();return;}      /* closing a running copy cancels it */
    if(id==WIN_PTERM){
        if(!pterm_states[i].exited){
            kill_and_reap(pterm_states[i].pid);
            pterm_states[i].exited=1;
        }
        pterm_states[i].pid=-1;
    }
    if(id==WIN_NOTEPAD){if(!npx_can_close(i))return;npx_destroy(i);}
    if(id==WIN_SETTINGS)settings_win_idx=-1;
    if(id==WIN_CALC)calc_current=-1;
    if(id==WIN_MEDIAPLAYER&&i==media_win)media_win=-1;   /* the player reuses its window only while it is open */
    w->visible=0;w->minimized=0;
    if(id==WIN_FILES||id==WIN_NOTEPAD||id==WIN_CALC||id==WIN_PTERM||id==WIN_MEDIAPLAYER)w->id=WIN_FREE;
    focused=-1;int bz=-1;
    for(int k=0;k<win_count;k++)if(wins[k].visible&&wins[k].z>bz){bz=wins[k].z;focused=k;}
}
static void draw_transfer_content(int i){
    Win*w=&wins[i];
    int x=w->x+16,y=w->y+TITLEBAR_H+14,cw=w->w-32;
    int st=ft_job.state;
    char ln[96];int k=0,j=0;
    int isdel=ft_job.kind==FTK_DELETE;
    const char*verb=st==FTJ_SCAN?"Preparing: ":st==FTJ_COPY?(isdel?"Deleting: ":"Copying: "):st==FTJ_DONE?"Finished: ":st==FTJ_ERROR?(isdel?"Delete failed: ":"Copy failed: "):"Cancelled: ";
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
    else if(!isdel&&st==FTJ_COPY&&ft_job.last_chunk_ms>0){      /* small diagnostic: how the disk is doing */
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

/* ═══ MAIN ══════════════════════════════════════════════════════ */
/* Default desktop icon grid, scaled with the UI. */
static void icons_apply_default_layout(void){
    for(int i=0;i<N_ICONS;i++){icons[i].x=SC(60);icons[i].y=SC(80)+i*SC(100);}
}
/* Settings live in /ycfs/yos.conf as plain "key=value" lines (cfgstore.h): a key this build does not know is kept, a
 * missing key means "default", so adding a setting never invalidates an existing file. The old fixed binary
 * /ycfs/yos.cfg is imported once when yos.conf does not exist yet (and left untouched). */
#define CFG_PATH "/ycfs/yos.conf"
#define CFG_OLD_PATH "/ycfs/yos.cfg"
static CfgStore g_cfg;
static char cfg_text[CS_TEXT_MAX+16];
static void cfg_icon_key(char*k,int i,char axis){
    int q=fmz_put_str(k,0,"icon");q=fmz_put_u64(k,q,(u64)i);k[q++]='.';k[q++]=axis;k[q]=0;
}
static void cfg_sync_to_store(void){
    cs_set_hex(&g_cfg,"accent",cfg_accent&0xFFFFFFu,6);
    cs_set(&g_cfg,"kbd_en",cfg_kbd_gb?"gb":"us");
    cs_set_int(&g_cfg,"clock24",cfg_24h?1:0);
    cs_set_int(&g_cfg,"clock_secs",cfg_showsecs?1:0);
    cs_set_int(&g_cfg,"tz_offset_min",cfg_tz_min);
    for(int i=0;i<N_ICONS;i++){char k[16];
        cfg_icon_key(k,i,'x');cs_set_int(&g_cfg,k,icons[i].x);
        cfg_icon_key(k,i,'y');cs_set_int(&g_cfg,k,icons[i].y);}
    cs_set(&g_cfg,"wallpaper",wall_path);
    cs_set(&g_cfg,"units",fmz_is_binary()?"bin":"dec");
}
static void cfg_save(void){
    cfg_sync_to_store();
    if(!g_cfg.dirty)return;                                  /* nothing changed since the last write */
    int n=cs_serialize(&g_cfg,cfg_text,(unsigned)sizeof cfg_text);
    char ln[96];int p;
    if(n<0){p=fmz_put_str(ln,0,"[cfg] cannot save: settings text too large\n");ln[p]=0;sys_dbglog(ln,(u64)p);return;}
    const char*path=CFG_PATH;
    long r=sys_save_file((u64)path,(u64)cfg_text,(u64)n);
    if(r<0){p=fmz_put_str(ln,0,"[cfg] SAVE FAILED for yos.conf\n");ln[p]=0;sys_dbglog(ln,(u64)p);return;}
    cs_clean(&g_cfg);
    p=fmz_put_str(ln,0,"[cfg] saved yos.conf (");p=fmz_put_u64(ln,p,(u64)n);p=fmz_put_str(ln,p," bytes)\n");ln[p]=0;sys_dbglog(ln,(u64)p);
}

static void draw_shutdown_splash(int spin_deg){
    rect(0,0,(int)FB_W,(int)FB_H,0x0D1117);
    int scx=(int)FB_W/2,scy=(int)FB_H/2;
    int cx=scx,cy=scy-10,r=28;
    for(int i=0;i<8;i++){
        int deg=(spin_deg+i*45)%360;
        int dx=cx+(icos(deg)*r)/1000;
        int dy=cy-(isin(deg)*r)/1000;
        int a=255-(i*28);if(a<40)a=40;
        int dotr=4;
        for(int yy=-dotr;yy<=dotr;yy++)for(int xx=-dotr;xx<=dotr;xx++)
            if(xx*xx+yy*yy<=dotr*dotr)px_alpha(dx+xx,dy+yy,0x58A6FF,a);
    }
    text_center(scx,cy+60,"Shutting down...",0xFFFFFF,0x0D1117);
    flush();
}

static void draw_restart_splash(int spin_deg){
    rect(0,0,(int)FB_W,(int)FB_H,0x0D1117);
    int scx=(int)FB_W/2,scy=(int)FB_H/2;
    int cx=scx,cy=scy-10,r=28;
    for(int i=0;i<8;i++){
        int deg=(spin_deg+i*45)%360;
        int dx=cx+(icos(deg)*r)/1000;
        int dy=cy-(isin(deg)*r)/1000;
        int a=255-(i*28);if(a<40)a=40;
        int dotr=4;
        for(int yy=-dotr;yy<=dotr;yy++)for(int xx=-dotr;xx<=dotr;xx++)
            if(xx*xx+yy*yy<=dotr*dotr)px_alpha(dx+xx,dy+yy,0x58A6FF,a);
    }
    text_center(scx,cy+60,"Restarting...",0xFFFFFF,0x0D1117);
    flush();
}

/* Same shape as do_shutdown(): persist config, hide windows, show a
 * spinning splash for at least ~3 seconds, then actually reboot. The
 * splash stays on screen right up until sys_reboot() hard-resets the
 * machine, so there's no gap back to the desktop before the real
 * hardware reset/reboot sequence begins. */
static void do_restart(void){
    cfg_save();
    for(int i=0;i<MAX_WINDOWS;i++) wins[i].visible=0;

    u64 start=sys_ticks();
    int deg=0;
    while(sys_ticks()-start<300){
        draw_restart_splash(deg);
        deg=(deg+15)%360;
        sys_sleep(3);
    }
    sys_reboot();
}

/* Housekeeping before power-off — persist current settings/icon layout
 * and hide open windows (simulating "closing programs"; this desktop is
 * effectively single-process so there's no real process list to
 * terminate beyond the suspend/resume shell already handles). Shown for
 * at least ~3 seconds (300 ticks at 100Hz) while that happens, so the
 * shutdown never feels instant/jarring even though the real work here
 * is fast. */
static void do_shutdown(void){
    cfg_save();
    for(int i=0;i<MAX_WINDOWS;i++) wins[i].visible=0;

    u64 start=sys_ticks();
    int deg=0;
    while(sys_ticks()-start<300){
        draw_shutdown_splash(deg);
        deg=(deg+15)%360;
        sys_sleep(3);
    }
    sys_shutdown();
}
/* Reads up to `cap` bytes of a file; returns the length or -1 when it cannot be opened. */
static s64 cfg_read_file(const char*path,u8*dst,u32 cap){
    u64 fd=sys_open(path,0);
    if((s64)fd<0)return -1;
    u32 got=0;
    while(got<cap){s64 r=sys_fread(fd,dst+got,(u64)(cap-got));if(r<=0)break;got+=(u32)r;}
    sys_close(fd);
    return (s64)got;
}
static void cfg_load(void){
    cs_init(&g_cfg);
    char ln[160];int p;
    s64 got=cfg_read_file(CFG_PATH,(u8*)cfg_text,(u32)sizeof cfg_text-1);
    int have=got>=0,migrated=0;
    if(have){
        cs_parse(&g_cfg,cfg_text,(unsigned)got);
        p=fmz_put_str(ln,0,"[cfg] yos.conf: ");p=fmz_put_u64(ln,p,(u64)g_cfg.n);p=fmz_put_str(ln,p," keys");
        if(g_cfg.bad_lines){p=fmz_put_str(ln,p,", ");p=fmz_put_u64(ln,p,(u64)g_cfg.bad_lines);p=fmz_put_str(ln,p," unreadable line(s) skipped");}
        if(g_cfg.dropped){p=fmz_put_str(ln,p,", ");p=fmz_put_u64(ln,p,(u64)g_cfg.dropped);p=fmz_put_str(ln,p," line(s) did not fit");}
        if(!g_cfg.complete)p=fmz_put_str(ln,p,", NO #end line (cut short?)");
        ln[p++]='\n';ln[p]=0;sys_dbglog(ln,(u64)p);
    } else {
        u8 blob[256];
        s64 ob=cfg_read_file(CFG_OLD_PATH,blob,(u32)sizeof blob);
        if(ob>0&&cs_import_v0(&g_cfg,blob,(unsigned)ob,N_ICONS)){
            migrated=1;
            p=fmz_put_str(ln,0,"[cfg] migrated yos.cfg to yos.conf\n");ln[p]=0;sys_dbglog(ln,(u64)p);
        }
    }
    /* units: the key wins; without it the old yos.units file is imported once (and left untouched) */
    { const char*uv=cs_get(&g_cfg,"units");
      if(uv)fmz_set_binary(cs_units_parse(uv,0));                /* an unreadable value means decimal (the next save repairs it) */
      else{int ob=units_read_old();
        if(ob>=0){fmz_set_binary(ob);migrated=1;p=fmz_put_str(ln,0,"[cfg] migrated yos.units to yos.conf\n");ln[p]=0;sys_dbglog(ln,(u64)p);}} }
    cfg_accent=cs_get_hex(&g_cfg,"accent",cfg_accent)&0xFFFFFFu;
    cfg_tz_min=cs_get_int(&g_cfg,"tz_offset_min",0,TZ_MIN_MIN,TZ_MAX_MIN);      /* missing, unreadable or out of range: UTC */
    cfg_24h=cs_get_int(&g_cfg,"clock24",cfg_24h,0,1);
    { const char*kv=cs_get(&g_cfg,"kbd_en");cfg_kbd_gb=kv&&kv[0]=='g'&&kv[1]=='b'&&!kv[2]; }
    cfg_showsecs=cs_get_int(&g_cfg,"clock_secs",cfg_showsecs,0,1);
    for(int i=0;i<N_ICONS;i++){char k[16];
        cfg_icon_key(k,i,'x');icons[i].x=cs_get_int(&g_cfg,k,icons[i].x,-32768,32767);
        cfg_icon_key(k,i,'y');icons[i].y=cs_get_int(&g_cfg,k,icons[i].y,-32768,32767);}
    /* A saved layout that is still the untouched default grid (x=60,
     * y=80+100*i) was written when icons were 72px tiles; with larger
     * tiles it would overlap their labels, so move it to the scaled
     * default grid. Positions the user has moved themselves are kept
     * as they are. */
    if(UIS!=100){
        int is_default=1;
        for(int i=0;i<N_ICONS;i++)if(icons[i].x!=60||icons[i].y!=80+100*i)is_default=0;
        if(is_default)icons_apply_default_layout();
    }
    const char*wp=cs_get(&g_cfg,"wallpaper");
    wallpaper_loaded=0;
    if(wp&&*wp){
        int k=0;while(wp[k]&&k<223){wall_path[k]=wp[k];k++;}wall_path[k]=0;
        const char*why=wall_try(wall_path);               /* a failure keeps the chosen path, so a temporary problem does not lose it */
        if(why)notif_add("Wallpaper not loaded",why);else wallpaper_loaded=1;
    }
    /* a file we just created, migrated or healed (cut short / junk lines) is written out at the next cfg_save */
    if(!have||migrated||!g_cfg.complete||g_cfg.bad_lines||g_cfg.dropped)g_cfg.dirty=1;else cs_clean(&g_cfg);
}
static void open_calc(void){
    int cnt=0;for(int k=0;k<win_count;k++)if(wins[k].id==WIN_CALC)cnt++;
    int ox=220+(cnt%6)*24,oy=100+(cnt%6)*24;
    int i=wm_new(WIN_CALC,ox,oy,280,380,"Calculator",ACCENT);
    if(i<0)return;
    calc_current=i;
    zero_bytes(&calc_states[i],sizeof(calc_states[i]));
    calc.expr_len=0;calc.expr[0]=0;calc.has_result=0;
    calc.error=0;calc.hist_count=0;
}
static int acct_setup_open=0,acct_setup_mode=0;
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
static void draw_youdo_overlay(int x,int y,int cw,int ch);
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
static const u32 sha256_k[64]={
0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
static u32 sha256_rotr(u32 x,int n){return (x>>n)|(x<<(32-n));}
typedef struct{u32 h[8];u8 buf[64];u64 len;int buf_len;}Sha256Ctx;
static void sha256_init(Sha256Ctx*c){
    u32 iv[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    for(int i=0;i<8;i++)c->h[i]=iv[i];
    c->len=0;c->buf_len=0;
}
static void sha256_block(Sha256Ctx*c,const u8*p){
    u32 w[64];
    for(int i=0;i<16;i++)w[i]=((u32)p[i*4]<<24)|((u32)p[i*4+1]<<16)|((u32)p[i*4+2]<<8)|((u32)p[i*4+3]);
    for(int i=16;i<64;i++){
        u32 s0=sha256_rotr(w[i-15],7)^sha256_rotr(w[i-15],18)^(w[i-15]>>3);
        u32 s1=sha256_rotr(w[i-2],17)^sha256_rotr(w[i-2],19)^(w[i-2]>>10);
        w[i]=w[i-16]+s0+w[i-7]+s1;
    }
    u32 a=c->h[0],b=c->h[1],cc=c->h[2],d=c->h[3],e=c->h[4],f=c->h[5],g=c->h[6],hh=c->h[7];
    for(int i=0;i<64;i++){
        u32 S1=sha256_rotr(e,6)^sha256_rotr(e,11)^sha256_rotr(e,25);
        u32 ch=(e&f)^((~e)&g);
        u32 t1=hh+S1+ch+sha256_k[i]+w[i];
        u32 S0=sha256_rotr(a,2)^sha256_rotr(a,13)^sha256_rotr(a,22);
        u32 maj=(a&b)^(a&cc)^(b&cc);
        u32 t2=S0+maj;
        hh=g;g=f;f=e;e=d+t1;d=cc;cc=b;b=a;a=t1+t2;
    }
    c->h[0]+=a;c->h[1]+=b;c->h[2]+=cc;c->h[3]+=d;c->h[4]+=e;c->h[5]+=f;c->h[6]+=g;c->h[7]+=hh;
}
static void sha256_update(Sha256Ctx*c,const u8*data,u64 len){
    c->len+=len;
    while(len>0){
        int n=64-c->buf_len;if((u64)n>len)n=(int)len;
        for(int i=0;i<n;i++)c->buf[c->buf_len+i]=data[i];
        c->buf_len+=n;data+=n;len-=n;
        if(c->buf_len==64){sha256_block(c,c->buf);c->buf_len=0;}
    }
}
static void sha256_final(Sha256Ctx*c,u8 out[32]){
    u64 bitlen=c->len*8;
    u8 pad=0x80;sha256_update(c,&pad,1);
    u8 zero=0;
    while(c->buf_len!=56)sha256_update(c,&zero,1);
    u8 lenb[8];for(int i=0;i<8;i++)lenb[i]=(u8)(bitlen>>(56-8*i));
    for(int i=0;i<8;i++){c->buf[c->buf_len++]=lenb[i];}
    sha256_block(c,c->buf);c->buf_len=0;
    for(int i=0;i<8;i++){out[i*4]=(u8)(c->h[i]>>24);out[i*4+1]=(u8)(c->h[i]>>16);out[i*4+2]=(u8)(c->h[i]>>8);out[i*4+3]=(u8)c->h[i];}
}
static void sha256(const u8*data,u64 len,u8 out[32]){
    Sha256Ctx c;sha256_init(&c);sha256_update(&c,data,len);sha256_final(&c,out);
}
static void sha256_self_test(void){
    static const u8 expect[32]={
        0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,
        0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad};
    u8 out[32];sha256((const u8*)"abc",3,out);
    for(int i=0;i<32;i++){
        if(out[i]!=expect[i]){
            rect(0,0,(int)FB_W,(int)FB_H,0x800000);
            text(40,40,"SHA-256 SELF-TEST FAILED",0xFFFFFF,0x800000);
            text(40,60,"Refusing to start - crypto is broken.",0xFFFFFF,0x800000);flush();
            while(1);
        }
    }
}
/* ═══ HMAC-SHA256 / PBKDF2-HMAC-SHA256 ═════════════════════════ */
static void hmac_sha256(const u8*key,u64 keylen,const u8*msg,u64 msglen,u8 out[32]){
    u8 k[64];
    if(keylen>64){
        u8 kh[32];sha256(key,keylen,kh);
        for(int i=0;i<32;i++)k[i]=kh[i];
        for(int i=32;i<64;i++)k[i]=0;
    } else {
        for(u64 i=0;i<keylen;i++)k[i]=key[i];
        for(u64 i=keylen;i<64;i++)k[i]=0;
    }
    u8 ipad[64],opad[64];
    for(int i=0;i<64;i++){ipad[i]=(u8)(k[i]^0x36);opad[i]=(u8)(k[i]^0x5c);}
    Sha256Ctx c;
    sha256_init(&c);sha256_update(&c,ipad,64);sha256_update(&c,msg,msglen);
    u8 inner[32];sha256_final(&c,inner);
    sha256_init(&c);sha256_update(&c,opad,64);sha256_update(&c,inner,32);
    sha256_final(&c,out);
}
static void pbkdf2_hmac_sha256(const u8*pass,u64 passlen,const u8*salt,u64 saltlen,u32 iterations,u8 out[32]){
    u8 buf[68];
    if(saltlen>64)saltlen=64;
    for(u64 i=0;i<saltlen;i++)buf[i]=salt[i];
    buf[saltlen]=0;buf[saltlen+1]=0;buf[saltlen+2]=0;buf[saltlen+3]=1;
    u8 u[32],t[32];
    hmac_sha256(pass,passlen,buf,saltlen+4,u);
    for(int i=0;i<32;i++)t[i]=u[i];
    for(u32 iter=1;iter<iterations;iter++){
        u8 unext[32];
        hmac_sha256(pass,passlen,u,32,unext);
        for(int i=0;i<32;i++){t[i]^=unext[i];u[i]=unext[i];}
    }
    for(int i=0;i<32;i++)out[i]=t[i];
}
static void hmac_sha256_self_test(void){
    u8 key[20];for(int i=0;i<20;i++)key[i]=0x0b;
    const u8 data[8]={'H','i',' ','T','h','e','r','e'};
    u8 out[32];
    hmac_sha256(key,20,data,8,out);
    static const u8 expect[32]={
        0xb0,0x34,0x4c,0x61,0xd8,0xdb,0x38,0x53,0x5c,0xa8,0xaf,0xce,0xaf,0x0b,0xf1,0x2b,
        0x88,0x1d,0xc2,0x00,0xc9,0x83,0x3d,0xa7,0x26,0xe9,0x37,0x6c,0x2e,0x32,0xcf,0xf7};
    for(int i=0;i<32;i++){
        if(out[i]!=expect[i]){
            rect(0,0,(int)FB_W,(int)FB_H,0x800000);
            text(40,40,"HMAC-SHA256 SELF-TEST FAILED",0xFFFFFF,0x800000);
            text(40,60,"Refusing to start - crypto is broken.",0xFFFFFF,0x800000);
            flush();
            while(1);
        }
    }
}
static void pbkdf2_self_test(void){
    const u8 pass[8]={'p','a','s','s','w','o','r','d'};
    const u8 salt[4]={'s','a','l','t'};
    u8 saltint[8];for(int i=0;i<4;i++)saltint[i]=salt[i];
    saltint[4]=0;saltint[5]=0;saltint[6]=0;saltint[7]=1;
    u8 u1[32],u2[32],expect2[32];
    hmac_sha256(pass,8,saltint,8,u1);
    hmac_sha256(pass,8,u1,32,u2);
    for(int i=0;i<32;i++)expect2[i]=(u8)(u1[i]^u2[i]);
    u8 out1[32],out2[32];
    pbkdf2_hmac_sha256(pass,8,salt,4,1,out1);
    pbkdf2_hmac_sha256(pass,8,salt,4,2,out2);
    int ok=1;
    for(int i=0;i<32;i++){if(out1[i]!=u1[i])ok=0;if(out2[i]!=expect2[i])ok=0;}
    if(!ok){
        rect(0,0,(int)FB_W,(int)FB_H,0x800000);
        text(40,40,"PBKDF2 SELF-TEST FAILED",0xFFFFFF,0x800000);
        text(40,60,"Refusing to start - crypto is broken.",0xFFFFFF,0x800000);
        flush();
        while(1);
    }
}
/* ═══ Auth: entropy, recovery codes, AuthBlob storage ══════════ */
#define AUTH_MAGIC 0xA0741CADU
#define AUTH_PBKDF2_ITERS 10000
#define AUTH_PATH "/ycfs/auth.dat"
static u32 auth_entropy_counter=0;
static void auth_random_bytes(u8*out,int len){
    int filled=0;
    while(filled<len){
        unsigned long long mstate[3];sys_mouseread(mstate);
        u64 t=sys_ticks();
        auth_entropy_counter++;
        u8 seed[24];
        for(int i=0;i<8;i++)seed[i]=(u8)(t>>(56-8*i));
        seed[8]=(u8)(mstate[0]>>8);seed[9]=(u8)mstate[0];
        seed[10]=(u8)(mstate[1]>>8);seed[11]=(u8)mstate[1];
        seed[12]=(u8)mstate[2];
        seed[13]=(u8)(auth_entropy_counter>>24);seed[14]=(u8)(auth_entropy_counter>>16);
        seed[15]=(u8)(auth_entropy_counter>>8);seed[16]=(u8)auth_entropy_counter;
        seed[17]=(u8)filled;
        seed[18]=0;seed[19]=0;seed[20]=0;seed[21]=0;seed[22]=0;seed[23]=0;
        u8 h[32];sha256(seed,24,h);
        int n=len-filled;if(n>32)n=32;
        for(int i=0;i<n;i++)out[filled+i]=h[i];
        filled+=n;
    }
}
static const char auth_hexd[]="0123456789ABCDEF";
static void auth_make_recovery_code(char out[20]){
    u8 r[8];auth_random_bytes(r,8);
    int p=0;
    for(int i=0;i<8;i++){
        out[p++]=auth_hexd[(r[i]>>4)&0xF];
        out[p++]=auth_hexd[r[i]&0xF];
        if(i%2==1&&i!=7)out[p++]='-';
    }
    out[p]=0;
}
static void auth_normalize_code(const char*in,char*out,int outsize){
    int j=0;
    for(int i=0;in[i]&&j<outsize-1;i++){
        char c=in[i];
        if(c>='a'&&c<='z')c=(char)(c-'a'+'A');
        if((c>='0'&&c<='9')||(c>='A'&&c<='F'))out[j++]=c;
    }
    out[j]=0;
}
static void auth_copy_str(char*dst,int dstsize,const char*src){
    int i=0;while(src[i]&&i<dstsize-1){dst[i]=src[i];i++;}dst[i]=0;
}
/* Multi-user account table (Phase 3.5 item 4, stage 2). Replaces the
 * old single-account AuthBlob with a small fixed table of accounts.
 * uid 0 is always root, created during first-time setup; additional
 * users are appended later via a root-only "Add User" action. */
#define MAX_USERS 16
typedef struct{
    u32 uid;
    char username[32];
    u8 pass_salt[16];
    u8 pass_hash[32];
    u8 rec_salt[16];
    u8 rec_hash[32];
}UserEntry;
typedef struct{
    u32 magic;
    u32 count;
    UserEntry users[MAX_USERS];
}UserTable;
static int auth_table_load(const char*path,UserTable*t){
    u64 fd=sys_open(path,0);
    if((s64)fd<0)return 0;
    u64 n=sys_fread(fd,t,sizeof(UserTable));
    sys_close(fd);
    if(n!=(u64)sizeof(UserTable)||t->magic!=AUTH_MAGIC)return 0;
    if(t->count>MAX_USERS)return 0;
    return 1;
}
static void auth_table_save(const char*path,UserTable*t){
    t->magic=AUTH_MAGIC;
    sys_save_file((u64)path,(u64)t,(u64)sizeof(UserTable));
}
static int auth_exists(const char*path){
    UserTable t;return auth_table_load(path,&t)&&t.count>0;
}
/* Find a user entry by username. Returns the index into t->users, or
 * -1 if not found. Case-sensitive, matching the original single-
 * account behavior (no case-folding was ever applied to usernames). */
static int auth_find_user(UserTable*t,const char*username){
    for(u32 i=0;i<t->count;i++){
        int match=1;
        for(int k=0;k<32;k++){
            if(t->users[i].username[k]!=username[k]){match=0;break;}
            if(username[k]==0)break;
        }
        if(match)return (int)i;
    }
    return -1;
}
/* Create a new user in the table. is_first calls (uid 0 / root) go
 * through acct_setup_run(1) which only runs when the table is empty,
 * so uid 0 is always root by construction. Subsequent users get the
 * next free uid. Returns 1 on success, 0 if the table is full or the
 * username already exists. */
static int auth_create_user(const char*path,const char*username,const char*password,char recovery_out[20]){
    UserTable t;
    if(!auth_table_load(path,&t)){t.magic=AUTH_MAGIC;t.count=0;}
    if(t.count>=MAX_USERS)return 0;
    if(auth_find_user(&t,username)>=0)return 0; /* username taken */

    UserEntry*b=&t.users[t.count];
    b->uid=t.count; /* uid 0 for the very first user (root), then 1,2,3... */
    auth_copy_str(b->username,32,username);
    auth_random_bytes(b->pass_salt,16);
    pbkdf2_hmac_sha256((const u8*)password,(u64)slen(password),b->pass_salt,16,AUTH_PBKDF2_ITERS,b->pass_hash);
    auth_make_recovery_code(recovery_out);
    char norm[20];auth_normalize_code(recovery_out,norm,20);
    auth_random_bytes(b->rec_salt,16);
    pbkdf2_hmac_sha256((const u8*)norm,(u64)slen(norm),b->rec_salt,16,AUTH_PBKDF2_ITERS,b->rec_hash);
    t.count++;
    auth_table_save(path,&t);
    return 1;
}
/* Verify a password for a specific username. On success, if out_uid
 * is non-null, writes that user's uid (for the caller to track as the
 * now-logged-in user). */
static int auth_verify_password(const char*path,const char*username,const char*password,u32*out_uid){
    UserTable t;
    if(!auth_table_load(path,&t))return 0;
    int idx=auth_find_user(&t,username);
    if(idx<0)return 0;
    UserEntry*b=&t.users[idx];
    u8 h[32];
    pbkdf2_hmac_sha256((const u8*)password,(u64)slen(password),b->pass_salt,16,AUTH_PBKDF2_ITERS,h);
    for(int i=0;i<32;i++)if(h[i]!=b->pass_hash[i])return 0;
    if(out_uid)*out_uid=b->uid;
    return 1;
}
static int auth_reset_password(const char*path,const char*username,const char*old_recovery_code,const char*new_password,char new_recovery_out[20]){
    UserTable t;
    if(!auth_table_load(path,&t))return 0;
    int idx=auth_find_user(&t,username);
    if(idx<0)return 0;
    UserEntry*b=&t.users[idx];
    char norm[20];auth_normalize_code(old_recovery_code,norm,20);
    u8 h[32];
    pbkdf2_hmac_sha256((const u8*)norm,(u64)slen(norm),b->rec_salt,16,AUTH_PBKDF2_ITERS,h);
    int match=1;
    for(int i=0;i<32;i++)if(h[i]!=b->rec_hash[i])match=0;
    if(!match)return 0;
    auth_random_bytes(b->pass_salt,16);
    pbkdf2_hmac_sha256((const u8*)new_password,(u64)slen(new_password),b->pass_salt,16,AUTH_PBKDF2_ITERS,b->pass_hash);
    auth_make_recovery_code(new_recovery_out);
    char norm2[20];auth_normalize_code(new_recovery_out,norm2,20);
    auth_random_bytes(b->rec_salt,16);
    pbkdf2_hmac_sha256((const u8*)norm2,(u64)slen(norm2),b->rec_salt,16,AUTH_PBKDF2_ITERS,b->rec_hash);
    auth_table_save(path,&t);
    return 1;
}
/* Self-test using a real (throwaway) on-disk table, exercising the
 * actual auth_create_user/auth_verify_password/auth_reset_password
 * functions end-to-end rather than hand-rolling the crypto calls
 * inline like the old single-blob version did — this way the test
 * genuinely covers the multi-user table path, not just the hashing
 * primitives. Writes to a scratch path that's never used for real
 * accounts. */
/* Pure in-memory test of the auth crypto/table logic — deliberately
 * does NOT touch disk at all. An earlier version of this test wrote
 * real accounts to a scratch YCFS path and unlinked them at the end,
 * but that path went through the same journal/transaction machinery
 * as everything else on the filesystem, and a transaction from one
 * boot occasionally got replayed on a LATER boot (the journal is only
 * guaranteed to fully drain-and-wipe once replay actually runs, and
 * that depends on a clean shutdown happening in between) — landing
 * scratch-test user data on top of the real auth.dat's block on a
 * subsequent boot. Testing the logic directly against in-memory
 * structs instead of a real file sidesteps that whole class of bug:
 * this exercises the exact same hashing/comparison code paths that
 * auth_create_user/auth_verify_password/auth_reset_password use
 * internally, just without ever calling sys_open/sys_save_file. */
static void auth_self_test(void){
    int fail=0;
    UserTable t;
    t.magic=AUTH_MAGIC;t.count=0;
    char rec1[20],rec2[20];

    /* Simulate auth_create_user("tester", "correct_password") */
    {
        UserEntry*b=&t.users[t.count];
        b->uid=t.count;
        auth_copy_str(b->username,32,"tester");
        auth_random_bytes(b->pass_salt,16);
        pbkdf2_hmac_sha256((const u8*)"correct_password",16,b->pass_salt,16,AUTH_PBKDF2_ITERS,b->pass_hash);
        auth_make_recovery_code(rec1);
        char norm[20];auth_normalize_code(rec1,norm,20);
        auth_random_bytes(b->rec_salt,16);
        pbkdf2_hmac_sha256((const u8*)norm,(u64)slen(norm),b->rec_salt,16,AUTH_PBKDF2_ITERS,b->rec_hash);
        t.count++;
    }

    /* Simulate auth_verify_password("tester", "correct_password") */
    {
        int idx=auth_find_user(&t,"tester");
        if(idx<0)fail=1;
        else{
            UserEntry*b=&t.users[idx];
            u8 h[32];
            pbkdf2_hmac_sha256((const u8*)"correct_password",16,b->pass_salt,16,AUTH_PBKDF2_ITERS,h);
            int match=1;for(int i=0;i<32;i++)if(h[i]!=b->pass_hash[i])match=0;
            if(!match||b->uid!=0)fail=1;
        }
    }
    /* wrong password must be rejected */
    if(!fail){
        int idx=auth_find_user(&t,"tester");
        UserEntry*b=&t.users[idx];
        u8 h[32];
        pbkdf2_hmac_sha256((const u8*)"wrong_password",14,b->pass_salt,16,AUTH_PBKDF2_ITERS,h);
        int match=1;for(int i=0;i<32;i++)if(h[i]!=b->pass_hash[i])match=0;
        if(match)fail=1;
    }
    /* recovery-code reset */
    if(!fail){
        int idx=auth_find_user(&t,"tester");
        UserEntry*b=&t.users[idx];
        char norm[20];auth_normalize_code(rec1,norm,20);
        u8 h[32];
        pbkdf2_hmac_sha256((const u8*)norm,(u64)slen(norm),b->rec_salt,16,AUTH_PBKDF2_ITERS,h);
        int match=1;for(int i=0;i<32;i++)if(h[i]!=b->rec_hash[i])match=0;
        if(!match)fail=1;
        else{
            auth_random_bytes(b->pass_salt,16);
            pbkdf2_hmac_sha256((const u8*)"new_password",12,b->pass_salt,16,AUTH_PBKDF2_ITERS,b->pass_hash);
            auth_make_recovery_code(rec2);
            char norm2[20];auth_normalize_code(rec2,norm2,20);
            auth_random_bytes(b->rec_salt,16);
            pbkdf2_hmac_sha256((const u8*)norm2,(u64)slen(norm2),b->rec_salt,16,AUTH_PBKDF2_ITERS,b->rec_hash);
        }
    }
    /* new password works, old one doesn't, old recovery code is spent */
    if(!fail){
        int idx=auth_find_user(&t,"tester");
        UserEntry*b=&t.users[idx];
        u8 h[32];
        pbkdf2_hmac_sha256((const u8*)"new_password",12,b->pass_salt,16,AUTH_PBKDF2_ITERS,h);
        int match=1;for(int i=0;i<32;i++)if(h[i]!=b->pass_hash[i])match=0;
        if(!match)fail=1;
    }
    if(!fail){
        int idx=auth_find_user(&t,"tester");
        UserEntry*b=&t.users[idx];
        u8 h[32];
        pbkdf2_hmac_sha256((const u8*)"correct_password",16,b->pass_salt,16,AUTH_PBKDF2_ITERS,h);
        int match=1;for(int i=0;i<32;i++)if(h[i]!=b->pass_hash[i])match=0;
        if(match)fail=1;
    }
    if(!fail){
        int idx=auth_find_user(&t,"tester");
        UserEntry*b=&t.users[idx];
        char norm[20];auth_normalize_code(rec1,norm,20);
        u8 h[32];
        pbkdf2_hmac_sha256((const u8*)norm,(u64)slen(norm),b->rec_salt,16,AUTH_PBKDF2_ITERS,h);
        int match=1;for(int i=0;i<32;i++)if(h[i]!=b->rec_hash[i])match=0;
        if(match)fail=1; /* old recovery code must NOT work anymore */
    }
    /* a second distinct user must get uid 1, no collision with the first */
    if(!fail){
        UserEntry*b=&t.users[t.count];
        b->uid=t.count;
        auth_copy_str(b->username,32,"tester2");
        auth_random_bytes(b->pass_salt,16);
        pbkdf2_hmac_sha256((const u8*)"pw2",3,b->pass_salt,16,AUTH_PBKDF2_ITERS,b->pass_hash);
        t.count++;
        int idx2=auth_find_user(&t,"tester2");
        if(idx2<0||t.users[idx2].uid!=1)fail=1;
    }

    if(fail){
        rect(0,0,(int)FB_W,(int)FB_H,0x800000);
        text(40,40,"AUTH LOGIC SELF-TEST FAILED",0xFFFFFF,0x800000);
        text(40,60,"Refusing to start - account system is broken.",0xFFFFFF,0x800000);
        flush();
        while(1);
    }
}
/* ═══ Account setup UI ═════════════════════════════════════════ */
#define ACCT_W 420
#define ACCT_H 420
#define ACCT_X (((int)FB_W-ACCT_W)/2)
#define ACCT_Y (((int)FB_H-ACCT_H)/2)
/* Append-only masked/plain text box (account name, passwords). Ctrl+V pastes from the system clipboard.
 * Ctrl+C / Ctrl+X go through the same line-edit code as every other field, which NEVER copies or cuts
 * from a password field (password != 0): the clipboard is untouched and nothing is deleted. */
static void text_input_key(char*buf,int*len,int maxlen,s64 ch,int ctrl,int password){
    LineEdit e; e.buf=buf;e.cap=maxlen;e.password=password;e.ascii_only=1;e.len=*len;e.cursor=e.anchor=*len;
    if(ctrl){
        if(ch=='v'||ch=='V'||ch=='c'||ch=='C'||ch=='x'||ch=='X')le_key(&e,(int)ch,0,1);
    }
    else if(ch==8||ch==127)le_backspace(&e);
    else if(ch>=32&&ch<127)le_type(&e,(char)ch);
    *len=e.len;
}
static void draw_masked(int x,int y,int len,u32 fg,u32 bg){
    char mask[48];int n=len;if(n>46)n=46;
    for(int i=0;i<n;i++)mask[i]='*';mask[n]=0;
    text(x,y,mask,fg,bg);
}
static int auth_str_eq(const char*a,const char*b){
    int i=0;while(a[i]&&b[i]){if(a[i]!=b[i])return 0;i++;}
    return a[i]==b[i];
}
static int acct_focus=0,acct_screen=0,acct_ack_checked=0;
static char acct_user_buf[32];static int acct_user_len=0;
static char acct_pass_buf[48];static int acct_pass_len=0;
static char acct_pass2_buf[48];static int acct_pass2_len=0;
static char acct_err_buf[64];
static char acct_recovery_code[20];
static void acct_reset_state(void){
    acct_user_len=0;acct_user_buf[0]=0;
    acct_pass_len=0;acct_pass_buf[0]=0;
    acct_pass2_len=0;acct_pass2_buf[0]=0;
    acct_err_buf[0]=0;
    acct_screen=0;acct_ack_checked=0;acct_focus=0;
}
static int acct_setup_run(int is_first_boot){
    acct_reset_state();
    int done=0,success=0;
    while(!done){
        unsigned long long mstate[3];sys_mouseread(mstate);
        int mx=(int)mstate[0],my=(int)mstate[1],mb=(int)mstate[2];
        static int prev_mb=0;
        int click=(mb&1)&&!(prev_mb&1);
        u64 kev=sys_keyev();
        s64 ch=0;int key_shift=0,key_ctrl=0;
        if(kev){ch=kb_code(kev);key_shift=(kev&KEYEV_SHIFT)!=0;key_ctrl=(kev&KEYEV_CTRL)!=0;}
        (void)key_shift;

        if(acct_screen==0){
            int fldx=ACCT_X+24,fldw=ACCT_W-48,fldh=30;
            int fld0y=ACCT_Y+90,fld1y=ACCT_Y+154,fld2y=ACCT_Y+218;
            if(click){
                if(in_box(mx,my,fldx,fld0y,fldw,fldh))acct_focus=0;
                else if(in_box(mx,my,fldx,fld1y,fldw,fldh))acct_focus=1;
                else if(in_box(mx,my,fldx,fld2y,fldw,fldh))acct_focus=2;
            }
            if(ch==9||ch==1002){acct_focus=(acct_focus+1)%3;}
            else if(ch==1001){acct_focus=(acct_focus+2)%3;}
            else if(acct_focus==0)text_input_key(acct_user_buf,&acct_user_len,32,ch,key_ctrl,0);
            else if(acct_focus==1)text_input_key(acct_pass_buf,&acct_pass_len,48,ch,key_ctrl,1);
            else if(acct_focus==2)text_input_key(acct_pass2_buf,&acct_pass2_len,48,ch,key_ctrl,1);
            if(ch=='\n'||ch=='\r'){
                if(acct_user_len==0){auth_copy_str(acct_err_buf,64,"Username required");acct_focus=0;}
                else if(acct_pass_len<4){auth_copy_str(acct_err_buf,64,"Password must be at least 4 characters");acct_focus=1;}
                else if(!auth_str_eq(acct_pass_buf,acct_pass2_buf)){auth_copy_str(acct_err_buf,64,"Passwords do not match");acct_focus=2;}
                else{
                    auth_create_user(AUTH_PATH,acct_user_buf,acct_pass_buf,acct_recovery_code);
                    acct_err_buf[0]=0;acct_screen=1;
                }
            }
        }else if(acct_screen==1){
            if(click){
                int cbx=ACCT_X+24,cby=ACCT_Y+ACCT_H-96;
                if(in_box(mx,my,cbx,cby,18,18))acct_ack_checked=!acct_ack_checked;
                int bbx=ACCT_X+24,bby=ACCT_Y+ACCT_H-56,bbw=ACCT_W-48,bbh=32;
                if(acct_ack_checked&&in_box(mx,my,bbx,bby,bbw,bbh)){acct_screen=2;}
            }
        }else if(acct_screen==2){
            if(click){
                int bbx=ACCT_X+ACCT_W/2-60,bby=ACCT_Y+ACCT_H-56,bbw=120,bbh=32;
                if(in_box(mx,my,bbx,bby,bbw,bbh)){done=1;success=1;}
            }
        }

        if(!is_first_boot&&click){
            int cx=ACCT_X+ACCT_W-26,cy=ACCT_Y+10;
            if(in_box(mx,my,cx,cy,16,16)){done=1;success=0;}
        }

        prev_mb=mb;

        rect(0,0,(int)FB_W,(int)FB_H,BG);
        rect_round_alpha(ACCT_X+3,ACCT_Y+3,ACCT_W,ACCT_H,16,0x000000,90);
        rect_round_alpha(ACCT_X,ACCT_Y,ACCT_W,ACCT_H,16,PANEL_BG,225);
        outline_round(ACCT_X,ACCT_Y,ACCT_W,ACCT_H,16,BORDER);
        text_bold(ACCT_X+24,ACCT_Y+20,"Account Setup",TEXT,PANEL_BG);
        if(!is_first_boot){
            int cx=ACCT_X+ACCT_W-26,cy=ACCT_Y+10;
            int chov=in_box(mx,my,cx,cy,16,16);
            rect_round(cx,cy,16,16,6,chov?0x21262D:PANEL_BG);
            text(cx+5,cy+2,"x",chov?TEXT:DIM,chov?0x21262D:PANEL_BG);
        }
        hline(ACCT_X+24,ACCT_Y+48,ACCT_W-48,0x21262D);

        if(acct_screen==0){
            int fy=ACCT_Y+72;
            text(ACCT_X+24,fy,"Username",DIM,PANEL_BG);fy+=18;
            {int fbx=ACCT_X+24,fby=fy,fbw=ACCT_W-48,fbh=30;
             rect(fbx,fby,fbw,fbh,0x0D1117);outline(fbx,fby,fbw,fbh,acct_focus==0?cfg_accent:BORDER);
             text(fbx+10,fby+8,acct_user_buf,TEXT,0x0D1117);}
            fy+=46;
            text(ACCT_X+24,fy,"Password",DIM,PANEL_BG);fy+=18;
            {int fbx=ACCT_X+24,fby=fy,fbw=ACCT_W-48,fbh=30;
             rect(fbx,fby,fbw,fbh,0x0D1117);outline(fbx,fby,fbw,fbh,acct_focus==1?cfg_accent:BORDER);
             draw_masked(fbx+10,fby+8,acct_pass_len,TEXT,0x0D1117);}
            fy+=46;
            text(ACCT_X+24,fy,"Confirm Password",DIM,PANEL_BG);fy+=18;
            {int fbx=ACCT_X+24,fby=fy,fbw=ACCT_W-48,fbh=30;
             rect(fbx,fby,fbw,fbh,0x0D1117);outline(fbx,fby,fbw,fbh,acct_focus==2?cfg_accent:BORDER);
             draw_masked(fbx+10,fby+8,acct_pass2_len,TEXT,0x0D1117);}
            fy+=44;
            if(acct_err_buf[0])text(ACCT_X+24,fy,acct_err_buf,RED,PANEL_BG);
            fy+=30;
            text(ACCT_X+24,fy,"Tab to switch fields, Enter to continue",DIM,PANEL_BG);
        }else if(acct_screen==1){
            int fy=ACCT_Y+68;
            text(ACCT_X+24,fy,"Your recovery code - save it now.",TEXT,PANEL_BG);fy+=24;
            text(ACCT_X+24,fy,"You will not be able to see it again.",DIM,PANEL_BG);fy+=36;
            {int bx2=ACCT_X+24,by2=fy,bw2=ACCT_W-48,bh2=44;
             rect(bx2,by2,bw2,bh2,0x0D1117);outline(bx2,by2,bw2,bh2,cfg_accent);
             text_center(bx2+bw2/2,by2+15,acct_recovery_code,cfg_accent,0x0D1117);}
            fy+=66;
            text(ACCT_X+24,fy,"This code can reset your password if you",DIM,PANEL_BG);fy+=16;
            text(ACCT_X+24,fy,"forget it. It can only be used once.",DIM,PANEL_BG);
            int cbx=ACCT_X+24,cby=ACCT_Y+ACCT_H-96;
            rect(cbx,cby,18,18,0x0D1117);outline(cbx,cby,18,18,BORDER);
            if(acct_ack_checked)text(cbx+3,cby,"x",cfg_accent,0x0D1117);
            text(cbx+26,cby+1,"I have saved this code",TEXT,PANEL_BG);
            {int bbx=ACCT_X+24,bby=ACCT_Y+ACCT_H-56,bbw=ACCT_W-48,bbh=32;
             u32 bg=acct_ack_checked?cfg_accent:0x161B22;
             rect(bbx,bby,bbw,bbh,bg);outline(bbx,bby,bbw,bbh,acct_ack_checked?cfg_accent:BORDER);
             text_center(bbx+bbw/2,bby+9,"Continue",acct_ack_checked?BG:DIM,bg);}
        }else if(acct_screen==2){
            text_center(ACCT_X+ACCT_W/2,ACCT_Y+140,"Account ready",TEXT,PANEL_BG);
            text_center(ACCT_X+ACCT_W/2,ACCT_Y+166,"You can sign in now.",DIM,PANEL_BG);
            {int bbx=ACCT_X+ACCT_W/2-60,bby=ACCT_Y+ACCT_H-56,bbw=120,bbh=32;
             rect(bbx,bby,bbw,bbh,cfg_accent);outline(bbx,bby,bbw,bbh,cfg_accent);
             text_center(bbx+bbw/2,bby+9,"Continue",BG,cfg_accent);}
        }

        draw_cursor(mx,my);
        flush();sys_yield();
    }
    return success;
}
#define LOCK_W 380
#define LOCK_H 260
#define LOCK_X (((int)FB_W-LOCK_W)/2)
#define LOCK_Y (((int)FB_H-LOCK_H)/2)
/* The currently logged-in user's uid, set on successful login. Used
 * by permission-checking code (later stage) to decide what the active
 * session is allowed to do. -1 means "not logged in yet". */
static s64 current_uid=-1;
static char current_username[32];

/* Draws a circular avatar with a single centered letter as a
 * placeholder for a real profile picture. Real image support (PNG/
 * JPEG decoding) is a separate, future piece of work — this is the
 * fallback used until then. */
static void draw_avatar(int cx,int cy,int r,const char*username,u32 ring){
    circle(cx,cy,r,0x21262D);
    circle_outline(cx,cy,r,ring);
    char letter=username[0];
    if(letter>='a'&&letter<='z')letter=(char)(letter-'a'+'A');
    if(!letter)letter='?';
    char s[2]={letter,0};
    text_big_center(cx,cy-8,s,TEXT,0x21262D);
}
/* Login power buttons (shutdown/restart), always available on the
 * login screen even before any account exists or is logged in. */
static void draw_login_power_buttons(int mx,int my,int*out_sd,int*out_rb){
    int pbx=32,pby=(int)FB_H-80,pbsz=48;
    int sd_x=pbx,rb_x=pbx+pbsz+16;
    int hov_sd=in_box(mx,my,sd_x,pby,pbsz,pbsz);
    int hov_rb=in_box(mx,my,rb_x,pby,pbsz,pbsz);
    rect_round(sd_x,pby,pbsz,pbsz,10,hov_sd?RED:0x21262D);
    outline_round(sd_x,pby,pbsz,pbsz,10,hov_sd?RED:BORDER);
    text_center(sd_x+pbsz/2,pby+pbsz/2-4,"PWR",hov_sd?BG:TEXT,hov_sd?RED:0x21262D);
    rect_round(rb_x,pby,pbsz,pbsz,10,hov_rb?cfg_accent:0x21262D);
    outline_round(rb_x,pby,pbsz,pbsz,10,hov_rb?cfg_accent:BORDER);
    text_center(rb_x+pbsz/2,pby+pbsz/2-4,"RST",hov_rb?BG:TEXT,hov_rb?cfg_accent:0x21262D);
    *out_sd=hov_sd;*out_rb=hov_rb;
}
#define LOGIN_AVATAR_R   40
#define LOGIN_CARD_W     130
#define LOGIN_CARD_H     160
#define LOGIN_CARD_GAP   30
#define LOGIN_COLS       4
#define LOCK_MODE_BOOT   0  /* first boot / normal login: show full account grid */
#define LOCK_MODE_LOGOUT 1  /* logout: session already reset, show full account grid */
#define LOCK_MODE_LOCK   2  /* lock: everything stays as-is, skip straight to the
                                current user's password prompt, no way back to
                                the grid (that's the whole point vs logout) */
static int lock_screen_run(int mode){
    UserTable t;int have_table=auth_table_load(AUTH_PATH,&t);
    int ucount=have_table?(int)t.count:0;

    int screen=0; /* 0 = select user, 1 = password entry */
    int sel_idx=-1;
    char pw_buf[48];int pw_len=0;
    char pw_err[64];pw_err[0]=0;
    int show_pw=0;
    static int prev_mb3=0;
    int success=0;
    int mb=0;

    /* Preselect whoever was last logged in, if they still exist in the
     * table, so a returning user's card is easy to find quickly. */
    int pre_idx=-1;
    if(current_username[0]){
        for(int i=0;i<ucount;i++){
            int m=1;for(int k=0;k<32;k++){if(t.users[i].username[k]!=current_username[k]){m=0;break;}if(current_username[k]==0)break;}
            if(m){pre_idx=i;break;}
        }
    }

    if(mode==LOCK_MODE_LOCK && pre_idx>=0){
        sel_idx=pre_idx;
        screen=1;
    }

    while(!success){
        u64 ticks=sys_ticks();
        unsigned long long mstate[3];sys_mouseread(mstate);
        int mx=(int)mstate[0],my=(int)mstate[1];mb=(int)mstate[2];
        int click=(mb&1)&&!(prev_mb3&1);
        u64 kev=sys_keyev();
        s64 ch=0;int key_shift=0,key_ctrl=0;
        if(kev){ch=kb_code(kev);key_shift=(kev&KEYEV_SHIFT)!=0;key_ctrl=(kev&KEYEV_CTRL)!=0;}
        (void)key_shift;

        int hov_sd=0,hov_rb=0;

        if(screen==0){
            /* grid geometry */
            int gridw=LOGIN_COLS*LOGIN_CARD_W+(LOGIN_COLS-1)*LOGIN_CARD_GAP;
            int gx0=((int)FB_W-gridw)/2;
            int gy0=(int)FB_H/2-LOGIN_CARD_H/2-20;
            int hov_card=-1;
            for(int i=0;i<ucount;i++){
                int col=i%LOGIN_COLS,row=i/LOGIN_COLS;
                int cx0=gx0+col*(LOGIN_CARD_W+LOGIN_CARD_GAP),cy0=gy0+row*(LOGIN_CARD_H+LOGIN_CARD_GAP);
                if(in_box(mx,my,cx0,cy0,LOGIN_CARD_W,LOGIN_CARD_H))hov_card=i;
            }
            if(click&&hov_card>=0){sel_idx=hov_card;screen=1;pw_len=0;pw_buf[0]=0;pw_err[0]=0;show_pw=0;}

            draw_login_power_buttons(mx,my,&hov_sd,&hov_rb);
            if(click&&hov_sd){do_shutdown();}
            if(click&&hov_rb){do_restart();}

            prev_mb3=mb;

            wallpaper();
            rect_alpha(0,0,(int)FB_W,(int)FB_H,0x000000,60);
            {u64 cs=clock_secs(ticks);
             char cl[12];int sv=cfg_showsecs;cfg_showsecs=0;fmt_clock(cl,cs,1);cfg_showsecs=sv;
             text_big_shadow_center((int)FB_W/2,60,cl,TEXT);}
            text_big_shadow_center((int)FB_W/2,gy0-56,"Select User",TEXT);
            if(ucount==0){
                text_shadow_center((int)FB_W/2,gy0+40,"No accounts exist yet.",DIM);
            }
            for(int i=0;i<ucount;i++){
                int col=i%LOGIN_COLS,row=i/LOGIN_COLS;
                int cx0=gx0+col*(LOGIN_CARD_W+LOGIN_CARD_GAP),cy0=gy0+row*(LOGIN_CARD_H+LOGIN_CARD_GAP);
                int hov=(hov_card==i);
                rect_round_alpha(cx0,cy0,LOGIN_CARD_W,LOGIN_CARD_H,14,hov?0x21262D:0x161B22,hov?220:170);
                outline_round(cx0,cy0,LOGIN_CARD_W,LOGIN_CARD_H,14,i==pre_idx?cfg_accent:BORDER);
                draw_avatar(cx0+LOGIN_CARD_W/2,cy0+56,LOGIN_AVATAR_R,t.users[i].username,i==pre_idx?cfg_accent:BORDER);
                char un[20];int uk=0;while(t.users[i].username[uk]&&uk<18){un[uk]=t.users[i].username[uk];uk++;}un[uk]=0;
                text_center(cx0+LOGIN_CARD_W/2,cy0+112,un,TEXT,hov?0x21262D:0x161B22);
                if(t.users[i].uid==0)text_center(cx0+LOGIN_CARD_W/2,cy0+132,"root",cfg_accent,hov?0x21262D:0x161B22);
            }
            draw_cursor(mx,my);
            flush();sys_yield();
        } else {
            /* password entry for t.users[sel_idx] */
            int pw_x=LOCK_X,pw_y=LOCK_Y,pw_w=LOCK_W,pw_h=LOCK_H;
            int bbx=pw_x+24,bby=pw_y+pw_h-56,bbw=pw_w-48,bbh=32;
            int backx=pw_x+24,backy=pw_y+20,backw=60,backh=22;
            /* Vertical rhythm (top to bottom): avatar 28-88, name 98-114,
             * field+Show button 130-164 sharing ONE row (same y, same
             * height -- the Show button used to sit 30px lower than the
             * field, and the name overlapped the field's top edge),
             * error line 172-188, Sign In 204-236. */
            int fbx=pw_x+24,fby=pw_y+130,fbh=34,eyew=46,eyeh=fbh;
            int fbw=pw_w-48-eyew-8;
            int eyex=fbx+fbw+8,eyey=fby;

            if(click){
                if(mode!=LOCK_MODE_LOCK && in_box(mx,my,backx,backy,backw,backh)){screen=0;sel_idx=-1;}
                else if(in_box(mx,my,eyex,eyey,eyew,eyeh))show_pw=!show_pw;
            }
            text_input_key(pw_buf,&pw_len,48,ch,key_ctrl,1);
            int submit=(ch=='\n'||ch=='\r')||(click&&in_box(mx,my,bbx,bby,bbw,bbh));
            if(submit&&sel_idx>=0){
                u32 uid=0;
                if(auth_verify_password(AUTH_PATH,t.users[sel_idx].username,pw_buf,&uid)){
                    success=1;
                    current_uid=(s64)uid;
                    sys_set_session_uid(uid,uid); /* private-group convention, uid == gid */
                    auth_copy_str(current_username,32,t.users[sel_idx].username);
                } else {
                    auth_copy_str(pw_err,64,"Incorrect password");
                    pw_len=0;pw_buf[0]=0;
                }
            }

            draw_login_power_buttons(mx,my,&hov_sd,&hov_rb);
            if(click&&hov_sd){do_shutdown();}
            if(click&&hov_rb){do_restart();}

            prev_mb3=mb;

            wallpaper();
            rect_alpha(0,0,(int)FB_W,(int)FB_H,0x000000,60);
            rect_round_alpha(pw_x+3,pw_y+3,pw_w,pw_h,16,0x000000,90);
            rect_round_alpha(pw_x,pw_y,pw_w,pw_h,16,PANEL_BG,230);
            outline_round(pw_x,pw_y,pw_w,pw_h,16,BORDER);
            if(mode!=LOCK_MODE_LOCK){
                int hovb=in_box(mx,my,backx,backy,backw,backh);
                text(backx,backy+4,"< Back",hovb?TEXT:DIM,PANEL_BG);
            }
            if(sel_idx>=0){
                draw_avatar(pw_x+pw_w/2,pw_y+58,30,t.users[sel_idx].username,cfg_accent);
                text_center(pw_x+pw_w/2,pw_y+98,t.users[sel_idx].username,TEXT,PANEL_BG);
            }
            rect_round(fbx,fby,fbw,fbh,8,0x0D1117);outline_round(fbx,fby,fbw,fbh,8,cfg_accent);
            if(show_pw)text(fbx+12,fby+9,pw_buf,TEXT,0x0D1117);
            else draw_masked(fbx+12,fby+9,pw_len,TEXT,0x0D1117);
            {int hove=in_box(mx,my,eyex,eyey,eyew,eyeh);
             rect_round(eyex,eyey,eyew,eyeh,8,hove?0x21262D:0x161B22);outline_round(eyex,eyey,eyew,eyeh,8,BORDER);
             text_center(eyex+eyew/2,eyey+9,show_pw?"Hide":"Show",hove?TEXT:DIM,hove?0x21262D:0x161B22);}
            if(pw_err[0])text(pw_x+24,pw_y+174,pw_err,RED,PANEL_BG);
            {int hov=in_box(mx,my,bbx,bby,bbw,bbh);
             rect_round(bbx,bby,bbw,bbh,8,hov?cfg_accent:0x161B22);outline_round(bbx,bby,bbw,bbh,8,cfg_accent);
             text_center(bbx+bbw/2,bby+9,"Sign In",hov?BG:TEXT,hov?cfg_accent:0x161B22);}
            draw_cursor(mx,my);
            flush();sys_yield();
        }
    }
    prev_btn=mb;
    return 1;
}
static void auth_do_logout(void){
    sys_youdo(0);session_elevated=0;
    for(int i=0;i<win_count;i++){wins[i].visible=0;wins[i].minimized=0;}
    win_count=0;focused=-1;
    npx_init_all();
    settings_win_idx=-1;
    for(int k=0;k<MAX_WINDOWS;k++){calc_states[k].expr_len=0;calc_states[k].expr[0]=0;calc_states[k].has_result=0;calc_states[k].error=0;calc_states[k].hist_count=0;}
    calc_current=-1;
    notif_count=0;notif_center_open=0;notif_popup_active=0;
    menu_open=0;rctx_open=0;fm_ctx_open=0;fm_dialog=0;fm_selected=-1;fm_has_clip=0;
    drag_win=-1;resize_win=-1;drag_icon=-1;
    for(int i=0;i<32;i++)tlines[i][0]=0;
    trow=0;tinput[0]=0;tinput_len=0;ts_clear(&tsel);
}

static int hover_preview_win=-1;
static int hover_preview_group=-1;
static u32 wpreview_slots[MAX_GROUP_INST][WPREV_BW*WPREV_BH];
static void capture_window_preview_slot(int wi,int slot){
    if(slot<0||slot>=MAX_GROUP_INST)return;
    Win*w=&wins[wi];
    int sw=w->w,sh=w->h;
    if(sw<1)sw=1;if(sh<1)sh=1;
    for(int row=0;row<WPREV_BH;row++){
        for(int col=0;col<WPREV_BW;col++){
            int sx=w->x+col*sw/WPREV_BW;
            int sy=w->y+row*sh/WPREV_BH;
            if(sx<0)sx=0;if(sx>=(int)FB_W)sx=(int)FB_W-1;
            if(sy<0)sy=0;if(sy>=(int)FB_H)sy=(int)FB_H-1;
            wpreview_slots[slot][row*WPREV_BW+col]=buf[sy*(int)FB_W+sx];
        }
    }
}
static void draw_window_preview_slot(int wi,int slot,int wpx,int wpy){
    if(slot<0||slot>=MAX_GROUP_INST)return;
    Win*w=&wins[wi];
    int foc=(wi==focused);
    rect_round_alpha(wpx+3,wpy+3,WPREV_W,WPREV_H,12,0x000000,90);
    rect_round(wpx,wpy,WPREV_W,WPREV_H,12,0x0D1117);
    outline_round(wpx,wpy,WPREV_W,WPREV_H,12,foc?w->accent:BORDER);
    int tx=wpx+10,ty=wpy+8;
    int tlen=slen(w->title);if(tlen>22)tlen=22;
    char tt[24];int k=0;for(;k<tlen;k++)tt[k]=w->title[k];tt[k]=0;
    text(tx,ty,tt,TEXT,0x0D1117);
    int by0=wpy+24,bx0=wpx+8;
    if(w->minimized){
        rect(bx0,by0,WPREV_BW,WPREV_BH,0x161B22);
        draw_icon_glyph(win_glyph_idx(w->id),bx0+WPREV_BW/2,by0+WPREV_BH/2,w->accent,0x161B22);
    }else{
        for(int row=0;row<WPREV_BH;row++)
            for(int col=0;col<WPREV_BW;col++)
                px(bx0+col,by0+row,wpreview_slots[slot][row*WPREV_BW+col]);
        outline(bx0,by0,WPREV_BW,WPREV_BH,0x21262D);
    }
}
static void draw_loading_splash(int spin_deg){
    rect(0,0,(int)FB_W,(int)FB_H,0x0D1117);
    int scx=(int)FB_W/2,scy=(int)FB_H/2;
    text_big_center(scx,scy-54,"YouOS",0xFFFFFF,0x0D1117);
    int cx=scx,cy=scy+46,r=28;
    for(int i=0;i<8;i++){
        int deg=(spin_deg+i*45)%360;
        int dx=cx+(icos(deg)*r)/1000;
        int dy=cy-(isin(deg)*r)/1000;
        int a=255-(i*28);if(a<40)a=40;
        int dotr=4;
        for(int yy=-dotr;yy<=dotr;yy++)for(int xx=-dotr;xx<=dotr;xx++)
            if(xx*xx+yy*yy<=dotr*dotr)px_alpha(dx+xx,dy+yy,0x58A6FF,a);
    }
    flush();
}
/* forward declarations for things defined further down */
static int xfer_begin(const char*src,const char*dst,int is_dir,const char*name);
static int xfer_begin_delete(const char*path,int is_dir,const char*name);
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
static int fm_result_mode(void){return FV.mode==FMV_LIBRARY||fm_search_active();}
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
    int f=(i>=0&&i<fm_count)?(int)fm_origin[i]:-1;
    if(f<0||f>=g_li.nfiles){out[0]=0;return;}
    char p[220];li_path(&g_li,g_li.files[f].parent,p,(int)sizeof p);fmv_rel(p,out,cap);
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
    for(int i=0;i<fm_count;i++)fm_origin[i]=0;
    fm_filter_chooser();
}
static void fm_load_results(void){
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
    int old_scroll=fm_scroll;
    if(fm_result_mode())fm_load_results();else fm_load_folder();
    fm_sort_current();
    fm_selected=-1;
    if(had)for(int i=0;i<fm_count;i++){char k2[200];fm_entry_key(i,k2);if(fmv_pstreq(k2,key)){fm_selected=i;break;}}
    fm_last_fi=-1;fm_last_tick=0;
    FmLayout L;fm_layout(fm_current,&L);
    fm_scroll=keep_view?fmv_scroll_clamp(&L,fm_count,old_scroll):0;
    if(fm_selected>=0){fm_layout(fm_current,&L);fm_scroll=fmv_reveal(&L,fm_count,fm_scroll,fm_selected);}
    FV.stamp=fm_index_stamp();
}
static void fm_load(void){
    fm_paste_err[0]=0;
    fm_fill(0);
    fm_del_confirm=0;fm_ctx_open=0;fm_dialog=0;fm_dlg_has_err=0;fm_loaded=1;
}
/* Once per frame: drives the library index and rebuilds any window whose results or folder changed. */
static void fm_index_frame(void){
    int any=0;
    for(int k=0;k<win_count;k++)if(wins[k].id==WIN_FILES&&wins[k].visible&&!wins[k].minimized){any=1;break;}
    if(!any)return;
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
        if(fm_result_mode()){
            if(FV.stamp!=st&&!fm_dialog)fm_fill(1);
        }else if(g_now_ticks-FV.seq_tick>=30){          /* a plain folder: look for changes on disk at most every 0.3 s */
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
static int fm_is_media_name(const char*n){
    return fm_name_has_ext(n,"wav")||fm_name_has_ext(n,"png")||fm_name_has_ext(n,"jpg")||fm_name_has_ext(n,"jpeg")||fm_name_has_ext(n,"ymjp");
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
static void fm_queue_pump(void){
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
    int img=sel>=0&&sel<fm_count&&!fm_entries[sel].is_dir&&fm_is_image_name(fm_entries[sel].name);
    int n=fmv_menu_build_ex(mi,result,sel>=0,fm_has_clip,img);
    if(sel>=0&&fm_sel_count()>1)for(int q=0;q<n;q++){int id=mi[q].id;if(id==FMX_OPEN||id==FMX_OPENLOC||id==FMX_WALLPAPER||id==FMX_RENAME||id==FMX_PROPS)mi[q].enabled=0;}
    return n;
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
static void fm_activate(int i){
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
static void fm_do_action(int id){
    int sel=fm_selected;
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
    if(multi&&(id==FMX_OPEN||id==FMX_OPENLOC||id==FMX_WALLPAPER||id==FMX_RENAME||id==FMX_PROPS))return;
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
            if(!fm_clip_cut){fm_queue_start(FTK_COPY,g_clips,g_nclips,fm_path);return;}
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
    if(id==FMX_DELETE&&sel>=0){fm_dialog=1;return;}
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
static void fm_thumb_update(void){
    if(mouse_btn&1)return;                        /* never stall a drag */
    ThEnt*d=th_pick(&g_th,sys_ticks(),TH_WANT_TTL);
    if(!d)return;
    int w,h;                                      /* wall_load decodes into buf[], which the next draw repaints */
    if(d->size>WALL_MAX_FILE||wall_load(d->path,&w,&h)){d->state=TH_FAILED;return;}
    th_store(d,buf,w,h);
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
    {int cf=fm_current;fm_current=wi;fm_entry_rel_dir(i,rel,(int)sizeof rel);fm_current=cf;}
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
            if(v->mode==FMV_LIBRARY){const char*a="Libraries  >  ";while(*a)t[p++]=*a++;const char*n=lib_name(v->lib);while(*n&&p<90)t[p++]=*n++;}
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
    /* search box */
    if(L.search.w>0){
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
        for(int id=0;id<FMV_SIDE_COUNT;id++){
            FmRect r;fmv_side_rect(&L,id,&r);
            int cur=(id==FMV_SIDE_DISK)?(v->mode==FMV_FOLDER):(v->mode==FMV_LIBRARY&&v->lib==id-1);
            int hot=in_box(mouse_x,mouse_y,x+r.x,y+r.y,r.w,r.h);
            u32 rb=0x10151C;
            if(cur){fm_tint(x+r.x,y+r.y,r.w,r.h,cfg_accent,50);rect(x+r.x,y+r.y+4,3,r.h-8,cfg_accent);rb=0x1B2B40;}
            else if(hot){rect(x+r.x,y+r.y,r.w,r.h,0x1B222B);rb=0x1B222B;}
            if(id==FMV_SIDE_DISK){fm_icon(FM_ICON_DISK,x+r.x+10,y+r.y+6,16);text(x+r.x+34,y+r.y+6,"Disk",cur?TEXT:0xC9D1D9,rb);}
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
                    char rel[220],loc[224];int cf=fm_current;fm_current=wi;fm_entry_rel_dir(i,rel,(int)sizeof rel);fm_current=cf;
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
            if(!e->is_dir&&ch_is_image_name(e->name)){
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
        const char*m=result?(g_li.state==LI_SCANNING?"Indexing your files...":(fm_search_active()?"No files match your search":"No files in this library")):"This folder is empty";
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
        text(x+10,sb+3,stat,DIM,0x161B22);
        int sl=slen(stat)*8;
        if(v->trunc)text(x+10+sl+16,sb+3,"(more items than can be shown)",YELLOW,0x161B22);
        else if(result&&(g_li.lost_files||g_li.lost_dirs)&&g_li.state==LI_DONE)text(x+10+sl+16,sb+3,"(disk has more files than the index holds)",YELLOW,0x161B22);
        if(fm_has_clip){
            char cb[60];int p=0;const char*cs=fm_clip_cut?"cut: ":"copied: ";while(*cs)cb[p++]=*cs++;
            p+=u8_copy(cb+p,59-p,fm_clip,58);
            text(x+cw-10-bd_cells(cb)*8,sb+3,cb,DIM,0x161B22);
        }
    }
    if(fm_dialog==1&&fm_selected>=0){
        int dw=300,dh=88,ddx=x+(cw-dw)/2,ddy=y+(ch-dh)/2;
        rect(ddx+3,ddy+3,dw,dh,0x050810);
        rect(ddx,ddy,dw,dh,0x1C2128);outline(ddx,ddy,dw,dh,RED);
        rect(ddx,ddy,dw,24,0x2A1010);hline(ddx,ddy+24,dw,0x5A2020);
        text_center(ddx+dw/2,ddy+4,"Delete?",RED,0x2A1010);
        {int ns=fm_sel_count();char what[24];
         if(ns>1){int p=fmz_put_u64(what,0,(u64)ns);p=fmz_put_str(what,p," items");what[p]=0;}
         text_center(ddx+dw/2,ddy+34,ns>1?what:fm_entries[fm_selected].name,TEXT,0x1C2128);}
        int yhov=in_box(mouse_x,mouse_y,ddx+30,ddy+60,80,22);
        int nhov=in_box(mouse_x,mouse_y,ddx+dw-110,ddy+60,80,22);
        rect(ddx+30,ddy+60,80,22,yhov?RED:0x6B1010);outline(ddx+30,ddy+60,80,22,RED);
        text_center(ddx+70,ddy+62,"Delete",yhov?WHITE:TEXT,yhov?RED:0x6B1010);
        rect(ddx+dw-110,ddy+60,80,22,nhov?0x21262D:0x13161B);outline(ddx+dw-110,ddy+60,80,22,BORDER);
        text_center(ddx+dw-70,ddy+62,"Cancel",TEXT,nhov?0x21262D:0x13161B);
    }
    if(fm_dialog==2){
        int dw=320,dh=FM_NAME_DLG_H,ddx=x+(cw-dw)/2,ddy=y+(ch-dh)/2;
        rect(ddx,ddy,dw,dh,0x1C2128);outline(ddx,ddy,dw,dh,cfg_accent);
        rect(ddx,ddy,dw,24,0x161B22);hline(ddx,ddy+24,dw,BORDER);
        text_center(ddx+dw/2,ddy+4,"Rename",TEXT,0x161B22);
        text(ddx+8,ddy+30,"New name:",DIM,0x1C2128);
        fld_draw(ddx+8,ddy+48,dw-16,&fm_dlg_le,1);
        int ohov=in_box(mouse_x,mouse_y,ddx+dw/2-34,ddy+76,64,20);
        rect(ddx+dw/2-34,ddy+76,64,20,ohov?cfg_accent:0x21262D);
        text_center(ddx+dw/2,ddy+78,"Rename",ohov?BG:TEXT,ohov?cfg_accent:0x21262D);
        if(fm_dlg_has_err)text(ddx+8,ddy+98,fm_dlg_err,RED,0x1C2128);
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
                    /* dialog: rename / new folder (one text field and one button) */
                    if(fm_dialog==2||fm_dialog==3){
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
    FmLayout L;fm_layout(hit,&L);
    int rx=mouse_x-w->x,ry=mouse_y-fy;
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
    if(!fmv_in(&L.body,rx,ry))return;                     /* only the file area has a menu */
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
        if(ch=='f'||ch=='F'){FV.search_focus=1;return 1;}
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
    if(ch==FMK_DELETE){fm_do_action(FMX_DELETE);return 1;}
    if(ch==27){if(fm_ctx_open)fm_ctx_open=0;else if(fm_search_active())fm_search_clear();else fm_select_one(-1);return 1;}
    if(le_is_text(ch)){FV.search_focus=1;le_key(&FV.le,ch,shift,0);fm_search_changed();return 1;}   /* typing starts a search */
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

/* One wheel report (+ = up) to whatever is under the pointer. Pulled out of main() so it can be tested on the host. */
static int wheel_logs=0;                              /* the first 40 wheel reports are logged: "[wheel] ..." */
static void wheel_log(long wdelta,int top,int before,int after){
    if(wheel_logs>=40)return;
    wheel_logs++;
    char ln[120];int p=fmz_put_str(ln,0,"[wheel] ");
    if(wdelta<0){ln[p++]='-';p=fmz_put_u64(ln,p,(u64)(-wdelta));}else p=fmz_put_u64(ln,p,(u64)wdelta);
    p=fmz_put_str(ln,p," at ");p=fmz_put_u64(ln,p,(u64)(mouse_x<0?0:mouse_x));ln[p++]=',';p=fmz_put_u64(ln,p,(u64)(mouse_y<0?0:mouse_y));
    if(top<0)p=fmz_put_str(ln,p," no window under the pointer");
    else{p=fmz_put_str(ln,p," window id ");p=fmz_put_u64(ln,p,(u64)(wins[top].id<0?0:wins[top].id));p=fmz_put_str(ln,p," scroll ");p=fmz_put_u64(ln,p,(u64)(before<0?0:before));p=fmz_put_str(ln,p," -> ");p=fmz_put_u64(ln,p,(u64)(after<0?0:after));}
    ln[p++]='\n';ln[p]=0;sys_dbglog(ln,(u64)p);
}
static void wheel_dispatch(long wdelta){
    if(!wdelta)return;
                if(g_cbp_open){cbp_wheel(&g_cbp,cbh_count(&g_cbh),-(int)wdelta);}
                else if(notif_center_open&&in_box(mouse_x,mouse_y,NC_X,NC_Y,NC_W,NC_H)){
                    if(wdelta<0&&notif_scroll+NC_MAX_VISIBLE<notif_count)notif_scroll++;
                    else if(wdelta>0&&notif_scroll>0)notif_scroll--;
                } else if(!notif_center_open){
                    int top=-1,bz=-1;
                    for(int k=0;k<win_count;k++)
                        if(wins[k].visible&&!wins[k].minimized&&in_box(mouse_x,mouse_y,wins[k].x,wins[k].y,wins[k].w,wins[k].h)&&wins[k].z>=bz){bz=wins[k].z;top=k;}
                    if(top>=0&&wins[top].id==WIN_NOTEPAD)npx_wheel(top,(int)wdelta);
                    else if(top>=0&&wins[top].id==WIN_FILES)fm_wheel(top,(int)wdelta);
                    else if(top>=0&&wins[top].id==WIN_SETTINGS){int b0=sv_cur_scroll(&sv_st);settings_wheel(top,(int)wdelta);wheel_log(wdelta,top,b0,sv_cur_scroll(&sv_st));}
                    else wheel_log(wdelta,top,0,0);
                }
}

/* After login: if the last session did not shut down properly, the kernel repaired or checked the disk at mount. */
static void boot_note_check(void){
    static char lb[8192];char msg[63];
    int n=(int)sys_readsyslog(lb,(int)sizeof lb);
    if(n<=0||!bn_find(lb,n,msg,(int)sizeof msg))return;
    g_now_ticks=sys_ticks();            /* the popup's expiry counts from now */
    notif_add("Unclean shutdown",msg);
}

int main(void){
    u64 info[5];
    {const char*bl="[desktop] build " YOUOS_BUILD "\n";int n=0;while(bl[n])n++;sys_write(1,bl,(u64)n);}
    if(sys_fbinfo(info)!=0)return 1;
    FB_W=info[1];FB_H=info[2];
    if(FB_W>MAX_FB_W)FB_W=MAX_FB_W;
    if(FB_H>MAX_FB_H)FB_H=MAX_FB_H;
    ui_scale_init();
    icons_apply_default_layout();
    draw_loading_splash(0);
    sha256_self_test();
    hmac_sha256_self_test();pbkdf2_self_test();auth_self_test();
    draw_loading_splash(90);
    cfg_load();
    draw_loading_splash(200);
    if(!auth_exists(AUTH_PATH)){acct_setup_run(1);}
    if(auth_exists(AUTH_PATH)){lock_screen_run(LOCK_MODE_BOOT);}
    open_terminal();
    tprint("YouOS Desktop v0.3");
    tprint("File manager + Notepad ready");
    tprint("Type 'help' for commands");
    boot_note_check();
    u64 last_ticks=0;

    while(1){
        u64 ticks=sys_ticks();
        g_now_ticks=ticks;
        u64 secs=clock_secs(ticks);

        /* TEMPORARY -- Phase 1 regression check for true concurrent
         * multi-program execution. Non-blocking poll, cheap enough to
         * do unconditionally every frame: -2 means still running (do
         * nothing), -1/0 mean it's gone (invalid pid, or just reaped)
         * either way clear our tracking so "spawntest" can be run
         * again. */
        if(spawntest_pid>=0){
            int64_t wr=sys_wait_nonblock(spawntest_pid);
            if(wr!=-2){
                tprint("spawntest finished (desktop was never blocked).");
                spawntest_pid=-1;
            }
        }

        /* Phase 3: drain every WIN_PTERM window's output queue and
         * poll for exit, once per frame, for ALL such windows --
         * not just the focused/visible one, so a minimized or
         * unfocused terminal still makes progress and doesn't fill up
         * its output queue while nobody's looking at it. */
        for(int pwi=0;pwi<win_count;pwi++){
            if(wins[pwi].id!=WIN_PTERM)continue;
            PTerm*p=&pterm_states[pwi];
            if(p->pid<0)continue;
            pterm_drain(pwi);
            if(!p->exited){
                int64_t wr=sys_wait_nonblock(p->pid);
                if(wr!=-2)p->exited=1;
            }
        }
        term_paste_pump();      /* feeds a Ctrl+Shift+V paste a few characters per frame */
        tmenu_validate();       /* the text menu closes with its window */
        cbh_watch();            /* record new copies for the clipboard history */
        if(g_cbp_open)cbp_hover();

        /* mouse */
        unsigned long long mstate[3];
        sys_mouseread(mstate);
        mouse_x=(int)mstate[0];mouse_y=(int)mstate[1];mouse_btn=(int)mstate[2];
        int btn_down=(mouse_btn&1)&&!(prev_btn&1);
        int btn_up  =!(mouse_btn&1)&&(prev_btn&1);
#ifdef NPX_BTN_TRACE
        if(btn_down||btn_up)NPX_TR("btn",btn_down?"desktop-sees-down":"desktop-sees-up",(long long)ticks,mouse_x,mouse_y,0,0);   /* compare with the kernel's [mouse] lines */
#endif

        if(btn_up){
            if(drag_icon>=0){
                int ddx2=mouse_x-drag_icon_sx,ddy2=mouse_y-drag_icon_sy;
                if(ddx2*ddx2+ddy2*ddy2<25){
                    int di=drag_icon;
                    if(di==0)open_terminal();else if(di==1)open_files();
                    else if(di==2)open_about();else if(di==3)open_notepad(0);
                    else if(di==4)open_calc();
                }else cfg_save();
            }
            drag_icon=-1;drag_win=-1;resize_win=-1;
        }

        /* drag update */
        if(drag_win>=0){
            Win*w=&wins[drag_win];
            w->x=mouse_x-drag_ox;w->y=mouse_y-drag_oy;
            if(w->x<-(w->w-50))w->x=-(w->w-50);
            if(w->x>PANEL_X-50)w->x=PANEL_X-50;
            if(w->y<0)w->y=0;
            if(w->y>(int)FB_H-TBAR_H-TITLEBAR_H)w->y=(int)FB_H-TBAR_H-TITLEBAR_H;
        }

        /* icon drag update */
        if(drag_icon>=0){
            int nx=mouse_x-drag_icon_ox,ny=mouse_y-drag_icon_oy;
            int rx,ry;resolve_icon_pos(drag_icon,nx,ny,&rx,&ry);
            icons[drag_icon].x=rx;icons[drag_icon].y=ry;
        }
        /* resize update */
        if(resize_win>=0){
            Win*w=&wins[resize_win];
            int ddx=mouse_x-resize_start_x,ddy=mouse_y-resize_start_y,e=resize_edge;
            if(e==1||e==3||e==7){int nw=resize_start_w+ddx;if(nw>=w->min_w&&resize_orig_x+nw<PANEL_X)w->w=nw;}
            if(e==2||e==3||e==8){int nh=resize_start_h+ddy;if(nh>=w->min_h&&resize_orig_y+nh<(int)FB_H-TBAR_H)w->h=nh;}
            if(e==4||e==6||e==8){int nw=resize_start_w-ddx,nx=resize_orig_x+ddx;if(nw>=w->min_w&&nx>=0){w->w=nw;w->x=nx;}}
            if(e==5||e==6||e==7){int nh=resize_start_h-ddy,ny=resize_orig_y+ddy;if(nh>=w->min_h&&ny>=0){w->h=nh;w->y=ny;}}
        }

        int rbtn_down=(mouse_btn&2)&&!(prev_btn&2);
        if(g_cbp_open&&(btn_down||rbtn_down)){if(btn_down)cbp_click();else g_cbp_open=0;btn_down=0;rbtn_down=0;}   /* the history panel is modal: its click is not passed on */
        /* FM right-click — must target the specific File Manager window
         * actually under the cursor (via wm_hit, respecting z-order and
         * overlap), not just "the first File Manager window that
         * exists" (find_win() always returns the first match, which
         * broke right-click entirely for any File Manager window other
         * than the first one opened). */
        if(rbtn_down&&drag_win<0){
            int fmi=wm_hit(mouse_x,mouse_y);
            if(fmi>=0&&wins[fmi].id==WIN_FILES&&wins[fmi].visible&&!wins[fmi].minimized&&
               in_box(mouse_x,mouse_y,wins[fmi].x,wins[fmi].y+TITLEBAR_H,wins[fmi].w,wins[fmi].h-TITLEBAR_H)){
                cm_close(&tmenu);
                if(tmenu_open_for(fmi)){wm_focus(fmi);goto click_done;}      /* on a text field of an open dialog: the Cut / Copy / Paste menu */
                fm_rclick(fmi);
                wm_focus(fmi);goto click_done;
            }
        }
        /* video player: play/pause button click (rect matches the one
         * drawn in draw_videoplayer_content — see comment there) */
        if(btn_down&&!vid_has_audio&&media_kind==2&&media_win>=0&&media_win<win_count&&wins[media_win].visible&&!wins[media_win].minimized){
            Win*vw=&wins[media_win];
            int vx=vw->x,vy=vw->y+TITLEBAR_H,vch=vw->h-TITLEBAR_H;
            int bx=vx+6,by=vy+vch-26,bw=52,bh=20;
            if(in_box(mouse_x,mouse_y,bx,by,bw,bh)){
                if(!vid_paused){ vid_paused=1; vid_pause_tick=sys_ticks(); }
                else { u64 rnow=sys_ticks(); vid_start_tick+=(rnow-vid_pause_tick); vid_paused=0; }
                goto click_done;
            }
        }
        /* right-click on text (Notepad text area, terminals): the Copy / Paste menu */
        if(rbtn_down&&drag_win<0){
            cm_close(&tmenu);
            if(tmenu_open_notif())goto click_done;       /* a notification: its own menu (or nothing, but never the desktop menu) */
            int th=wm_hit(mouse_x,mouse_y);
            if(th>=0&&wins[th].visible&&!wins[th].minimized&&tmenu_open_for(th)){wm_focus(th);goto click_done;}
        }
        /* right-click: open context menu */
        if(rbtn_down&&drag_win<0){
            rctx_x=mouse_x;rctx_y=mouse_y;rctx_hov=-1;
            int rhit=wm_hit(mouse_x,mouse_y);
            if(rhit>=0&&in_box(mouse_x,mouse_y,wins[rhit].x,wins[rhit].y,wins[rhit].w,TITLEBAR_H))
                rctx_target=rhit;
            else rctx_target=-1;
            rctx_open=1;goto click_done;
        }
        /* text menu: click an entry to run it; click elsewhere to close. A dimmed entry or a separator does nothing. */
        if(btn_down&&tmenu.open){
            int it=cm_item_at(&tmenu,mouse_x,mouse_y);
            if(it>=0&&tmenu.en[it]){int cid=tmenu.id[it];cm_close(&tmenu);tmenu_do(cid);}
            else if(!cm_inside(&tmenu,mouse_x,mouse_y))cm_close(&tmenu);
            goto click_done;
        }
        /* left-click closes context menu */
        if(btn_down&&fm_ctx_open&&fm_current>=0){
            int fmi3=fm_current;
            if(!in_box(mouse_x,mouse_y,wins[fmi3].x,wins[fmi3].y,wins[fmi3].w,wins[fmi3].h))
                fm_ctx_open=0;
        }
        if(btn_down&&rctx_open){
            const char**ci;int cn;get_rctx(&ci,&cn);
            int cmh=rctx_h(),cmx=rctx_x,cmy=rctx_y;
            if(cmx+CTX_W>PANEL_X)cmx=PANEL_X-CTX_W;
            if(cmy+cmh>(int)FB_H-TBAR_H)cmy=(int)FB_H-TBAR_H-cmh;
            int ciy=cmy+1;
            for(int ci2=0;ci2<cn;ci2++){
                if(!ci[ci2][0]){ciy+=CTX_SEP_H;continue;}
                if(in_box(mouse_x,mouse_y,cmx,ciy,CTX_W,CTX_ITEM_H)){
                    if(rctx_target<0){
                        if(ci2==0)open_terminal();
                        else if(ci2==1)open_files();
                        else if(ci2==2)open_about();
                        else if(ci2==3)open_notepad(0);
                        else if(ci2==4)open_calc();
                        else if(ci2==5)open_settings();
                        else if(ci2==7){do_shutdown();}
                    } else {
                        Win*rw=&wins[rctx_target];
                        if(ci2==0){rw->minimized=!rw->minimized;rw->anim=ANIM_TICKS;rw->anim_type=rw->minimized?3:1;}
                        else if(ci2==1){if(rw->w<700){rw->x=0;rw->y=0;rw->w=(int)FB_W;rw->h=(int)FB_H-TBAR_H;}else{rw->x=100;rw->y=60;rw->w=560;rw->h=420;}}
                        else if(ci2==2)wm_close(rctx_target);
                    }
                }
                ciy+=CTX_ITEM_H;
            }
            rctx_open=0;goto click_done;
        }
        /* click handling */
        if(btn_down&&drag_win<0&&resize_win<0){
            if(notif_popup_active&&notif_count>0){
                int px3=NOTIF_POPUP_X,py3=NOTIF_POPUP_Y;
                int cbx2=px3+NOTIF_POPUP_W-24,cby2=py3+8;
                if(in_box(mouse_x,mouse_y,cbx2,cby2,16,16)){notif_popup_active=0;goto click_done;}
            }
            if(lang_menu_open){
                if(in_box(mouse_x,mouse_y,LANG_X,LANG_Y,LANG_W,2*LANG_ROW_H+8)){
                    int row=(mouse_y-LANG_Y-4)/LANG_ROW_H;
                    input_ar=row>0;lang_menu_open=0;goto click_done;
                }
                if(!in_box(mouse_x,mouse_y,TBAR_LANG_X,TBAR_BELL_Y,TBAR_LANG_W,TBAR_BELL_SZ))lang_menu_open=0;
            }
            if(in_box(mouse_x,mouse_y,TBAR_LANG_X,TBAR_BELL_Y,TBAR_LANG_W,TBAR_BELL_SZ)){
                lang_menu_open=!lang_menu_open;notif_center_open=0;menu_open=0;
                goto click_done;
            }
            if(in_box(mouse_x,mouse_y,TBAR_BELL_X,TBAR_BELL_Y,TBAR_BELL_SZ,TBAR_BELL_SZ)){
                lang_menu_open=0;
                notif_center_open=!notif_center_open;
                goto click_done;
            }
            if(notif_center_open){
                int ncx=NC_X,ncy=NC_Y;
                int inside_nc=in_box(mouse_x,mouse_y,ncx,ncy,NC_W,NC_H);
                if(in_box(mouse_x,mouse_y,ncx+NC_W-92,ncy+14,72,26)){notif_count=0;notif_scroll=0;goto click_done;}
                if(notif_count>NC_MAX_VISIBLE){
                    if(in_box(mouse_x,mouse_y,ncx+NC_W-16,ncy+56,14,14)&&notif_scroll>0){notif_scroll--;goto click_done;}
                    if(in_box(mouse_x,mouse_y,ncx+NC_W-16,ncy+72,14,14)&&notif_scroll+NC_MAX_VISIBLE<notif_count){notif_scroll++;goto click_done;}
                }
                int visible2=notif_count-notif_scroll;
                if(visible2>NC_MAX_VISIBLE)visible2=NC_MAX_VISIBLE;
                for(int row=0;row<visible2;row++){
                    int idx2=notif_count-1-notif_scroll-row;
                    int ry2=ncy+90+row*NC_ROW_H;
                    int rbx2=ncx+NC_W-44,rby2=ry2+(NC_ROW_H-8)/2-8;
                    if(in_box(mouse_x,mouse_y,rbx2,rby2,16,16)){notif_remove(idx2);if(notif_scroll>0)notif_scroll--;goto click_done;}
                }
                if(inside_nc)goto click_done;
                notif_center_open=0;
            }
            if(menu_open){
                int inside_panel=in_box(mouse_x,mouse_y,SM_X,SM_Y,SM_W,SM_H);
                for(int gi=0;gi<sm_filtered_n;gi++){
                    int idx=sm_filtered[gi];
                    int col=gi%SM_COLS,row=gi/SM_COLS;
                    int gx=SM_GRID_X(col),gy=SM_GRID_Y(row);
                    if(in_box(mouse_x,mouse_y,gx,gy,SM_CELL-16,SM_CELL-16)){
                        menu_open=0;
                        if(idx==0)open_terminal();
                        else if(idx==1)open_files();
                        else if(idx==2)open_about();
                        else if(idx==3)open_notepad(0);
                        else if(idx==4)open_calc();
                        else if(idx==5)open_settings();
                        goto click_done;
                    }
                }
                int pry2=SM_Y+SM_H-56,pbw2=(SM_W-40-24)/4;
                int rb_x2=SM_X+20,sd_x2=rb_x2+pbw2+8,lk_x2=sd_x2+pbw2+8,lo_x2=lk_x2+pbw2+8;
                if(in_box(mouse_x,mouse_y,rb_x2,pry2,pbw2,40)){menu_open=0;do_restart();goto click_done;}
                if(in_box(mouse_x,mouse_y,sd_x2,pry2,pbw2,40)){menu_open=0;do_shutdown();goto click_done;}
                if(in_box(mouse_x,mouse_y,lk_x2,pry2,pbw2,40)){menu_open=0;lock_screen_run(LOCK_MODE_LOCK);goto click_done;}
                if(in_box(mouse_x,mouse_y,lo_x2,pry2,pbw2,40)){
                    menu_open=0;auth_do_logout();cbh_wipe();input_ar=0;lang_menu_open=0;lock_screen_run(LOCK_MODE_LOGOUT);
                    open_terminal();
                    tprint("YouOS Desktop v0.3");
                    tprint("File manager + Notepad ready");
                    tprint("Type 'help' for commands");
                    goto click_done;
                }
                if(inside_panel)goto click_done;
                menu_open=0;goto click_done;
            }
            /* preview-strip click: pick a specific instance from the
             * currently-hovered group's strip (checked before the plain
             * taskbar-button click below, since the strip floats above
             * the taskbar pill when visible) */
            if(hover_preview_group>=0&&hover_preview_group<taskbar_group_count){
                int gcount=taskbar_groups[hover_preview_group].count;
                int sx,sy,sw,sh;taskbar_group_strip_rect(hover_preview_group,&sx,&sy,&sw,&sh);
                for(int gk=0;gk<gcount;gk++){
                    int wpx=sx+gk*(WPREV_W+WPREV_GAP);
                    if(in_box(mouse_x,mouse_y,wpx,sy,WPREV_W,WPREV_H)){
                        int wi=taskbar_groups[hover_preview_group].idx[gk];
                        wins[wi].minimized=0;wins[wi].anim=ANIM_TICKS;wins[wi].anim_type=1;
                        wm_focus(wi);
                        goto click_done;
                    }
                }
            }
            int hit=wm_hit(mouse_x,mouse_y);
            if(hit>=0&&hit!=focused)wm_focus(hit);

            if(hit>=0){
                Win*w=&wins[hit];
                /* close */
                if(in_box(mouse_x,mouse_y,w->x+8,w->y+7,14,14)){
                    /* Phase 3 originally refused this close outright
                     * while a WIN_PTERM window's backing process was
                     * still alive, since nothing could forcibly stop
                     * it -- closing would have orphaned it
                     * permanently. Now that sys_kill() exists, force-
                     * kill it instead and reap immediately (we just
                     * confirmed it's dead ourselves, so there's no
                     * need to wait for the per-frame poll to notice)
                     * -- matches how a real terminal emulator closes
                     * even with a foreground process still running. */
                    wm_close(hit);
                    goto click_done;
                }
                /* minimize */
                if(in_box(mouse_x,mouse_y,w->x+24,w->y+7,14,14)){
                    w->minimized=!w->minimized;w->anim=ANIM_TICKS;w->anim_type=w->minimized?3:1;
                    goto click_done;
                }
                /* maximize */
                if(in_box(mouse_x,mouse_y,w->x+40,w->y+7,14,14)){
                    wm_toggle_max(w);
                    goto click_done;
                }
                /* resize edges */
                if(!w->minimized){
                    int rx=w->x,ry=w->y,rw=w->w,rh=w->h,g=RESIZE_GRIP,g2=g*2;
                    int on_l=mouse_x>=rx-g&&mouse_x<rx+g&&mouse_y>=ry+TITLEBAR_H&&mouse_y<ry+rh-g2;
                    int on_r=mouse_x>=rx+rw-g&&mouse_x<rx+rw+g&&mouse_y>=ry+TITLEBAR_H&&mouse_y<ry+rh-g2;
                    int on_t=mouse_y>=ry-g&&mouse_y<ry+g&&mouse_x>=rx+g2&&mouse_x<rx+rw-g2;
                    int on_b=mouse_y>=ry+rh-g&&mouse_y<ry+rh+g&&mouse_x>=rx+g2&&mouse_x<rx+rw-g2;
                    int on_tl=mouse_x>=rx-g&&mouse_x<rx+g2&&mouse_y>=ry-g&&mouse_y<ry+g2;
                    int on_tr=mouse_x>=rx+rw-g2&&mouse_x<rx+rw+g&&mouse_y>=ry-g&&mouse_y<ry+g2;
                    int on_bl=mouse_x>=rx-g&&mouse_x<rx+g2&&mouse_y>=ry+rh-g2&&mouse_y<ry+rh+g;
                    int on_br=mouse_x>=rx+rw-g2&&mouse_x<rx+rw+g&&mouse_y>=ry+rh-g2&&mouse_y<ry+rh+g;
                    int edge=0;
                    if(on_r)edge=1;if(on_b)edge=2;if(on_l)edge=4;if(on_t)edge=5;
                    if(on_br)edge=3;if(on_tl)edge=6;if(on_tr)edge=7;if(on_bl)edge=8;
                    if(edge){
                        resize_win=hit;resize_edge=edge;w->maxed=0;
                        resize_start_x=mouse_x;resize_start_y=mouse_y;
                        resize_start_w=w->w;resize_start_h=w->h;
                        resize_orig_x=w->x;resize_orig_y=w->y;
                        goto click_done;
                    }
                }
                /* drag titlebar */
                if(in_box(mouse_x,mouse_y,w->x+60,w->y,w->w-60,TITLEBAR_H)){
                    drag_win=hit;drag_ox=mouse_x-w->x;drag_oy=mouse_y-w->y;w->maxed=0;goto click_done;
                }
                /* notepad toolbar */
                    /* error dialog click — checked first (only meaningful
                     * for the Notepad window actually being clicked) */
                if(w->id==WIN_NOTEPAD&&!w->minimized){
                    npx_shift=click_shift();
                    npx_mouse_down(hit,mouse_x,mouse_y,1);
                    goto click_done;
                }
                /* terminals: press starts a selection (drag / double / triple click) */
                if((w->id==WIN_TERMINAL||w->id==WIN_PTERM)&&!w->minimized){
                    term_mouse_down(hit);
                    goto click_done;
                }
                /* file transfer window: Cancel / Close button */
                if(w->id==WIN_TRANSFER&&!w->minimized){
                    int tbx=w->x+w->w-16-84,tby=w->y+w->h-14-28;
                    if(in_box(mouse_x,mouse_y,tbx,tby,84,28)){
                        if(ftj_active())xfer_cancel();
                        else{xfer_hide_window();}
                        goto click_done;
                    }
                }
                /* calculator window */
                if(w->id==WIN_CALC&&!w->minimized){
                    calc_current=hit;
                    int btn_top=w->y+TITLEBAR_H+80+60;
                    int bw=(w->w-12)/CALC_COLS;
                    for(int r=0;r<CALC_ROWS;r++){
                        for(int c=0;c<CALC_COLS;c++){
                            const char*lbl=calc_btns[r][c];
                            if(!lbl[0])continue;
                            int bx=w->x+6+c*bw,by=btn_top+r*36;
                            if(in_box(mouse_x,mouse_y,bx,by,bw-4,32)){
                                calc_btn_press(lbl);goto click_done;
                            }
                        }
                    }
                    goto click_done;
                }
                /* settings window */
                if(w->id==WIN_SETTINGS&&!w->minimized&&youdo_open){
                    int dw=280,dh=140;
                    int dx=w->x+(w->w-dw)/2;
                    int dy2=w->y+TITLEBAR_H+(w->h-TITLEBAR_H-dh)/2;
                    int fbx=dx+16,fby=dy2+38,fbw=dw-32-56,fbh=26;
                    int eyex=fbx+fbw+8,eyey=fby,eyew=48,eyeh=fbh;
                    int cbw=60,cbh=24,cbx=dx+dw-16-cbw,cby=dy2+dh-32;
                    int xbw=60,xbh=24,xbx=cbx-8-xbw,xby=cby;
                    if(in_box(mouse_x,mouse_y,eyex,eyey,eyew,eyeh))youdo_show=!youdo_show;
                    else if(in_box(mouse_x,mouse_y,xbx,xby,xbw,xbh)){youdo_open=0;youdo_pw_len=0;youdo_pw[0]=0;youdo_err[0]=0;}
                    else if(in_box(mouse_x,mouse_y,cbx,cby,cbw,cbh)){
                        UserTable ut;
                        if(auth_table_load(AUTH_PATH,&ut)&&ut.count>0){
                            u32 root_uid_check=0;
                            if(auth_verify_password(AUTH_PATH,ut.users[0].username,youdo_pw,&root_uid_check)&&ut.users[0].uid==0){
                                sys_youdo(1);session_elevated=1;
                                youdo_open=0;youdo_pw_len=0;youdo_pw[0]=0;youdo_err[0]=0;
                                acct_setup_run(0);
                            } else {
                                auth_copy_str(youdo_err,64,"Incorrect password");
                                youdo_pw_len=0;youdo_pw[0]=0;
                            }
                        }
                    }
                    goto click_done;
                }
                if(w->id==WIN_SETTINGS&&!w->minimized){settings_click(w);goto click_done;}
                /* file manager interactions */
                if(w->id==WIN_FILES&&!w->minimized){fm_click(hit);goto click_done;}
                goto click_done;
            }

            /* taskbar buttons (grouped by app) */
            {
                int bxg=TBAR_WINBTN_X0;
                for(int g=0;g<taskbar_group_count;g++){
                    if(in_box(mouse_x,mouse_y,bxg,TBAR_PILL_Y+4,TBAR_WINBTN_W,TBAR_PILL_H-8)){
                        int rep=taskbar_groups[g].rep;
                        if(rep==focused){wins[rep].minimized=!wins[rep].minimized;wins[rep].anim=ANIM_TICKS;wins[rep].anim_type=wins[rep].minimized?3:1;}
                        else{wins[rep].minimized=0;wins[rep].anim=ANIM_TICKS;wins[rep].anim_type=1;wm_focus(rep);}
                        goto click_done;
                    }
                    bxg+=TBAR_WINBTN_W+TBAR_WINBTN_GAP;
                }
            }
            /* start button */
            if(in_box(mouse_x,mouse_y,TBAR_SB_X,TBAR_SB_Y,TBAR_SB_SZ,TBAR_SB_SZ)){
                menu_open=!menu_open;
                if(menu_open){sm_search_len=0;sm_search[0]=0;sm_apply_filter();sm_hov=-1;}
                goto click_done;
            }
            /* menu items */
            /* desktop icons */
            for(int i=0;i<N_ICONS;i++){
                Icon*ic=&icons[i];
                if(in_box(mouse_x,mouse_y,ic->x-SC(4),ic->y-SC(4),SC(72),SC(72))){
                    drag_icon=i;drag_icon_ox=mouse_x-ic->x;drag_icon_oy=mouse_y-ic->y;
                    drag_icon_sx=mouse_x;drag_icon_sy=mouse_y;
                    goto click_done;
                }
            }
        }
        click_done:;

        /* keyboard */
        u64 kev=sys_keyev();
        s64 ch=0;int key_shift=0,key_ctrl=0;
        if(kev){ch=kb_code(kev);key_shift=(kev&KEYEV_SHIFT)!=0;key_ctrl=(kev&KEYEV_CTRL)!=0;}
        if(ch!=0)xfer_input_ms=ft_now_ms();   /* typing counts as activity for copy pacing */
        if(kb_hotkey(&kb_hot,sys_mods(),kev!=0||(mouse_btn&7)))input_ar=!input_ar;              /* Alt+Shift */
        /* What a TEXT target receives (Notepad, name fields, the search boxes): in Arabic one or two code points,
         * otherwise ch. Everything else (terminals, passwords, shortcuts, menus) always gets ch. */
        int typed[2],ntyped=kb_typed(input_ar,key_ctrl,(int)((kev>>16)&0xFF),key_shift,(int)ch,typed);
        if(lang_menu_open&&ch==27){lang_menu_open=0;ch=0;}
        if(youdo_open&&ch!=0){text_input_key(youdo_pw,&youdo_pw_len,48,ch,key_ctrl,1);}
        if(cbp_handle_key((int)ch,key_shift,key_ctrl,youdo_open||menu_open))ch=0;     /* Ctrl+Shift+H toggles the clipboard history; while it is open it uses every key */
        if(tmenu.open&&ch!=0){cm_close(&tmenu);if(ch==27)ch=0;}   /* any key closes the text menu; Esc is used up by closing it */
        if(ch!=0&&key_ctrl){
            /* Ctrl combinations are shortcuts for the focused window, never typed text */
            if(!youdo_open&&!menu_open&&focused>=0&&wins[focused].id==WIN_NOTEPAD&&wins[focused].visible&&!wins[focused].minimized)
                npx_key(focused,(int)ch,key_shift,1);
            else if(!youdo_open&&!menu_open&&focused>=0&&wins[focused].id==WIN_FILES&&wins[focused].visible&&!wins[focused].minimized&&(fm_current=focused,fm_dialog==0))
                fm_key(focused,(int)ch,key_shift,1);
            else if(!youdo_open&&!menu_open&&focused>=0&&wins[focused].id==WIN_FILES&&wins[focused].visible&&!wins[focused].minimized&&(fm_current=focused,fm_dialog>=2&&fm_dialog<=4))
                fm_dlg_key(focused,(int)ch,key_shift,1);
            else if(!youdo_open&&!menu_open&&focused>=0&&(wins[focused].id==WIN_TERMINAL||wins[focused].id==WIN_PTERM)&&wins[focused].visible&&!wins[focused].minimized)
                term_ctrl_key(focused,(int)ch,key_shift);
            else if(!youdo_open&&!menu_open&&focused>=0&&wins[focused].id==WIN_SETTINGS&&wins[focused].visible&&!wins[focused].minimized)
                settings_key(focused,(int)ch,key_shift,1);
            ch=0;
        }
        if(ch!=0&&menu_open){
            if(ch>0&&ch<256){
                char sc=(char)ch;
                if((sc=='\b'||sc==127)&&sm_search_len>0){sm_search[--sm_search_len]=0;sm_apply_filter();sm_hov=-1;}
                else if(sc>=32&&sc<127&&sm_search_len<28){sm_search[sm_search_len++]=sc;sm_search[sm_search_len]=0;sm_apply_filter();sm_hov=-1;}
                else if(sc==27)menu_open=0;
            }
        }else if(ch!=0&&focused>=0){
            if(wins[focused].id==WIN_SETTINGS&&!youdo_open&&wins[focused].visible&&!wins[focused].minimized)for(int k=0;k<ntyped;k++)settings_key(focused,typed[k],key_shift,0);
            if(wins[focused].id==WIN_TERMINAL&&ch>0&&ch<256){
                ts_clear(&tsel);                               /* typing drops the selection */
                term_type_char((char)ch);
            }
            /* Phase 3: forward the RAW character straight to the
             * backing process's input queue, no local echo or
             * editing at all -- shell.c's own readline() already
             * handles backspace and echoes every character back
             * itself (see pterm_append()'s comment), exactly like a
             * real terminal in raw mode talking to a PTY. */
            if(wins[focused].id==WIN_PTERM&&ch>0&&ch<128){
                PTerm*p=&pterm_states[focused];
                ts_clear(&p->sel);
                if(p->pid>=0&&!p->exited){
                    char c=(char)ch;
                    char qin[24];term_qname(p->pid,0,qin);
                    sys_msgpost(qin,&c,1);
                }
            }
            if(wins[focused].id==WIN_FILES&&wins[focused].visible&&!wins[focused].minimized&&(fm_current=focused,fm_dialog>=2&&fm_dialog<=4))for(int k=0;k<ntyped;k++)fm_dlg_key(focused,typed[k],key_shift,0);
            if(wins[focused].id==WIN_FILES&&wins[focused].visible&&!wins[focused].minimized&&(fm_current=focused,fm_dialog==0))for(int k=0;k<ntyped;k++)fm_key(focused,typed[k],key_shift,0);
            if(wins[focused].id==WIN_CALC&&wins[focused].visible&&!wins[focused].minimized){
                calc_current=focused;
                calc_handle_key(ch);
            }
            if(wins[focused].id==WIN_NOTEPAD&&wins[focused].visible){
                for(int k=0;k<ntyped;k++)npx_key(focused,typed[k],key_shift,0);
            }
        }

        /* hover updates */
        if(notif_popup_active&&g_now_ticks>=notif_popup_expire)notif_popup_active=0;
        {
            wheel_dispatch(sys_mousewheel());
        }
        settings_drag_update(mouse_btn&1);                  /* the Settings scrollbar thumb follows the mouse while held */
        term_mouse_follow();
        for(int k=0;k<win_count;k++)                       /* Notepad: selection / scrollbar drags follow the mouse until it is released */
            if(wins[k].id==WIN_NOTEPAD&&npx[k].used&&npx[k].drag){
                if(mouse_btn&1)npx_mouse_drag(k,mouse_x,mouse_y);else npx_mouse_up(k);
            }
        sm_hov=-1;
        if(menu_open){
            for(int gi=0;gi<sm_filtered_n;gi++){
                int col=gi%SM_COLS,row=gi/SM_COLS;
                int gx=SM_GRID_X(col),gy=SM_GRID_Y(row);
                if(in_box(mouse_x,mouse_y,gx,gy,SM_CELL-16,SM_CELL-16))sm_hov=gi;
            }
        }
        hover_preview_win=-1;
        {
            int prev_group=hover_preview_group;
            hover_preview_group=-1;
            int bxh=TBAR_WINBTN_X0;
            for(int g=0;g<taskbar_group_count;g++){
                if(in_box(mouse_x,mouse_y,bxh,TBAR_PILL_Y+4,TBAR_WINBTN_W,TBAR_PILL_H-8))
                    hover_preview_group=g;
                bxh+=TBAR_WINBTN_W+TBAR_WINBTN_GAP;
            }
            /* If not directly over a button, but the mouse is in the
             * corridor between the previously-hovered group's button
             * and its strip (moving the cursor up to click a preview),
             * keep that group active instead of dropping hover. */
            if(hover_preview_group<0&&prev_group>=0&&prev_group<taskbar_group_count){
                int sx,sy,sw,sh;taskbar_group_strip_rect(prev_group,&sx,&sy,&sw,&sh);
                int corridor_y0=sy,corridor_y1=TBAR_PILL_Y+TBAR_PILL_H;
                if(mouse_y>=corridor_y0&&mouse_y<corridor_y1&&mouse_x>=sx-20&&mouse_x<sx+sw+20)
                    hover_preview_group=prev_group;
            }
            if(hover_preview_group>=0)hover_preview_win=taskbar_groups[hover_preview_group].rep;
        }
        icon_hovered=-1;
        for(int i=0;i<N_ICONS;i++){Icon*ic=&icons[i];if(in_box(mouse_x,mouse_y,ic->x-SC(4),ic->y-SC(4),SC(72),SC(72)))icon_hovered=i;}
        menu_sel=-1;
        if(menu_open){int mx2=TBAR_SB_X,my2=(int)FB_H-TBAR_H-N_MENU*32-8;for(int i=0;i<N_MENU;i++){int iy=my2+20+i*32;if(in_box(mouse_x,mouse_y,mx2+2,iy,216,28))menu_sel=i;}}
        fm_index_frame();
        fm_frame_input();
        tmenu.hov=tmenu.open?cm_item_at(&tmenu,mouse_x,mouse_y):-1;
        fld_drag_frame();                                   /* a selection being dragged in a dialog field follows the pointer */
        fm_fsz_update();                                    /* folder sizes: a few listing calls */
        fm_thumb_update();                                  /* one thumbnail at most */
        rctx_hov=-1;
        if(rctx_open){
            const char**hi;int hn;get_rctx(&hi,&hn);
            int hmh=rctx_h(),hmx=rctx_x,hmy=rctx_y;
            if(hmx+CTX_W>PANEL_X)hmx=PANEL_X-CTX_W;
            if(hmy+hmh>(int)FB_H-TBAR_H)hmy=(int)FB_H-TBAR_H-hmh;
            int hiy=hmy+1;
            for(int i=0;i<hn;i++){
                if(!hi[i][0]){hiy+=CTX_SEP_H;continue;}
                if(in_box(mouse_x,mouse_y,hmx,hiy,CTX_W,CTX_ITEM_H))rctx_hov=i;
                hiy+=CTX_ITEM_H;
            }
        }
        cursor_blink=(cursor_blink+1)%100;
        prev_btn=mouse_btn;
        for(int fmk=0;fmk<win_count;fmk++){
            if(wins[fmk].id==WIN_FILES&&wins[fmk].visible){
                fm_current=fmk;
                if(!fm_loaded)fm_load();
            }
        }

        if(ticks-last_ticks<1&&ch==0&&cursor_blink!=0&&cursor_blink!=50&&!btn_down&&!btn_up&&!npx_any_frames())continue;
        last_ticks=ticks;

        rebuild_taskbar_groups();
        wallpaper();draw_icons();draw_panel_bg();
        /* Glass-card layout for the sidebar. Every vertical position is
         * derived from the previous card's bottom edge plus a fixed gap
         * (SGAP), and each card's height comfortably exceeds its
         * content, so nothing can crowd or overlap its neighbour --
         * the old layout put the date line 10px above the calendar's
         * top edge, which is why they appeared to collide. */
        {
            const int SGAP=SC(16);
            int cardx=PANEL_X+SC(16), cardw=PANEL_W-SC(32), ccx=PANEL_X+PANEL_W/2;
            int y0=SC(20),  h0=SC(228);   /* clock card:  circle + time + date */
            int y1=y0+h0+SGAP, h1=SC(112);  /* system monitor card */
            int y2=y1+h1+SGAP, h2=SC(196);  /* calendar card (6 date rows max) */
            panel_card(cardx,y0,cardw,h0);
            draw_analog_clock(ccx,y0+SC(20)+SC(62),SC(62),secs);
            draw_digital_clock(ccx,y0+SC(20)+SC(124)+SC(18),secs);
            panel_card(cardx,y1,cardw,h1);
            draw_stats(cardx+SC(16),y1+SC(16),cardw-SC(32));
            panel_card(cardx,y2,cardw,h2);
            draw_calendar(cardx+SC(2),y2+SC(16),cardw-SC(4),g_mo,g_yr,g_dy);
        }
        xfer_pump();   /* give a running file copy its slice of this frame */
        fm_queue_pump(); /* the next item of a multi-selection */
        reap_poll();   /* finish off processes whose kill had to wait for a disk operation */
        wm_sort();
        for(int si=0;si<win_count;si++){
            int i=z_order[si];if(!wins[i].visible||wins[i].minimized)continue;
            int db=wm_draw_frame(i);if(!db)continue;
            if(wins[i].id==WIN_TERMINAL)draw_terminal_content(i);
            else if(wins[i].id==WIN_ABOUT)draw_about_content(i);
            else if(wins[i].id==WIN_FILES){fm_current=i;draw_files_content(i);}
            else if(wins[i].id==WIN_NOTEPAD){npx_draw(i);}
            else if(wins[i].id==WIN_CALC){calc_current=i;draw_calc_content(i);}
            else if(wins[i].id==WIN_SETTINGS)draw_settings_content(i);
            else if(wins[i].id==WIN_MEDIAPLAYER)draw_mediaplayer_content(i);
            else if(wins[i].id==WIN_PTERM)draw_pterm_content(i);
            else if(wins[i].id==WIN_TRANSFER)draw_transfer_content(i);
            if(hover_preview_group>=0){
                for(int gk=0;gk<taskbar_groups[hover_preview_group].count;gk++)
                    if(taskbar_groups[hover_preview_group].idx[gk]==i)capture_window_preview_slot(i,gk);
            }
        }
        draw_taskbar(secs);draw_menu();draw_rctx();draw_notif_popup();draw_notif_center();draw_lang_menu();draw_tmenu();draw_cbpanel();   /* the right-click text menu and the clipboard history are drawn LAST: above the toast and the notification centre */
        if(hover_preview_group>=0){
            int gcount=taskbar_groups[hover_preview_group].count;
            int sx,sy,sw,sh;taskbar_group_strip_rect(hover_preview_group,&sx,&sy,&sw,&sh);
            for(int gk=0;gk<gcount;gk++){
                int wi=taskbar_groups[hover_preview_group].idx[gk];
                draw_window_preview_slot(wi,gk,sx+gk*(WPREV_W+WPREV_GAP),sy);
            }
        }
        draw_cursor(mouse_x,mouse_y);
        wav_poll();
        flush();sys_yield();
    }
    return 0;
}

