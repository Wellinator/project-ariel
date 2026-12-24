// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/voice_qos.c against research/libSceVoiceQoS-spec.md.
 * Run by `make -C system check`. Exit 0 = every expectation held and the controls failed as they
 * must.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

int sceVoiceQoSInit(void *mem, uint32_t size, int32_t app_type);
int sceVoiceQoSEnd(void);
int sceVoiceQoSCreateLocalEndpoint(int32_t *local_id, int32_t user, int32_t dev_in, int32_t dev_out);
int sceVoiceQoSDeleteLocalEndpoint(int32_t local_id);
int sceVoiceQoSCreateRemoteEndpoint(int32_t *remote_id);
int sceVoiceQoSDeleteRemoteEndpoint(int32_t remote_id);
int sceVoiceQoSConnect(int32_t *conn_id, int32_t local_id, int32_t remote_id);
int sceVoiceQoSDisconnect(int32_t conn_id);
int sceVoiceQoSSetLocalEndpointAttribute(int32_t local_id, int32_t attr, const void *value, int32_t size);
int sceVoiceQoSGetLocalEndpointAttribute(int32_t local_id, int32_t attr, void *value, int32_t size);
int sceVoiceQoSReadPacket(int32_t conn_id, void *buf, uint32_t *size);
int sceVoiceQoSWritePacket(int32_t conn_id, const void *buf, uint32_t *size);

#define NOT_INIT  (int)0x804E0901
#define INVALID   (int)0x804E0902
#define ALREADY   (int)0x804E0905
#define LIMIT     (int)0x804E0907
#define GAME      0x20000000
#define USER      0x10000000

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

static uint8_t g_mem[0x40000];

/* the exit status of fn in a child (7 = ariel_stop) */
static int in_child(void (*fn)(void))
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		fn();
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int32_t g_conn;
static void read_packet(void) { uint8_t b[64]; uint32_t n = sizeof b; sceVoiceQoSReadPacket(g_conn, b, &n); }
static void write_packet(void) { uint8_t b[64] = { 0 }; uint32_t n = sizeof b; sceVoiceQoSWritePacket(g_conn, b, &n); }
static void get_1001(void) { uint8_t v; sceVoiceQoSGetLocalEndpointAttribute(0, 5, &v, 1); }
static void get_1002(void) { uint32_t v; sceVoiceQoSGetLocalEndpointAttribute(0, 6, &v, 4); }
static void get_1003(void) { uint16_t v; sceVoiceQoSGetLocalEndpointAttribute(0, 8, &v, 2); }
static void set_nan(void) { float v = __builtin_nanf(""); sceVoiceQoSSetLocalEndpointAttribute(0, 0, &v, 4); }
static void connect_no_remote(void) { int32_t c; sceVoiceQoSConnect(&c, 0, 6); }

