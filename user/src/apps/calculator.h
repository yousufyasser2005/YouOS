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

