# Own title art

The Cube and Triangle samples are real titles (`shell/titles.conf`) and have no published art,
so the prototype shows a frame of their own render. Each frame is painted on the CPU from the
sample's own reference, the one the board's checks compare the GPU's output against:

| File | Sample | Reference | Pose | Size |
|---|---|---|---|---|
| `cube_library_600x900.jpg` | `tests/graphics/cube_kms` | `tests/graphics/cube_ref.h` (`cube_frame_matrix`, `ref_tris`, `ref_pixel`) | frame 0: yaw 35, pitch 28 | 1200x1800, downscaled |
| `cube_library_hero.jpg` | `tests/graphics/cube_kms` | same | frame 0 | 3840x1240, downscaled |
| `triangle_library_600x900.jpg` | `tests/graphics/tri_kms` | `tests/graphics/tri_ref.h` (`tri_ref_init`), vertices `k_tri` of `tri_kms.c` | no slide | 1200x1800, downscaled |
| `triangle_library_hero.jpg` | `tests/graphics/tri_kms` | same | no slide | 3840x1240, downscaled |

The clear colour (0x202020), the yellow and the cube's checker colours are the samples' own
values. The sizes match the Steam library art the other entries use (600x900 cover, 1920x620
hero); the projection takes the aspect of the painted size, as the samples take the display's.

Pixels the reference leaves unjudged (within 1/32 px of an edge or a checker line) take the
colour of the pixel to their left. Rebuild:

```sh
cc -O2 -I ../../../tests/graphics refframe.c -o refframe -lm
./refframe cube 1200 1800 0 c_cov.ppm  && ffmpeg -i c_cov.ppm  -vf scale=600:900:flags=area  -q:v 2 cube_library_600x900.jpg
./refframe cube 3840 1240 0 c_hero.ppm && ffmpeg -i c_hero.ppm -vf scale=1920:620:flags=area -q:v 2 cube_library_hero.jpg
./refframe tri  1200 1800 0 t_cov.ppm  && ffmpeg -i t_cov.ppm  -vf scale=600:900:flags=area  -q:v 2 triangle_library_600x900.jpg
./refframe tri  3840 1240 0 t_hero.ppm && ffmpeg -i t_hero.ppm -vf scale=1920:620:flags=area -q:v 2 triangle_library_hero.jpg
```

Unlike `private/covers/`, these are this project's own work and are committed.