int main(void)
{
	int32_t id = 5, r1 = 5, c = 5;
	uint8_t b = 0;
	float v = 0;
	uint32_t n = 0;

	/* before Init: every call refuses with NOT_INIT */
	expect("End before Init", sceVoiceQoSEnd(), NOT_INIT);
	expect("CreateLocalEndpoint before Init", sceVoiceQoSCreateLocalEndpoint(&id, USER, 0, 0), NOT_INIT);
	expect("CreateRemoteEndpoint before Init", sceVoiceQoSCreateRemoteEndpoint(&id), NOT_INIT);
	expect("Connect before Init", sceVoiceQoSConnect(&c, 0, 0), NOT_INIT);
	expect("Disconnect before Init", sceVoiceQoSDisconnect(0), NOT_INIT);
	expect("ReadPacket before Init", sceVoiceQoSReadPacket(0, &b, &n), NOT_INIT);
	expect("GetLocalEndpointAttribute before Init", sceVoiceQoSGetLocalEndpointAttribute(0, 1, &b, 1), NOT_INIT);

	/* Init: memory, the 0x40000 size, the two app types; title C's call is (mem, 0x40000, GAME) */
	expect("Init null memory", sceVoiceQoSInit(NULL, 0x40000, GAME), INVALID);
	expect("Init size 0x3ffff", sceVoiceQoSInit(g_mem, 0x3ffff, GAME), INVALID);
	expect("Init app type 4", sceVoiceQoSInit(g_mem, 0x40000, 4), INVALID);
	expect("Init title C's call", sceVoiceQoSInit(g_mem, 0x40000, GAME), 0);
	expect("Init again", sceVoiceQoSInit(g_mem, 0x40000, GAME), ALREADY);

	/* the local endpoint: id 0, one only, user -1 refused with -1 written */
	expect("CreateLocalEndpoint null", sceVoiceQoSCreateLocalEndpoint(NULL, USER, 0, 0), INVALID);
	expect("CreateLocalEndpoint user -1", sceVoiceQoSCreateLocalEndpoint(&id, -1, 0, 0), LIMIT);
	expect("  writes -1", id, -1);
	expect("Get before the local endpoint", sceVoiceQoSGetLocalEndpointAttribute(0, 1, &b, 1), INVALID);
	expect("CreateLocalEndpoint", sceVoiceQoSCreateLocalEndpoint(&id, USER, 0, 0), 0);
	expect("  id 0", id, 0);
	expect("CreateLocalEndpoint a second", sceVoiceQoSCreateLocalEndpoint(&id, USER, 0, 0), LIMIT);
	expect("  writes -1", id, -1);

	/* attributes: volume 1.0 and not muted at creation; selectors and sizes */
	expect("Get in volume", sceVoiceQoSGetLocalEndpointAttribute(0, 0, &v, 4), 0);
	expect("  1.0", v == 1.0f, 1);
	b = 9;
	expect("Get in mute (title C, selector 1)", sceVoiceQoSGetLocalEndpointAttribute(0, 1, &b, 1), 0);
	expect("  0", b, 0);
	b = 1;
	expect("Set in mute (title C)", sceVoiceQoSSetLocalEndpointAttribute(0, 1, &b, 1), 0);
	expect("Get in mute", sceVoiceQoSGetLocalEndpointAttribute(0, 1, &b, 1), 0);
	expect("  1", b, 1);
	expect("Get out mute untouched", sceVoiceQoSGetLocalEndpointAttribute(0, 3, &b, 1), 0);
	expect("  0", b, 0);
	v = 0.25f;
	expect("Set out volume", sceVoiceQoSSetLocalEndpointAttribute(0, 2, &v, 4), 0);
	v = 0;
	expect("Get out volume", sceVoiceQoSGetLocalEndpointAttribute(0, 2, &v, 4), 0);
	expect("  0.25", v == 0.25f, 1);
	expect("Get in volume untouched", sceVoiceQoSGetLocalEndpointAttribute(0, 0, &v, 4), 0);
	expect("  1.0", v == 1.0f, 1);
	expect("Get selector 4", sceVoiceQoSGetLocalEndpointAttribute(0, 4, &v, 4), INVALID);
	expect("Get selector 7", sceVoiceQoSGetLocalEndpointAttribute(0, 7, &v, 4), INVALID);
	expect("Get selector 9", sceVoiceQoSGetLocalEndpointAttribute(0, 9, &v, 4), INVALID);
	expect("Get mute size 4", sceVoiceQoSGetLocalEndpointAttribute(0, 1, &v, 4), INVALID);
	expect("Get local 1", sceVoiceQoSGetLocalEndpointAttribute(1, 1, &b, 1), INVALID);
	expect("Get null", sceVoiceQoSGetLocalEndpointAttribute(0, 1, NULL, 1), INVALID);
	expect("Get selector 5 size 4", sceVoiceQoSGetLocalEndpointAttribute(0, 5, &v, 4), INVALID);
	expect("Set selector 4", sceVoiceQoSSetLocalEndpointAttribute(0, 4, &b, 1), INVALID);
	expect("Set volume size 1", sceVoiceQoSSetLocalEndpointAttribute(0, 0, &b, 1), INVALID);
	/* no source: the device attributes and a volume that is not finite stop the run */
	expect("Get selector 5 (title C) stops", in_child(get_1001), 7);
	expect("Get selector 6 stops", in_child(get_1002), 7);
	expect("Get selector 8 stops", in_child(get_1003), 7);
	expect("Set volume NaN stops", in_child(set_nan), 7);

	/* remote endpoints: 7 slots from 0 for GAME, -1 written when full, released ones reused */
	int32_t ids[7];
	for (int i = 0; i < 7; i++) {
		expect("CreateRemoteEndpoint", sceVoiceQoSCreateRemoteEndpoint(&ids[i]), 0);
		expect("  in order", ids[i], i);
	}
	expect("CreateRemoteEndpoint 8th", sceVoiceQoSCreateRemoteEndpoint(&r1), LIMIT);
	expect("  writes -1", r1, -1);
	expect("DeleteRemoteEndpoint 3", sceVoiceQoSDeleteRemoteEndpoint(3), 0);
	expect("DeleteRemoteEndpoint 3 again", sceVoiceQoSDeleteRemoteEndpoint(3), INVALID);
	expect("DeleteRemoteEndpoint 7", sceVoiceQoSDeleteRemoteEndpoint(7), INVALID);
	expect("CreateRemoteEndpoint reuses 3", sceVoiceQoSCreateRemoteEndpoint(&r1), 0);
	expect("  3", r1, 3);
	expect("DeleteRemoteEndpoint 6", sceVoiceQoSDeleteRemoteEndpoint(6), 0);

	/* connections */
	expect("Connect null", sceVoiceQoSConnect(NULL, 0, 0), INVALID);
	expect("Connect local 1", sceVoiceQoSConnect(&c, 1, 0), INVALID);
	expect("Connect remote 7", sceVoiceQoSConnect(&c, 0, 7), INVALID);
	expect("Connect a deleted remote stops", in_child(connect_no_remote), 7);
	expect("Connect 0-2", sceVoiceQoSConnect(&c, 0, 2), 0);
	expect("  connection 0", c, 0);
	expect("Connect 0-4", sceVoiceQoSConnect(&c, 0, 4), 0);
	expect("  connection 1", c, 1);
	g_conn = 1;
	n = 1;
	expect("ReadPacket null size", sceVoiceQoSReadPacket(1, &b, NULL), INVALID);
	expect("WritePacket null buffer", sceVoiceQoSWritePacket(1, NULL, &n), INVALID);
	expect("ReadPacket connection 2 (unused)", sceVoiceQoSReadPacket(2, &b, &n), INVALID);
	expect("ReadPacket on a connection stops", in_child(read_packet), 7);
	expect("WritePacket on a connection stops", in_child(write_packet), 7);
	expect("DeleteRemoteEndpoint 2 drops connection 0", sceVoiceQoSDeleteRemoteEndpoint(2), 0);
	expect("ReadPacket connection 0 gone", sceVoiceQoSReadPacket(0, &b, &n), INVALID);
	expect("Disconnect 1", sceVoiceQoSDisconnect(1), 0);
	expect("Disconnect 5 (unused, in range)", sceVoiceQoSDisconnect(5), 0);
	expect("Disconnect 7", sceVoiceQoSDisconnect(7), INVALID);
	expect("Disconnect -1", sceVoiceQoSDisconnect(-1), INVALID);
	expect("WritePacket connection 1 gone", sceVoiceQoSWritePacket(1, &b, &n), INVALID);

	/* local endpoint deletion, End, and a second life with 15 slots */
	expect("DeleteLocalEndpoint 1", sceVoiceQoSDeleteLocalEndpoint(1), INVALID);
	expect("DeleteLocalEndpoint", sceVoiceQoSDeleteLocalEndpoint(0), 0);
	expect("DeleteLocalEndpoint again", sceVoiceQoSDeleteLocalEndpoint(0), INVALID);
	expect("End", sceVoiceQoSEnd(), 0);
	expect("End again", sceVoiceQoSEnd(), NOT_INIT);
	expect("Init 0x10000000", sceVoiceQoSInit(g_mem, 0x40000, USER), 0);
	for (int i = 0; i < 15; i++)
		expect("CreateRemoteEndpoint of 15", sceVoiceQoSCreateRemoteEndpoint(&r1), 0);
	expect("  the 15th is 14", r1, 14);
	expect("CreateRemoteEndpoint 16th", sceVoiceQoSCreateRemoteEndpoint(&r1), LIMIT);
	expect("End clears the remotes", sceVoiceQoSEnd() == 0 && sceVoiceQoSInit(g_mem, 0x40000, GAME) == 0 &&
	       sceVoiceQoSCreateRemoteEndpoint(&r1) == 0 && r1 == 0, 1);

	/* controls: a slot table that does not reuse is seen, and a size check that is not there is
	 * seen (selector 1 with 4 bytes must be refused, selector 0 with 4 accepted) */
	expect("control setup: local endpoint", sceVoiceQoSCreateLocalEndpoint(&id, USER, 0, 0), 0);
	int control1 = sceVoiceQoSDeleteRemoteEndpoint(0) == 0 && sceVoiceQoSCreateRemoteEndpoint(&r1) == 0 &&
		       r1 == 0;
	int control2 = sceVoiceQoSGetLocalEndpointAttribute(0, 1, &v, 4) != 0 &&
		       sceVoiceQoSGetLocalEndpointAttribute(0, 0, &v, 4) == 0;
	printf("controls: the released slot %s, the wrong size %s\n",
	       control1 ? "reused" : "NOT REUSED", control2 ? "refused" : "ACCEPTED");
	if (!control1 || !control2)
		g_bad++;
	printf("test_voice_qos: %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
