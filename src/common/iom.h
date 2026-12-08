/*
 * iom.h - a minimal io-media client: play files on a mixer output without
 * spawning the unit's testapp-file.
 *
 * No library: testapp-file (efs-system bin/, NEEDED only libc.so.2) drives
 * io-media with open/devctl/read on a graph file under
 * /dev/io-media/graphs/, and this does the same. The devctl codes and
 * payloads are read from its disassembly (P1001 efs-system), not from any
 * header:
 *   create   open(".../trackplayer/<name>", O_RDWR|O_CREAT|O_EXCL, 0626),
 *            FD_CLOEXEC, devctl 0xC0040F00 {int 1}         sub_8041500
 *   speed    devctl 0x80040F0B {int 1000}                   sub_8041B60
 *   time     devctl 0x80040F0C {int ms}: TIME event period  sub_8041FC0
 *   output   devctlv 0x80080F20 {int 1}{url\0} -> output id
 *            in dev_info                                    sub_80417C0
 *   volume   devctlv 0x80080F22 {int output}{u8 volume,
 *            balance 50, fade 50, 0}                        sub_8041BE0
 *   input    devctlv 0x80040F01 {u64 track}{url\0}          sub_80418C0
 *   detach   devctl 0xF02 (the input, after INPUT_EOF)      sub_8041920
 *   play     devctl 0xF06                                   sub_8041AE0
 *   errinfo  devctl 0x40100F11 -> {u32 iom_errno, u32 type,
 *            u64 value}                                     sub_8041780
 *   events   _IO_READ with xtype _IO_XFLAG_BLOCK (0x8000);
 *            here _IO_XFLAG_NONBLOCK (0x4000), EAGAIN = none sub_8042CE0
 * The video devctls are from io-media-nvidia's own dcmd table (0x08284560:
 * code, name, handler; the length must match the code), handled by the
 * trackplayer graph's video ops (0x0827eee0):
 *   GETVIDEOSTATUS     0x400C0FA1 -> {u32 width, u32 height, u16 aspect
 *                      num, u16 den}: 235/100, 16/9, 166/100, 4/3 or w/h
 *                      (0x08069dc0); refused unless the graph plays
 *   SETVIDEOPROPERTIES 0x80340FA2 {u32 flags, s32 src x1 y1 x2 y2, s32 dst
 *                      x1 y1 x2 y2, 4 words kept}: flags bit 0 = auto
 *                      scale; otherwise the renderer's custom zoom rect,
 *                      coordinates on a 720x480 grid (0x0806a09c ->
 *                      0x081163c0)
 *   GETVIDEOINFO       0x40440FA3 -> 68 bytes (0x0806a3e8), not decoded
 * Closing the fd destroys the graph. devctl returns EOK or an errno
 * value; so do these.
 */
#ifndef COMMON_IOM_H
#define COMMON_IOM_H

#include "types.h"

/* Event types (testapp-file's switch at 0x8040FC8). Each event is a
 * {u32 size, u32 type} header, size counting the header, then the
 * payload. */
enum {
	IOM_EV_INPUT_EOF = 1,   /* u64 track: the input was read to its end */
	IOM_EV_TIME      = 2,   /* u64 track, s64 cur ms, u64 total ms */
	IOM_EV_TRACK     = 3,
	IOM_EV_STATUS    = 4,   /* u64 track, u32 state (4 = playing), s32 speed */
	IOM_EV_FINISHED  = 5,
	IOM_EV_ERROR     = 8,
};

struct iom {
	int  fd;
	int  output;            /* id from iom_attach_output */
	char path[128];
};

struct iom_err {
	u32 iom_errno;
	u32 value_type;
	u64 value;
};

/* Where io-media is mounted (default "/dev/io-media"): another instance
 * started with its own config mountpoint (hello10's io-media copy). Set it
 * before iom_create; graphs already made keep their path. */
void iom_set_root(const char *root);
const char *iom_root(void);

int  iom_create(struct iom *g, const char *name);
int  iom_set_speed(struct iom *g, int speed);          /* 1000 = normal */
int  iom_set_time_notify(struct iom *g, int ms);
int  iom_attach_output(struct iom *g, const char *url);
int  iom_set_volume(struct iom *g, int volume);         /* 0..100 */
int  iom_attach_input(struct iom *g, u64 track, const char *url);
int  iom_detach_input(struct iom *g);
int  iom_play(struct iom *g);
int  iom_error_info(struct iom *g, struct iom_err *e);

struct iom_video_props {
	u32 flags;              /* bit 0: auto scale (the rects are ignored) */
	i32 src[4];             /* x1, y1, x2, y2 */
	i32 dst[4];
	u32 spare[4];
};

int  iom_video_status(struct iom *g, u8 out[12]);
int  iom_video_info(struct iom *g, u8 out[68]);
int  iom_set_video_props(struct iom *g, const struct iom_video_props *p);

/* Events waiting, without blocking: bytes read, 0 if none, -1 (errno). */
int  iom_read_events(struct iom *g, void *buf, int len);

void iom_close(struct iom *g);

#endif
