# ArielOS image: Games and storage

Part of [the ArielOS image document](../README.md): Where games go on the data partition, games on a USB drive, games on the board's SSD and copying them there, copying over SFTP.

Where games go and how the image reads them: the data partition, the live disk's games
partition, USB drives, the board's SSD, SFTP. Split by subject (`docs/DOC-RULES.md`); the text
lives in the parts below.

- [`storage/games-and-live-disk.md`](storage/games-and-live-disk.md): "Where your games go" and "The live disk's games partition, `ARIEL-GAMES`" (with "Which disk is the system" and "Checking a written live disk on a Windows PC").
- [`storage/usb.md`](storage/usb.md): "Games on a USB drive" (with "Writing to a drive: `usb-write`" and "Error reports: `ARIEL-GAMES\ARIEL-REPORTS`").
- [`storage/ssd.md`](storage/ssd.md): "Games on the board's SSD" and "Copying a game onto the SSD" (with "What a read-write mount still does", "Why a fresh mount, and `notreelog`", "Checks").
- [`storage/disk-images.md`](storage/disk-images.md): a title kept as an exFAT disk image, mounted by `image-mount`.
- [`storage/sftp.md`](storage/sftp.md): "Copying games over the network: SFTP".
