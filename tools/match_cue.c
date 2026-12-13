// Normalized correlation of first differences. Input is one 100 ms
// reference clip and a mono recording, both signed little-endian PCM.
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include <string.h>

enum { MAX_RATE=13000 };
static float audio[MAX_RATE*56], cue[MAX_RATE/10];

static int sample(void) {
    int lo=getchar(),hi=getchar();
    return hi<0 ? 0 : (int16_t)((hi<<8)|lo);
}

static float differences(float *dest,int n) {
    float power=0;
    int prev=sample();
    for (int i=0;i<n;i++) {
        int now=sample();
        dest[i]=(float)(now-prev);
        power+=dest[i]*dest[i];
        prev=now;
    }
    return power;
}

int main(int argc,char **argv) {
    if (argc>2 || (argc==2 && strcmp(argv[1],"--swing"))) return 1;
    int rate=argc==2?11025:13000;
    int width=rate/10,length=rate*56;
    float threshold=argc==2?.20f:.18f;
    float energy=differences(cue,width);
    differences(audio,length-1);
    if (feof(stdin) || ferror(stdin) || energy<=0) return 1;
    double window=0;
    for (int j=0;j<width;j++) window+=audio[j]*audio[j];
    // Refine within one template length, then suppress the rest of the
    // 200 ms cluster. A second, louder transient after the template
    // ends must not move the timestamp of an already detected onset.
    int best=-1,next=0;
    float peak=threshold;
    for (int i=0;i<length-width;i++) {
        if (best>=0 && i-best>width) {
            printf("%d %.4f\n",best,peak);
            next=best+rate/5;
            best=-1;
            peak=threshold;
        }
        float dot=0;
        for (int j=0;j<width;j++) dot+=cue[j]*audio[i+j];
        float score=dot/sqrtf(energy*(float)fmax(1,window));
        if (i>=next && score>peak) { peak=score; best=i; }
        window+=(double)(audio[i+width]*audio[i+width])-(double)(audio[i]*audio[i]);
    }
    if (best>=0) printf("%d %.4f\n",best,peak);
    return 0;
}
