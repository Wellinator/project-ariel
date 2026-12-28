/* SPDX-License-Identifier: MIT
 * Ariel's FreeType: its own options less what is not needed to draw an outline unhinted
 * (sdk/PROPOSAL-font.md 4A): compressed and Macintosh containers, bitmaps, colour, variable fonts
 * (they open in their default form), the bytecode of the hinting */
#include <freetype/config/ftoption.h>
#undef FT_CONFIG_OPTION_ENVIRONMENT_PROPERTIES
#undef FT_CONFIG_OPTION_USE_LZW
#undef FT_CONFIG_OPTION_USE_ZLIB
#undef FT_CONFIG_OPTION_MAC_FONTS
#undef FT_CONFIG_OPTION_GUESSING_EMBEDDED_RFORK
#undef FT_CONFIG_OPTION_INCREMENTAL
#undef FT_CONFIG_OPTION_SVG
#undef TT_CONFIG_OPTION_EMBEDDED_BITMAPS
#undef TT_CONFIG_OPTION_COLOR_LAYERS
#undef TT_SUPPORT_COLRV1
#undef TT_CONFIG_OPTION_GX_VAR_SUPPORT
#undef TT_CONFIG_OPTION_VARC
#undef TT_CONFIG_OPTION_BDF
#undef TT_CONFIG_CMAP_FORMAT_15
#undef TT_CONFIG_OPTION_BYTECODE_INTERPRETER
#undef TT_USE_BYTECODE_INTERPRETER
#undef TT_CONFIG_OPTION_SUBPIXEL_HINTING
#undef TT_SUPPORT_SUBPIXEL_HINTING_MINIMAL
