#ifndef NBT_AA_VIDEO_CAPTURE_H
#define NBT_AA_VIDEO_CAPTURE_H
#ifdef __cplusplus
extern "C" {
#endif
/* a reader and a writer run concurrently: transfer bounds its waits and uses separate buffers and URBs per direction */
typedef int (*nbt_capture_transfer)(void*, int input, unsigned char*, unsigned*);
int nbt_video_capture_run(nbt_capture_transfer transfer, void* context, const char* prefix);
#ifdef __cplusplus
}
#endif
#endif
