/* h264.h - just enough of H.264 to find the settings and the key pictures in what the phone sends. From SensusMirror. */
#pragma once
#include "util.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
  int starts;                                          /* 1: a start code is at the very front */
  int units;                                           /* NAL units */
  u32 types;                                           /* bit n: there is one of type n (1 picture part, 5 key picture, 7 SPS, 8 PPS) */
  int bad;                                             /* a unit with the forbidden bit set, or an empty one */
  u32 body;                                            /* where the first picture part begins, its start code included; ~0: there is none */
  const u8 *sps; u32 sps_bytes;                        /* without the start code */
  const u8 *pps; u32 pps_bytes;
} h264_info;
enum { H264_PARTS = 0x3E, H264_KEY = 1 << 5, H264_SETTINGS = 1 << 7 | 1 << 8 };      /* of `types`: parts of a picture, those of a key picture, SPS and PPS */
#define H264_LENGTHS (1u << 31)                       /* beside them, in what is given to picture_way.push: the units still have their lengths in front, and no start codes */
typedef struct { int profile, constraints, level, width, height, coded_w, coded_h, ref_frames, progressive; } h264_sps;      /* coded: in whole blocks of 16, with what is cut off */
void h264_look(h264_info *i, const u8 *p, u32 n);      /* reads all of it */
/* what comes from the phone: each unit with its length in front, 4 bytes, the highest first. An IHU 3.2's decoder and ours want start codes, which are as long: they
 * take the place of the lengths. Reads no more than the front of each unit; what has no lengths is left as it is, and goes to h264_look */
void h264_take(h264_info *i, u8 *p, u32 n);
void h264_take_as_is(h264_info *i, const u8 *p, u32 n);      /* the same for an IHU 3.0's decoder, which wants the lengths: they stay, and H264_LENGTHS is in `types` */
int h264_read_sps(h264_sps *s, const u8 *p, u32 n);    /* 1: understood */
#ifdef __cplusplus
}
#endif
