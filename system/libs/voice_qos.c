// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceVoiceQoS, the PS5's voice chat transport (research/libSceVoiceQoS-spec.md).
 * Class B of the coverage table (docs/DECISIONS.md 2026-11-09): voice chat between players over
 * the network. The NP is offline and the user signed out, so no remote peer ever exists. What
 * the library does locally (its lifecycle, the local endpoint's two device ports, remote
 * endpoint and connection slots) works; packets, the device attributes and anything the sources
 * leave open stop the run with the call's name.
 *
 * Source, level 4 (docs/PS5-ALIGNMENT.md): AnyPS5 6c1efc7 core/libs/prx/libSceVoiceQoS/Export.cpp
 * and docs/dev/debt/libSceVoiceQoS.md, which read the console's 11.00 and 4.03 modules (the
 * arguments and errors of Init, the endpoint and connection rules, the selector table of
 * GetLocalEndpointAttribute), and AnyPS5's libSceVoice/Export.cpp for the two ports a local
 * endpoint owns (initial volume 1.0, not muted; SetVolume / SetMuteFlag / GetVolume /
 * GetMuteFlag). shadPS4 4788f0b has no libSceVoiceQoS (only libSceVoice).
 *
 * On the console sceVoiceQoSInit also initialises and starts libSceVoice with the caller's memory
 * block; none of the four titles imports libSceVoice, so Ariel keeps the two ports here and
 * touches no memory of the block (a deviation, docs/PS5-ALIGNMENT.md).
 */
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "process.h"

#define QOS_ERROR_NOT_INIT          ((int)0x804E0901)
#define QOS_ERROR_ARGUMENT_INVALID  ((int)0x804E0902)
#define QOS_ERROR_INITIALIZED       ((int)0x804E0905)
#define QOS_ERROR_LIMIT             ((int)0x804E0907)

#define QOS_MEMORY_SIZE     0x40000u      /* the only size Init accepts; title C passes it */
#define QOS_APP_TYPE_GAME   0x20000000    /* 7 remote endpoints and connections */
#define QOS_APP_TYPE_15     0x10000000    /* 15 (AnyPS5 names it by value only) */
#define QOS_MAX_SLOTS       15

/* GetLocalEndpointAttribute / SetLocalEndpointAttribute selectors (AnyPS5 Export.cpp:211-292) */
enum { ATTR_IN_VOLUME, ATTR_IN_MUTE, ATTR_OUT_VOLUME, ATTR_OUT_MUTE, ATTR_4, ATTR_IN_1001,
       ATTR_IN_1002, ATTR_7, ATTR_OUT_1003 };

struct qos_port { float volume; uint8_t muted; };

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_initialized, g_limit;
static int g_local;                              /* the local endpoint 0 exists */
static struct qos_port g_in, g_out;              /* its input and output device ports */
static uint8_t g_remote[QOS_MAX_SLOTS];          /* remote endpoint slots in use */
static struct { uint8_t used; int32_t local, remote; } g_conn[QOS_MAX_SLOTS];

static void stop_open(const char *fn, const char *what)
{
	char why[256];
	snprintf(why, sizeof why, "%s: %s (no source gives the console's answer; "
		 "research/libSceVoiceQoS-spec.md)\n", fn, what);
	ariel_stop(why);
}

