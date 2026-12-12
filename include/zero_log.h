#ifndef YINZERO_ZERO_LOG_H
#define YINZERO_ZERO_LOG_H

/* Include declarations before adapting calls owned by YinZero. No liblog link. */
#ifdef __ANDROID__
#include <android/log.h>
#endif
#include <stdlib.h>

#ifndef LOG_NDEBUG
#define LOG_NDEBUG 1
#endif
#define yz_log_init(...) ((void)0)
#define yz_log_msg(...) ((void)0)
#define yz_log_close(...) ((void)0)
#define YZ_DEBUG(...) ((void)0)
#define ALOGV(...) ((void)0)
#define ALOGD(...) ((void)0)
#define ALOGI(...) ((void)0)
#define ALOGW(...) ((void)0)
#define ALOGE(...) ((void)0)
#define __android_log_print(...) (0)
#define __android_log_vprint(...) (0)
#define __android_log_write(...) (0)
#define __android_log_buf_print(...) (0)
#define __android_log_buf_write(...) (0)
#define __android_log_buf_vprint(...) (0)
#define __android_log_is_loggable(...) (0)
/* Preserve fatal control flow, without formatting or emitting the message. */
#define __android_log_assert(...) abort()

#endif
