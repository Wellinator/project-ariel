#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - tools/radv_draw_ref/radv_draw_ref.c with five color attachments instead of one (radv_ref.sh).

    radv_mrt.py IN.c OUT.c

Each replacement must match exactly once: a change of the tool stops this instead of changing the reference."""
import sys

EDITS = (
    ('.attachmentCount = 1, .pAttachments = &att,',
     '.attachmentCount = 5, .pAttachments = (VkPipelineColorBlendAttachmentState[5]){ att, att, att, att, att },'),
    ('.colorAttachmentCount = 1, .pColorAttachmentFormats = &fmt,',
     '.colorAttachmentCount = 5, .pColorAttachmentFormats = (VkFormat[5]){ fmt, fmt, fmt, fmt, fmt },'),
    ('	CHECK(vkCreateImageView(dev, &ivci, NULL, &view), 1);\n',
     '	CHECK(vkCreateImageView(dev, &ivci, NULL, &view), 1);\n'
     '	VkImage im[4];\n	VkImageView iv[4];\n'
     '	for (int k = 0; k < 4; k++) {      /* freed with the process */\n'
     '		VkDeviceMemory m;\n		VkImageViewCreateInfo ci = ivci;\n'
     '		CHECK(vkCreateImage(dev, &imci, NULL, &im[k]), 1);\n'
     '		CHECK(vkAllocateMemory(dev, &mai, NULL, &m), 1);\n'
     '		CHECK(vkBindImageMemory(dev, im[k], m, 0), 1);\n'
     '		ci.image = im[k];\n		CHECK(vkCreateImageView(dev, &ci, NULL, &iv[k]), 1);\n	}\n'),
    ('	VkRenderingInfo rinfo = {\n',
     '	VkRenderingAttachmentInfo cai5[5] = { cai, cai, cai, cai, cai };\n'
     '	for (int k = 0; k < 4; k++)\n		cai5[k + 1].imageView = iv[k];\n	VkRenderingInfo rinfo = {\n'),
    ('.layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &cai,',
     '.layerCount = 1, .colorAttachmentCount = 5, .pColorAttachments = cai5,'),
)
text = open(sys.argv[1], encoding='utf-8').read()
for old, new in EDITS:
    if text.count(old) != 1:
        sys.exit(f'[error] {text.count(old)} times in {sys.argv[1]}: {old.strip()}')
    text = text.replace(old, new)
open(sys.argv[2], 'w', encoding='utf-8').write(text)
