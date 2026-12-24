/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the PS5's libScePad records as a title sees them (research/libScePad-spec.md;
 * level 3: AnyPS5 6c1efc7 core/libs/SceTypes.hpp:1091-1218, Kyty 4733b7e
 * source/emulator/src/Controller.cpp:19-73). Offsets by natural alignment (x86-64 SysV), checked
 * below against the spec.
 */
#ifndef ARIEL_LIBS_PAD_PS5_H
#define ARIEL_LIBS_PAD_PS5_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct ariel_pad_data;

/* ScePadData, 120 bytes */
struct ps5_pad_data {
	uint32_t buttons;
	uint8_t left_x, left_y, right_x, right_y;
	uint8_t l2, r2;
	uint8_t padding[2];
	float orientation[4];           /* x, y, z, w */
	float acceleration[3];          /* g */
	float angular_velocity[3];      /* rad/s */
	uint8_t touch_num;
	uint8_t touch_reserve[3];
	uint32_t touch_reserve1;
	struct { uint16_t x, y; uint8_t id; uint8_t reserve[3]; } touch[2];
	bool connected;
	uint64_t timestamp;             /* process time, microseconds */
	uint32_t ext_unit_id;
	uint8_t ext_reserve;
	uint8_t ext_data_length;
	uint8_t ext_data[10];
	uint8_t connected_count;
	uint8_t reserve[2];
	uint8_t unique_data_len;
	uint8_t unique_data[12];
};
_Static_assert(sizeof(struct ps5_pad_data) == 120, "ScePadData size");
_Static_assert(offsetof(struct ps5_pad_data, orientation) == 12, "orientation");
_Static_assert(offsetof(struct ps5_pad_data, acceleration) == 28, "acceleration");
_Static_assert(offsetof(struct ps5_pad_data, angular_velocity) == 40, "angular velocity");
_Static_assert(offsetof(struct ps5_pad_data, touch_num) == 52, "touch_num");
_Static_assert(offsetof(struct ps5_pad_data, touch) == 60, "touch");
_Static_assert(offsetof(struct ps5_pad_data, connected) == 76, "connected");
_Static_assert(offsetof(struct ps5_pad_data, timestamp) == 80, "timestamp");
_Static_assert(offsetof(struct ps5_pad_data, ext_unit_id) == 88, "extension");
_Static_assert(offsetof(struct ps5_pad_data, connected_count) == 104, "connected_count");
_Static_assert(offsetof(struct ps5_pad_data, unique_data_len) == 107, "unique data");

/* ScePadControllerInformation, 28 bytes: AnyPS5's layout (Kyty, a PS4 emulator, ends at 20). Title A
 * keeps two of them in its own objects with the next record 28 bytes later (run
 * 20261107-162520-system, handles 1 and 0x20), so the PS5 form is the 28-byte one. */
struct ps5_pad_controller_info {
	float touch_pixel_density;
	uint16_t touch_resolution_x, touch_resolution_y;
	uint8_t dead_zone_left, dead_zone_right;
	uint8_t connection_type;
	uint8_t connected_count;
	bool connected;
	int32_t device_class;
	uint8_t reserve[8];
};
_Static_assert(sizeof(struct ps5_pad_controller_info) == 28, "ScePadControllerInformation");
_Static_assert(offsetof(struct ps5_pad_controller_info, connected) == 12, "connected");
_Static_assert(offsetof(struct ps5_pad_controller_info, device_class) == 16, "deviceClass");

/* ScePadDeviceClassExtendedInformation, 20 bytes */
struct ps5_pad_device_class_ext_info {
	int32_t device_class;
	uint8_t reserved[4];
	uint8_t class_data[12];
};
_Static_assert(sizeof(struct ps5_pad_device_class_ext_info) == 20, "ext info");

/* ScePadDeviceClassData, 24 bytes (the union holds a float: 4-byte aligned) */
struct ps5_pad_device_class_data {
	int32_t device_class;
	bool data_valid;
	uint8_t pad[3];
	union { float angle; uint8_t data[16]; } class_data;
};
_Static_assert(sizeof(struct ps5_pad_device_class_data) == 24, "class data");

/* pad.c: the SDK state -> the PS5 record; start_us = the process start on CLOCK_MONOTONIC */
void ariel_pad_widen(const struct ariel_pad_data *s, uint64_t start_us, struct ps5_pad_data *d);
void ariel_pad_lib_reset(void);

#endif /* ARIEL_LIBS_PAD_PS5_H */
