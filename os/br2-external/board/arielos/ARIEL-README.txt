ArielOS, the ARIEL folder of the boot partition

authorized_keys  (you add it) Your SSH public key, one line, as in ~/.ssh/id_ed25519.pub.
                 Copy it here after writing the image; the system reads it at every boot.
                 Without it the system answers to the default login, user ariel, password
                 ariel (the screen says so: ssh ariel@<address>   password ariel). That
                 password is public: with a key here every password login is off, and
                 ssh ariel@<address> answers to the key only.
SYSTEM           (the system writes it) The system file that runs, and the one before it or after
                 it: ariel-update installs a new one beside the running one, and the previous one
                 comes back by itself when the new one does not start three times. Do not rename
                 or remove these files, nor those of the loader folder.
boot.log         (the system writes it) The markers and the kernel log of the last boot.
grown            (the system writes it) The data partition was grown to the end of the disk.
wgp-fused        (you add it, any content) The GPU starts with its factory compute units,
                 whatever compute unit map the system holds. For a map that does not come up;
                 remove the file to use the map again.
wgp-test-crash   (you add it, for a test only) The board case V3b of the compute unit map: the
                 first boot of a new map restarts the board at once (no shutdown) right after
                 the system has recorded that it tried the map; the next boot must come back
                 on the previous map. Remove the file after the test.
