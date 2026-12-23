#ifndef BOOTNOTE_H
#define BOOTNOTE_H
/* Find this boot's repair note in the system log: the last "[RECOVERY][ticks] text" line AFTER the last "=== boot" marker
 * (the log also holds earlier boots). Returns 1 and copies the text into out. */
static int bn_starts(const char*s,int n,const char*w){int i=0;for(;w[i];i++)if(i>=n||s[i]!=w[i])return 0;return 1;}
static int bn_find(const char*log,int n,char*out,int cap){
    int found=0;
    for(int a=0;a<n;){
        int b=a;while(b<n&&log[b]!='\n')b++;
        if(bn_starts(log+a,b-a,"=== boot"))found=0;
        else if(bn_starts(log+a,b-a,"[RECOVERY][")){
            int q=a+11;while(q<b&&log[q]!=']')q++;
            q+=2;
            if(q<b){int k=0;while(q<b&&k<cap-1)out[k++]=log[q++];out[k]=0;found=1;}
        }
        a=b+1;
    }
    return found;
}
#endif
