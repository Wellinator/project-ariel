// SPDX-License-Identifier: MIT
/* The QEMU test's subvolume maker (os/image/qemu-test.sh, judgement 16; sdk/PROPOSAL-nvme-games.md
 * step 3): the image has no btrfs-progs, so the stand-in of Bazzite's volume gets its subvolumes
 * root, home and var from this program, built static by the builder's gcc and copied into the
 * preparation boot's guest. Never part of the image.
 *
 *   btrfs-subvol PARENT NAME...
 *
 * Each NAME is made a subvolume in the btrfs folder PARENT with BTRFS_IOC_SUBVOL_CREATE on
 * PARENT's file descriptor, the name in struct btrfs_ioctl_vol_args (include/uapi/linux/btrfs.h:
 * the struct at :31-34, the ioctl at :1059-1060, the builder's linux-libc-dev). Prints
 * "subvolume PARENT/NAME" for each, exits 1 at the first failure. */
#include <errno.h>
#include <fcntl.h>
#include <linux/btrfs.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	if (argc < 3) {
		fprintf(stderr, "usage: btrfs-subvol PARENT NAME...\n");
		return 2;
	}
	int fd = open(argv[1], O_RDONLY | O_DIRECTORY);
	if (fd < 0) {
		fprintf(stderr, "btrfs-subvol: open %s: %s\n", argv[1], strerror(errno));
		return 1;
	}
	for (int i = 2; i < argc; i++) {
		struct btrfs_ioctl_vol_args a;
		memset(&a, 0, sizeof(a));
		if (strlen(argv[i]) > BTRFS_PATH_NAME_MAX) {
			fprintf(stderr, "btrfs-subvol: name too long: %s\n", argv[i]);
			return 1;
		}
		strcpy(a.name, argv[i]);
		if (ioctl(fd, BTRFS_IOC_SUBVOL_CREATE, &a) < 0) {
			fprintf(stderr, "btrfs-subvol: %s/%s: %s\n", argv[1], argv[i], strerror(errno));
			return 1;
		}
		printf("subvolume %s/%s\n", argv[1], argv[i]);
	}
	close(fd);
	return 0;
}
