/* Opens a file, decodes its video stream and counts the pictures: the smallest thing that pulls in what the player
 * needs. Not built by the OS Makefile (see build.sh). */
#include <stdio.h>
#include <sched.h>
#include <time.h>
#include "libavformat/avformat.h"
#include "libavcodec/avcodec.h"

/* Not in YouOS's library: FFmpeg asks how many processors it may use. One, until it is built with threads. */
int __sched_cpucount(size_t size, const cpu_set_t* set) { (void)size; (void)set; return 1; }

static long long now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

int main(int argc, char** argv) {
    AVFormatContext* f = 0;
    const AVCodec* dec = 0;
    if (argc < 2 || avformat_open_input(&f, argv[1], 0, 0) < 0) { puts("probe: cannot open"); return 1; }
    avformat_find_stream_info(f, 0);
    int v = av_find_best_stream(f, AVMEDIA_TYPE_VIDEO, -1, -1, &dec, 0);
    if (v < 0) { puts("probe: no video stream"); return 2; }
    AVCodecContext* c = avcodec_alloc_context3(dec);
    avcodec_parameters_to_context(c, f->streams[v]->codecpar);
    c->thread_count = 1;
    if (avcodec_open2(c, dec, 0) < 0) { puts("probe: cannot start the decoder"); return 3; }
    AVPacket* p = av_packet_alloc();
    AVFrame* fr = av_frame_alloc();
    int n = 0;
    long long t0 = now_ms();
    while (n < 300 && av_read_frame(f, p) >= 0) {
        if (p->stream_index == v && avcodec_send_packet(c, p) >= 0)
            while (avcodec_receive_frame(c, fr) >= 0) n++;
        av_packet_unref(p);
    }
    long long ms = now_ms() - t0;
    printf("probe: %s %dx%d, %d pictures in %lld ms = %lld per second\n", dec->name, c->width, c->height, n, ms,
           ms > 0 ? n * 1000LL / ms : 0);
    av_frame_free(&fr); av_packet_free(&p); avcodec_free_context(&c); avformat_close_input(&f);
    return 0;
}
