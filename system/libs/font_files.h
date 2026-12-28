// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the system's font files: Noto, unchanged, SIL Open Font License 1.1
 * (sdk/PROPOSAL-font.md 1A, THIRD-PARTY.md). They are not versioned: tools/fetch_pinned.py --fonts
 * reads this list, downloads them and checks them, and font_files.c checks them again on the board.
 *
 * NotoSans*: github.com/notofonts/notofonts.github.io, tag noto-monthly-release-2025.12.01 (commit
 * a58e4486), fonts/<family>/hinted/ttf; the four NotoSans files are byte for byte those of Fedora 44's
 * google-noto-sans-fonts 20251201-2. NotoSansCJK*: github.com/notofonts/noto-cjk, tag Sans2.004
 * (commit 523d033d), Sans/OTC. In each family's rows: light, regular, medium, bold; CJK
 * has no medium, since no set's name asks for one.
 */
#define FONT_FILES(F) \
	F("NotoSans-Light.ttf", 607136, "8bf10e8d399c5b70554eb76fe2629899a1098f1a8acb599804b76c619845ce0c") \
	F("NotoSans-Regular.ttf", 621572, "478c558ea716033cd60c03438f628dfa75694dcf6b5f6d505a2f05fd2b4f3823") \
	F("NotoSans-Medium.ttf", 619976, "635d93d1131d791f2576de90b3bb0f7cdf61929906e8420a61b5f7f8e76420bb") \
	F("NotoSans-Bold.ttf", 631484, "1df075a380fc7cb898acf64c1f7b3b4dd780de3caa860178bf929de35817a913") \
	F("NotoSansArabic-Light.ttf", 224604, "9cb5537575fbf84b250ea4478e6906fe32add7c3eca857808abc35ff7752d053") \
	F("NotoSansArabic-Regular.ttf", 234892, "bdff3e5659d67e67def05b33f749683b9376ae819d65d3dd62ac4640b3aaef48") \
	F("NotoSansArabic-Medium.ttf", 256492, "5aaa32f0fe7fdd828342aea06a3c645edb51bcea2620af68b4c385a3b9fb0c42") \
	F("NotoSansArabic-Bold.ttf", 261460, "4e5462d2e8be880317b9f49b5b2da109ddb6a3563d91cc604b67f3535832a555") \
	F("NotoSansThai-Light.ttf", 35508, "7c80ff717c98ce61e8804a0cc9285357c24755ac2d622ce53e3df7d1c9978672") \
	F("NotoSansThai-Regular.ttf", 37780, "61cf814eec46b294d6ea4401ac295d0cecd5207bd2331dcc5a15e7301d30ee44") \
	F("NotoSansThai-Medium.ttf", 38296, "11bc8f6cf3523241995f07225fcc7d8e25eb55064fbfa39281a5e44dcd59f5f5") \
	F("NotoSansThai-Bold.ttf", 37824, "2ac6c6e8a478e23b15f76e4894af1fa2210f8f350e4e6e54aad530bec03efbfb") \
	F("NotoSansCJK-Light.ttc", 18160344, "872def437cf8b9c41bf1736da891e34a8c25b764c0c4a51418d3745570660f42") \
	F("NotoSansCJK-Regular.ttc", 19484784, "b76b0433203017ca80401b2ee0dd69350349871c4b19d504c34dbdd80541690a") \
	F("NotoSansCJK-Bold.ttc", 20050760, "faa5f3656a78b2e2d450d27fe8382c778bc2b6bb5ea29c986664a6a435056ceb")
#define FONT_CJK_JAPANESE 0     /* the faces of NotoSansCJK-*.ttc, by their name tables */
#define FONT_CJK_CHINESE 2      /* simplified */
