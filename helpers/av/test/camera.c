/* Loaded before libc: makes /dev/fake-yuyv, /dev/fake-nv12 and /dev/fake-mjpeg look like cameras.
   After 90 pictures /dev/fake-nv12 is pulled out. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/timerfd.h>
#include <unistd.h>

enum { W = 640, H = 480, N = 4, ROOM = W * H * 2 };
static int cam = -1, count, queue[64], in, out;
static unsigned kind;
static unsigned char *buf[N], *jpeg;
static size_t jpeg_size;

__attribute__((constructor)) static void load(void)
{
    const char* p = getenv("FAKE_JPEG");
    FILE* f = p ? fopen(p, "rb") : NULL;
    if (!f) return;
    jpeg = malloc(ROOM);
    jpeg_size = fread(jpeg, 1, ROOM, f);
    fclose(f);
}

static int fake(const char* p)
{
    if (strncmp(p, "/dev/fake-", 10)) return -1;
    kind = !strcmp(p + 10, "yuyv") ? V4L2_PIX_FMT_YUYV : !strcmp(p + 10, "nv12") ? V4L2_PIX_FMT_NV12 : V4L2_PIX_FMT_MJPEG;
    in = out = count = 0;
    return cam = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
}

int open(const char* p, int flags, ...)
{
    int fd = fake(p);
    if (fd >= 0) return fd;
    va_list a;
    va_start(a, flags);
    int mode = va_arg(a, int);
    va_end(a);
    return ((int (*)(const char*, int, ...))dlsym(RTLD_NEXT, "open"))(p, flags, mode);
}
int __open_2(const char* p, int flags)
{
    int fd = fake(p);
    return fd >= 0 ? fd : ((int (*)(const char*, int))dlsym(RTLD_NEXT, "__open_2"))(p, flags);
}

void* mmap(void* at, size_t n, int prot, int flags, int fd, off_t off)
{
    static void* (*real)(void*, size_t, int, int, int, off_t);
    if (!real) real = dlsym(RTLD_NEXT, "mmap");
    if (fd < 0 || fd != cam) return real(at, n, prot, flags, fd, off);
    return buf[off / ROOM] = real(NULL, ROOM, prot, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
}

static void draw(unsigned char* p)
{
    /* red is 81 90 240, blue 41 240 110 */
    if (kind == V4L2_PIX_FMT_YUYV)
        for (int i = 0; i < W * H / 2; ++i) memcpy(p + 4 * i, i % (W / 2) < W / 4 ? "\x51\x5a\x51\xf0" : "\x29\xf0\x29\x6e", 4);
    else if (kind == V4L2_PIX_FMT_NV12) {
        for (int i = 0; i < W * H; ++i) p[i] = i % W < W / 2 ? 81 : 41;
        for (int i = 0; i < W * H / 4; ++i) memcpy(p + W * H + 2 * i, i % (W / 2) < W / 4 ? "\x5a\xf0" : "\xf0\x6e", 2);
    }
    else memcpy(p, jpeg, jpeg_size);
}

int ioctl(int fd, unsigned long what, ...)
{
    va_list a;
    va_start(a, what);
    void* p = va_arg(a, void*);
    va_end(a);
    if (fd < 0 || fd != cam) return ((int (*)(int, unsigned long, ...))dlsym(RTLD_NEXT, "ioctl"))(fd, what, p);
    struct v4l2_buffer* b = p;
    struct itimerspec t = {{0, 33000000}, {0, 1000000}}, none = {{0, 0}, {0, 0}};
    switch (what) {
    case VIDIOC_QUERYCAP: {
        struct v4l2_capability* c = p;
        strcpy((char*)c->card, "Fake camera");
        c->capabilities = V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_STREAMING;
        return 0;
    }
    case VIDIOC_ENUM_FMT:
        if (((struct v4l2_fmtdesc*)p)->index) return errno = EINVAL, -1;
        ((struct v4l2_fmtdesc*)p)->pixelformat = kind;
        return 0;
    case VIDIOC_S_FMT: {
        struct v4l2_pix_format* f = &((struct v4l2_format*)p)->fmt.pix;
        f->width = W;
        f->height = H;
        f->pixelformat = kind;
        f->bytesperline = kind == V4L2_PIX_FMT_YUYV ? 2 * W : kind == V4L2_PIX_FMT_NV12 ? W : 0;
        return 0;
    }
    case VIDIOC_S_PARM: return 0;
    case VIDIOC_REQBUFS: ((struct v4l2_requestbuffers*)p)->count = N; return 0;
    case VIDIOC_QUERYBUF: b->length = ROOM; b->m.offset = b->index * ROOM; return 0;
    case VIDIOC_QBUF: queue[in++ % 64] = b->index; return 0;
    case VIDIOC_STREAMON: return timerfd_settime(fd, 0, &t, NULL);
    case VIDIOC_STREAMOFF: return timerfd_settime(fd, 0, &none, NULL);
    case VIDIOC_DQBUF: {
        unsigned long long n;
        if (read(fd, &n, 8) != 8 || in == out) return errno = EAGAIN, -1;
        if (kind == V4L2_PIX_FMT_NV12 && ++count > 90) return errno = ENODEV, -1;
        b->index = queue[out++ % 64];
        b->flags = V4L2_BUF_FLAG_MAPPED;
        b->bytesused = kind == V4L2_PIX_FMT_MJPEG ? jpeg_size : kind == V4L2_PIX_FMT_NV12 ? W * H * 3 / 2 : ROOM;
        draw(buf[b->index]);
        return 0;
    }
    }
    return errno = EINVAL, -1;
}
