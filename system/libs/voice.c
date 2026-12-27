// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceVoice: title F imports sceVoiceStart, sceVoiceDeletePort and
 * sceVoiceGetBitRate (the only libSceVoice imports in the title; no title before it imported
 * the library). The console's libSceVoice is initialised by sceVoiceQoSInit and owns ports 0/1
 * for the VoiceQoS local endpoint; this small stand-in accepts a valid start parameter (a
 * container and a 0x40000 or 0xc0000 byte memory block, AnyPS5 libSceVoice/Export.cpp:160-174),
 * deletes any valid port id and reports a 16 kbit/s voice bitrate for it.
 */
#include <stdint.h>

#include "process.h"

#define VOICE_ERROR_INVALID_PORT     ((int)0x804E0804)
#define VOICE_ERROR_INVALID_ARGUMENT ((int)0x804E0805)
#define VOICE_ERROR_MEMORY_SIZE      ((int)0x804E0806)

struct voice_start_param {              /* AnyPS5 SceTypes.hpp:1085-1089, 32 bytes */
	void *container;
	uint32_t mem_size;
	uint8_t reserved[20];
};
_Static_assert(sizeof(struct voice_start_param) == 32, "VoiceStartParam is 32 bytes");

int sceVoiceStart(const struct voice_start_param *param)
{
	ARIEL_CALL("%p", (const void *)param);
	if (!param)
		return VOICE_ERROR_INVALID_ARGUMENT;
	const struct voice_start_param *p = param;
	if (!p->container)
		return VOICE_ERROR_INVALID_ARGUMENT;
	if (p->mem_size != 0x40000u && p->mem_size != 0xc0000u)
		return VOICE_ERROR_MEMORY_SIZE;
	return 0;
}

int sceVoiceDeletePort(uint32_t port_id)
{
	ARIEL_CALL("%u", port_id);
	if (port_id > 127u)
		return VOICE_ERROR_INVALID_PORT;
	return 0;
}

int sceVoiceGetBitRate(uint32_t port_id, uint32_t *bitrate)
{
	ARIEL_CALL("%u, %p", port_id, (void *)bitrate);
	if (port_id > 127u)
		return VOICE_ERROR_INVALID_PORT;
	if (!bitrate)
		return VOICE_ERROR_INVALID_ARGUMENT;
	*bitrate = 16000u;
	return 0;
}