int sceVoiceQoSInit(void *mem, uint32_t size, int32_t app_type)
{
	ARIEL_CALL("%p, %#x, %#x", mem, size, (unsigned)app_type);
	pthread_mutex_lock(&g_lock);
	int r = 0;
	if (g_initialized)
		r = QOS_ERROR_INITIALIZED;
	else if (!mem || size != QOS_MEMORY_SIZE ||
		 (app_type != QOS_APP_TYPE_GAME && app_type != QOS_APP_TYPE_15))
		r = QOS_ERROR_ARGUMENT_INVALID;
	else {
		g_limit = app_type == QOS_APP_TYPE_15 ? 15 : 7;
		g_initialized = 1;
		printf("[voiceqos] initialised: %d remote endpoints and connections, no peer offline\n",
		       g_limit);
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceVoiceQoSEnd(void)
{
	ARIEL_CALL("");
	pthread_mutex_lock(&g_lock);
	int r = 0;
	if (!g_initialized)
		r = QOS_ERROR_NOT_INIT;
	else {
		g_local = 0;
		memset(g_remote, 0, sizeof g_remote);
		memset(g_conn, 0, sizeof g_conn);
		g_initialized = 0;
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceVoiceQoSCreateLocalEndpoint(int32_t *local_id, int32_t user, int32_t dev_in, int32_t dev_out)
{
	ARIEL_CALL("%p, %#x, %d, %d", (void *)local_id, (unsigned)user, dev_in, dev_out);
	pthread_mutex_lock(&g_lock);
	int r = 0;
	if (!g_initialized)
		r = QOS_ERROR_NOT_INIT;
	else if (!local_id)
		r = QOS_ERROR_ARGUMENT_INVALID;
	else if (user == -1 || g_local) {
		*local_id = -1;
		r = QOS_ERROR_LIMIT;
	} else {
		/* libSceVoice device ports: input type 0 and output type 5, volume 1.0, not muted; a
		 * port exists without a device bound (no headset here) */
		g_in = (struct qos_port){ 1.0f, 0 };
		g_out = g_in;
		g_local = 1;
		*local_id = 0;
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceVoiceQoSDeleteLocalEndpoint(int32_t local_id)
{
	ARIEL_CALL("%d", local_id);
	pthread_mutex_lock(&g_lock);
	int r = 0;
	if (!g_initialized)
		r = QOS_ERROR_NOT_INIT;
	else if (local_id != 0 || !g_local)
		r = QOS_ERROR_ARGUMENT_INVALID;
	else
		g_local = 0;
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceVoiceQoSCreateRemoteEndpoint(int32_t *remote_id)
{
	ARIEL_CALL("%p", (void *)remote_id);
	pthread_mutex_lock(&g_lock);
	int r = QOS_ERROR_LIMIT;
	if (!g_initialized)
		r = QOS_ERROR_NOT_INIT;
	else if (!remote_id)
		r = QOS_ERROR_ARGUMENT_INVALID;
	else {
		*remote_id = -1;
		for (int i = 0; i < g_limit; i++)
			if (!g_remote[i]) {           /* the lowest free slot, released ones reused */
				g_remote[i] = 1;
				*remote_id = i;
				r = 0;
				break;
			}
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceVoiceQoSDeleteRemoteEndpoint(int32_t remote_id)
{
	ARIEL_CALL("%d", remote_id);
	pthread_mutex_lock(&g_lock);
	int r = 0;
	if (!g_initialized)
		r = QOS_ERROR_NOT_INIT;
	else if (remote_id < 0 || remote_id >= g_limit || !g_remote[remote_id])
		r = QOS_ERROR_ARGUMENT_INVALID;
	else {
		g_remote[remote_id] = 0;
		for (int i = 0; i < g_limit; i++)      /* the first connection to it goes too */
			if (g_conn[i].used && g_conn[i].remote == remote_id) {
				g_conn[i].used = 0;
				break;
			}
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceVoiceQoSConnect(int32_t *conn_id, int32_t local_id, int32_t remote_id)
{
	ARIEL_CALL("%p, %d, %d", (void *)conn_id, local_id, remote_id);
	pthread_mutex_lock(&g_lock);
	int r = QOS_ERROR_LIMIT;
	if (!g_initialized)
		r = QOS_ERROR_NOT_INIT;
	else if (!conn_id || local_id != 0 || remote_id < 0 || remote_id >= g_limit)
		r = QOS_ERROR_ARGUMENT_INVALID;
	else if (!g_local || !g_remote[remote_id]) {
		pthread_mutex_unlock(&g_lock);
		stop_open("sceVoiceQoSConnect", "an endpoint that was not created");
		return QOS_ERROR_ARGUMENT_INVALID;
	} else {
		*conn_id = -1;
		for (int i = 0; i < g_limit; i++)
			if (!g_conn[i].used) {
				g_conn[i].used = 1;
				g_conn[i].local = local_id;
				g_conn[i].remote = remote_id;
				*conn_id = i;
				r = 0;
				break;
			}
	}
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceVoiceQoSDisconnect(int32_t conn_id)
{
	ARIEL_CALL("%d", conn_id);
	pthread_mutex_lock(&g_lock);
	int r = 0;
	if (!g_initialized)
		r = QOS_ERROR_NOT_INIT;
	else if (conn_id < 0 || conn_id >= g_limit)
		r = QOS_ERROR_ARGUMENT_INVALID;
	else
		g_conn[conn_id].used = 0;              /* an unused slot in range also succeeds */
	pthread_mutex_unlock(&g_lock);
	return r;
}

/* under the lock: the local endpoint's port a volume or mute selector names */
static struct qos_port *attr_port(int32_t attr)
{
	return attr == ATTR_IN_VOLUME || attr == ATTR_IN_MUTE ? &g_in : &g_out;
}

int sceVoiceQoSSetLocalEndpointAttribute(int32_t local_id, int32_t attr, const void *value,
					 int32_t size)
{
	ARIEL_CALL("%d, %d, %p, %d", local_id, attr, value, size);
	pthread_mutex_lock(&g_lock);
	int r = 0;
	int volume = attr == ATTR_IN_VOLUME || attr == ATTR_OUT_VOLUME;
	if (!g_initialized)
		r = QOS_ERROR_NOT_INIT;
	else if (!value || local_id != 0 || attr < ATTR_IN_VOLUME || attr > ATTR_OUT_MUTE || !g_local ||
		 size != (volume ? 4 : 1))
		r = QOS_ERROR_ARGUMENT_INVALID;
	else if (volume) {
		float v;
		memcpy(&v, value, sizeof v);
		if (!isfinite(v)) {
			pthread_mutex_unlock(&g_lock);
			stop_open("sceVoiceQoSSetLocalEndpointAttribute", "a volume that is not finite");
			return QOS_ERROR_ARGUMENT_INVALID;
		}
		attr_port(attr)->volume = v;
	} else
		attr_port(attr)->muted = *(const uint8_t *)value != 0;
	pthread_mutex_unlock(&g_lock);
	return r;
}

int sceVoiceQoSGetLocalEndpointAttribute(int32_t local_id, int32_t attr, void *value, int32_t size)
{
	ARIEL_CALL("%d, %d, %p, %d", local_id, attr, value, size);
	/* the size each selector takes; 0 = refused (4, 7 and anything past 8) */
	static const int8_t want[] = { 4, 1, 4, 1, 0, 1, 4, 0, 2 };
	pthread_mutex_lock(&g_lock);
	int r = 0;
	if (!g_initialized)
		r = QOS_ERROR_NOT_INIT;
	else if (!value || local_id != 0 || attr < 0 || attr > ATTR_OUT_1003 || !g_local ||
		 !want[attr] || size != want[attr])
		r = QOS_ERROR_ARGUMENT_INVALID;
	else if (attr >= ATTR_IN_1001) {
		pthread_mutex_unlock(&g_lock);
		/* sceVoiceGetPortAttr 1001 / 1002 / 1003 of a device port without a device */
		stop_open("sceVoiceQoSGetLocalEndpointAttribute", "a device attribute (selector 5, 6 or 8)");
		return QOS_ERROR_ARGUMENT_INVALID;
	} else if (attr == ATTR_IN_VOLUME || attr == ATTR_OUT_VOLUME)
		memcpy(value, &attr_port(attr)->volume, 4);
	else
		*(uint8_t *)value = attr_port(attr)->muted;
	pthread_mutex_unlock(&g_lock);
	return r;
}

/* under the lock: 0 when the connection exists, else the error */
static int check_packet(int32_t conn_id, const void *buf, const uint32_t *size)
{
	if (!g_initialized)
		return QOS_ERROR_NOT_INIT;
	if (!buf || !size || conn_id < 0 || conn_id >= g_limit || !g_conn[conn_id].used)
		return QOS_ERROR_ARGUMENT_INVALID;
	return 0;
}

int sceVoiceQoSReadPacket(int32_t conn_id, void *buf, uint32_t *size)
{
	ARIEL_CALL("%d, %p, %p", conn_id, buf, (void *)size);
	pthread_mutex_lock(&g_lock);
	int r = check_packet(conn_id, buf, size);
	pthread_mutex_unlock(&g_lock);
	if (!r)
		stop_open("sceVoiceQoSReadPacket", "a packet read on a connection");
	return r;
}

int sceVoiceQoSWritePacket(int32_t conn_id, const void *buf, uint32_t *size)
{
	ARIEL_CALL("%d, %p, %p", conn_id, buf, (void *)size);
	pthread_mutex_lock(&g_lock);
	int r = check_packet(conn_id, buf, size);
	pthread_mutex_unlock(&g_lock);
	if (!r)
		stop_open("sceVoiceQoSWritePacket", "a packet written on a connection");
	return r;
}
