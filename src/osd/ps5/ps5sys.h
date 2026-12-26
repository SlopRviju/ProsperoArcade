// license:BSD-3-Clause
//============================================================
//
//  ps5sys.h - PS5 system library declarations used by the
//  PS5 OSD layer
//
//  The payload SDK ships link stubs for these libraries but no
//  headers, so the prototypes and structures live here.
//
//============================================================
#ifndef MAME_OSD_PS5_PS5SYS_H
#define MAME_OSD_PS5_PS5SYS_H

#pragma once

#include <cstddef>
#include <cstdint>

struct kevent;
struct stat;

extern "C" {

//------------------------------------------------------------
//  libkernel
//------------------------------------------------------------

typedef struct kevent *SceKernelEqueue;

int sceKernelAllocateMainDirectMemory(std::size_t size, std::size_t alignment, int memory_type, std::intptr_t *physical_address);
int sceKernelMapDirectMemory(void **address, std::size_t size, int protection, int flags, std::intptr_t physical_address, std::size_t alignment);
int sceKernelReleaseDirectMemory(std::intptr_t physical_address, std::size_t size);

int sceKernelCreateEqueue(SceKernelEqueue *queue, const char *name);
int sceKernelWaitEqueue(SceKernelEqueue queue, struct kevent *events, int count, int *out, unsigned *timeout);
int sceKernelDeleteEqueue(SceKernelEqueue queue);

// the sceKernel file calls are the ones a title may import; several of
// their POSIX names (getdents...) resolve to nothing in a title
int sceKernelOpen(const char *path, int flags, std::uint16_t mode);
int sceKernelClose(int fd);
int sceKernelGetdents(int fd, char *buffer, int size);
int sceKernelStat(const char *path, struct stat *st);
int sceKernelMkdir(const char *path, std::uint16_t mode);
int sceKernelUnlink(const char *path);
int sceKernelRename(const char *from, const char *to);

// virtual memory
int sceKernelMmap(void *address, std::size_t size, int protection, int flags, int fd, std::int64_t offset, void **result);
int sceKernelMprotect(const void *address, std::size_t size, int protection);
int sceKernelMunmap(void *address, std::size_t size);

// JIT: a shared memory object whose executable handle may only be mapped
// read/execute, plus an alias handle that may be mapped read/write
int sceKernelJitCreateSharedMemory(const char *name, std::size_t size, int max_protection, int *handle);
int sceKernelJitCreateAliasOfSharedMemory(int handle, int max_protection, int *alias);
int sceKernelJitMapSharedMemory(int handle, int protection, void **address);

// system modules loaded at run time
int sceKernelLoadStartModule(const char *path, std::size_t argc, const void *argv, std::uint32_t flags, void *option, int *result);
int sceKernelDlsym(int handle, const char *symbol, void **address);
int sceKernelGetModuleList(int *handles, std::size_t count, std::size_t *actual);

int sceKernelUsleep(unsigned microseconds);
int sceKernelDebugOutText(int channel, const char *text);

struct SceNotificationRequest
{
	int type;
	int req_id;
	int priority;
	int msg_id;
	int target_id;
	int user_id;
	int unk1;
	int unk2;
	int app_id;
	int error_num;
	int unk3;
	char use_icon_image_uri;
	char message[1024];
	char icon_uri[1024];
	char unk[1024];
};

int sceKernelSendNotificationRequest(int device, SceNotificationRequest *request, std::size_t size, int blocking);

//------------------------------------------------------------
//  libSceSystemService
//------------------------------------------------------------

int sceSystemServiceHideSplashScreen(void);

// the system language, one of the SCE_SYSTEM_PARAM_LANG_* values
constexpr int SCE_SYSTEM_SERVICE_PARAM_ID_LANG = 1;
int sceSystemServiceParamGetInt(int param_id, int *value);
int sceSystemServiceLoadExec(const char *path, char *const argv[]);

// starting another title: what it returns is the running application's number,
// or an error when negative.  The system puts the program's path before [argv].
struct SceAppLaunchParam
{
	std::uint32_t size;
	std::int32_t user_id;
	std::uint32_t options;
	std::uint64_t crash_report;
	std::uint32_t check_flag;
};

int sceSystemServiceLaunchApp(const char *title_id, char *const argv[], SceAppLaunchParam *param);
int sceSystemServiceKillApp(int app_id, int how, int reason, int core_dump);
int sceSystemServiceGetAppIdOfRunningBigApp(void);

//------------------------------------------------------------
//  libSceUserService
//------------------------------------------------------------

constexpr int SCE_USER_SERVICE_MAX_LOGIN_USERS = 4;
constexpr int SCE_USER_SERVICE_USER_ID_INVALID = -1;
constexpr int SCE_USER_SERVICE_USER_ID_SYSTEM = 0xff;
constexpr unsigned SCE_USER_SERVICE_ERROR_ALREADY_INITIALIZED = 0x80960003U;

int sceUserServiceInitialize(void *params);
int sceUserServiceGetLoginUserIdList(int user_ids[SCE_USER_SERVICE_MAX_LOGIN_USERS]);
int sceUserServiceGetForegroundUser(int *user_id);
int sceUserServiceGetUserName(int user_id, char *name, std::size_t size);

//------------------------------------------------------------
//  libSceVideoOut
//------------------------------------------------------------

constexpr std::uint64_t SCE_VIDEO_OUT_PIXEL_FORMAT_A8B8G8R8_SRGB = 0x8000000022000000ULL;
constexpr std::uint32_t SCE_VIDEO_OUT_TILING_MODE_TILE = 0;
constexpr std::uint32_t SCE_VIDEO_OUT_FLIP_MODE_VSYNC = 1;

struct SceVideoOutBuffers
{
	void *data;
	std::uint64_t reserved[3];
};

struct SceVideoOutBufferAttribute2
{
	std::uint8_t opaque[80];
};

int sceVideoOutOpen(int user_id, int bus_type, int index, const void *param);
void sceVideoOutClose(int handle);
int sceVideoOutAddFlipEvent(SceKernelEqueue queue, int handle, void *user_data);
int sceVideoOutDeleteFlipEvent(SceKernelEqueue queue, int handle);
int sceVideoOutSetFlipRate(int handle, int rate);
int sceVideoOutSubmitFlip(int handle, int buffer_index, std::uint32_t flip_mode, std::int64_t flip_arg);
void sceVideoOutSetBufferAttribute2(SceVideoOutBufferAttribute2 *attribute, std::uint64_t pixel_format, std::uint32_t tiling_mode, std::uint32_t width, std::uint32_t height, std::uint64_t option, std::uint32_t dcc_control, std::uint64_t dcc_clear_color);
int sceVideoOutRegisterBuffers2(int handle, int set_index, int buffer_index_start, SceVideoOutBuffers *buffers, int buffer_count, SceVideoOutBufferAttribute2 *attribute, int category, void *option);

//------------------------------------------------------------
//  libSceAudioOut
//------------------------------------------------------------

constexpr int SCE_AUDIO_OUT_PORT_TYPE_MAIN = 0;
constexpr int SCE_AUDIO_OUT_PARAM_FORMAT_S16_STEREO = 1;

int sceAudioOutInit(void);
int sceAudioOutOpen(int user_id, int type, int index, std::uint32_t length, std::uint32_t frequency, std::uint32_t param);
int sceAudioOutOutput(int handle, const void *data);
int sceAudioOutClose(int handle);

//------------------------------------------------------------
//  libScePad
//------------------------------------------------------------

constexpr int SCE_PAD_PORT_TYPE_STANDARD = 0;

enum : std::uint32_t
{
	SCE_PAD_BUTTON_L3        = 0x00000002,
	SCE_PAD_BUTTON_R3        = 0x00000004,
	SCE_PAD_BUTTON_OPTIONS   = 0x00000008,
	SCE_PAD_BUTTON_UP        = 0x00000010,
	SCE_PAD_BUTTON_RIGHT     = 0x00000020,
	SCE_PAD_BUTTON_DOWN      = 0x00000040,
	SCE_PAD_BUTTON_LEFT      = 0x00000080,
	SCE_PAD_BUTTON_L2        = 0x00000100,
	SCE_PAD_BUTTON_R2        = 0x00000200,
	SCE_PAD_BUTTON_L1        = 0x00000400,
	SCE_PAD_BUTTON_R1        = 0x00000800,
	SCE_PAD_BUTTON_TRIANGLE  = 0x00001000,
	SCE_PAD_BUTTON_CIRCLE    = 0x00002000,
	SCE_PAD_BUTTON_CROSS     = 0x00004000,
	SCE_PAD_BUTTON_SQUARE    = 0x00008000,
	SCE_PAD_BUTTON_TOUCH_PAD = 0x00100000
};

struct ScePadTouch
{
	std::uint16_t x;
	std::uint16_t y;
	std::uint8_t finger;
	std::uint8_t reserved[3];
};

struct ScePadTouchData
{
	std::uint8_t fingers;
	std::uint8_t reserved1[3];
	std::uint32_t reserved2;
	ScePadTouch touch[2];
};

struct ScePadData
{
	std::uint32_t buttons;
	std::uint8_t left_x;
	std::uint8_t left_y;
	std::uint8_t right_x;
	std::uint8_t right_y;
	std::uint8_t l2;
	std::uint8_t r2;
	std::uint16_t padding;
	float orientation[4];
	float velocity[3];
	float acceleration[3];
	ScePadTouchData touch;
	std::uint8_t connected;
	std::uint64_t timestamp;
	std::uint8_t extension[16];
	std::uint8_t connected_count;
	std::uint8_t reserved[15];
};

struct ScePadVibrationParam
{
	std::uint8_t large_motor;
	std::uint8_t small_motor;
};

int scePadInit(void);
int scePadOpen(int user_id, int type, int index, const void *param);
int scePadClose(int handle);
int scePadReadState(int handle, ScePadData *data);
int scePadSetVibrationMode(int handle, int mode);
int scePadSetVibration(int handle, const ScePadVibrationParam *param);

} // extern "C"

#endif // MAME_OSD_PS5_PS5SYS_H
