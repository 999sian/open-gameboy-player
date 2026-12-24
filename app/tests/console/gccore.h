/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

/* The little of libogc2 that keys.c, session.c and the frontend's input.c and
 * gba.c use, for the host tests (SameBoy GC's gbp_mode.c too). */
#ifndef TEST_GCCORE_H
#define TEST_GCCORE_H

#include <stdbool.h>
#include <stdint.h>

#define SI_MAX_CHAN 4

enum {
	PAD_BUTTON_LEFT = 0x0001, PAD_BUTTON_RIGHT = 0x0002, PAD_BUTTON_DOWN = 0x0004, PAD_BUTTON_UP = 0x0008,
	PAD_TRIGGER_Z = 0x0010, PAD_TRIGGER_R = 0x0020, PAD_TRIGGER_L = 0x0040,
	PAD_BUTTON_A = 0x0100, PAD_BUTTON_B = 0x0200, PAD_BUTTON_X = 0x0400, PAD_BUTTON_Y = 0x0800,
	PAD_BUTTON_START = 0x1000,
};
enum {
	N64_BUTTON_RIGHT = 0x0001, N64_BUTTON_LEFT = 0x0002, N64_BUTTON_DOWN = 0x0004, N64_BUTTON_UP = 0x0008,
	N64_BUTTON_START = 0x0010, N64_BUTTON_Z = 0x0020, N64_BUTTON_B = 0x0040, N64_BUTTON_A = 0x0080,
	N64_BUTTON_C_RIGHT = 0x0100, N64_BUTTON_C_LEFT = 0x0200, N64_BUTTON_C_DOWN = 0x0400, N64_BUTTON_C_UP = 0x0800,
	N64_BUTTON_R = 0x1000, N64_BUTTON_L = 0x2000,
};
enum { PAD_ERR_NONE = 0, PAD_ERR_NO_CONTROLLER = -1, PAD_ERR_NOT_READY = -2, PAD_ERR_TRANSFER = -3 };
enum { SI_STEERING_ERR_READY = 0, SI_STEERING_ERR_NO_CONTROLLER = -1, SI_STEERING_ERR_TRANSFER = -3 };
enum { N64_ERR_READY = 0, N64_ERR_NO_CONTROLLER = -1, N64_ERR_TRANSFER = -3 };
typedef struct {
	uint16_t button;
	int8_t stickX, stickY, substickX, substickY;
	uint8_t triggerL, triggerR, analogA, analogB;
	int8_t err;
} PADStatus;
typedef struct {
	uint16_t button;
	uint8_t status;
	int8_t steering;
	uint8_t gas, brake, left, right;
	int8_t err;
} SISteeringStatus;
typedef struct {
	uint16_t button;
	int8_t stickX, stickY, err;
} N64Status;

enum { PAD_MOTOR_STOP, PAD_MOTOR_RUMBLE, PAD_MOTOR_STOP_HARD };
#define PAD_CHAN0_BIT 0x80000000u
#define PAD_CHAN1_BIT 0x40000000u
#define PAD_CHAN2_BIT 0x20000000u
#define PAD_CHAN3_BIT 0x10000000u
uint32_t PAD_Init(void);
uint32_t PAD_Read(PADStatus *status);
uint32_t PAD_Reset(uint32_t mask);
uint32_t PAD_Recalibrate(uint32_t mask);
bool PAD_IsBarrel(int32_t chan);
void PAD_ControlMotor(int32_t chan, uint32_t cmd);

#define SI_CHAN_BIT(chan) (0x80000000u >> (chan))
enum {
	SI_ERROR_NO_RESPONSE = 0x0008, SI_ERROR_UNKNOWN = 0x0040, SI_ERROR_BUSY = 0x0080,
	SI_N64_CONTROLLER = 0x05000000, SI_GBA = 0x00040000,
	SI_GC_STEERING = 0x08000000, SI_GC_CONTROLLER = 0x09000000,
};
#define SI_GC_WAVEBIRD 0x8B100000u
uint32_t SI_Probe(int32_t chan);
bool SI_Transfer(int32_t chan, void *out, uint32_t out_len, void *in, uint32_t in_len,
	void (*done)(int32_t chan, uint32_t type), uint32_t delay);
void SI_SetSamplingRate(uint32_t ms);
void SI_RegisterPollingHandler(void (*handler)());
void SI_InitSteering(void);
int32_t SI_ResetSteering(int32_t chan);
int32_t SI_ReadSteering(int32_t chan, SISteeringStatus *status);
int32_t N64_ReadAsync(int32_t chan, N64Status *status, void (*done)(int32_t chan, int32_t result));

typedef uint32_t lwp_t, lwpq_t;
#define LWP_THREAD_NULL 0xFFFFFFFFu
#define LWP_TQUEUE_NULL 0xFFFFFFFFu
#define LWP_PRIO_NORMAL 64
int32_t LWP_CreateThread(lwp_t *thread, void *(*body)(void *), void *arg, void *stack, uint32_t size, uint8_t priority);
int32_t LWP_DetachThread(lwp_t thread);
int32_t LWP_InitQueue(lwpq_t *queue);
int32_t LWP_ThreadSleep(lwpq_t queue);
void LWP_ThreadSignal(lwpq_t queue);

void SYS_SetResetCallback(void (*pressed)(void));
void VIDEO_WaitVSync(void);

#define bswap32 __builtin_bswap32
static inline uint32_t __lwbrx(const void *base, uint32_t off)
{
	const uint8_t *b = (const uint8_t *)base + off;
	return b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24;
}

uint64_t gettime(void); /* microseconds here */
#define ticks_to_microsecs(t) (t)
#define ticks_to_millisecs(t) ((t) / 1000)
#define microsecs_to_ticks(us) ((uint64_t)(us))
#define millisecs_to_ticks(ms) ((uint64_t)(ms) * 1000)
#define diff_ticks(a, b) ((b) - (a))

#define DCStoreRange(p, size) ((void)(p), (void)(size))
#define _CPU_ISR_Disable(level) ((level) = 0)
#define _CPU_ISR_Restore(level) ((void)(level))

typedef struct { int fbWidth; } GXRModeObj; /* only declared */
typedef void (*VIRetraceCallback)(uint32_t count);

#endif /* TEST_GCCORE_H */
