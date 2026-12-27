// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libScePsml_mfsr2: title F imports nine functions of this temporal-upscaling
 * helper (MFSR2). No public specification, firmware note or emulator implementation of its ABI
 * exists (the NID names come from an export-name dump), so Ariel cannot reproduce its work.
 * Each call answers -1: the title's middleware sees that the helper is unavailable and falls
 * back instead of stopping at an unbound-import trap. The names and NIDs are in nid_table.c.
 */
#include "process.h"

#define MFSR2_UNAVAILABLE (-1)

int scePsmlMfsr2Init(void)
{
	ARIEL_CALL("%s", "scePsmlMfsr2Init");
	return MFSR2_UNAVAILABLE;
}

int scePsmlMfsr2GetSharedResourcesInitRequirement(void)
{
	ARIEL_CALL("%s", "scePsmlMfsr2GetSharedResourcesInitRequirement");
	return MFSR2_UNAVAILABLE;
}

int scePsmlMfsr2CreateSharedResources(void)
{
	ARIEL_CALL("%s", "scePsmlMfsr2CreateSharedResources");
	return MFSR2_UNAVAILABLE;
}

int scePsmlMfsr2ReleaseSharedResources(void)
{
	ARIEL_CALL("%s", "scePsmlMfsr2ReleaseSharedResources");
	return MFSR2_UNAVAILABLE;
}

int scePsmlMfsr2GetContextInitRequirement(void)
{
	ARIEL_CALL("%s", "scePsmlMfsr2GetContextInitRequirement");
	return MFSR2_UNAVAILABLE;
}

int scePsmlMfsr2CreateContext(void)
{
	ARIEL_CALL("%s", "scePsmlMfsr2CreateContext");
	return MFSR2_UNAVAILABLE;
}

int scePsmlMfsr2ReleaseContext(void)
{
	ARIEL_CALL("%s", "scePsmlMfsr2ReleaseContext");
	return MFSR2_UNAVAILABLE;
}

int scePsmlMfsr2GetDispatchPacketsSizeInDwords(void)
{
	ARIEL_CALL("%s", "scePsmlMfsr2GetDispatchPacketsSizeInDwords");
	return MFSR2_UNAVAILABLE;
}

int scePsmlMfsr2GetDispatchPackets(void)
{
	ARIEL_CALL("%s", "scePsmlMfsr2GetDispatchPackets");
	return MFSR2_UNAVAILABLE;
}
