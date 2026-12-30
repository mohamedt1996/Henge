#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Metallibs without an extended header, read by metal2vulkan. Run by android_port.py on its checkout.

The tag list after a metallib's function table (the extended header) is not in the libraries iPadOS 27's own Metal
compiler writes (MTLWriteMetalLibToMemoryBuffer, file version 1.2.2): the public metadata starts where the table ends.
The reader took the metadata's first bytes for a tag and refused every shader of the iPad guest ("Invalid library
file"), and the guest's first pipeline then ended the app. A table that ends at the public metadata has no such list.

The edit must match exactly once, so a changed upstream stops the build.

usage: m2v_no_extended_header.py METAL2VULKAN_DIR"""
import pathlib
import sys

FILE = 'crates/metal2vulkan-air/src/container/mtlb.rs'
OLD = """    let (extended, _) = tags::read_list(file, at, file.len())?;
"""
NEW = """    // iPadOS's compiler writes no extended header: its public metadata starts at the table's end.
    let extended = if at as u64 == header.public_metadata.offset {
        Vec::new()
    } else {
        tags::read_list(file, at, file.len())?.0
    };
"""

path = pathlib.Path(sys.argv[1]) / FILE
text = path.read_text()
if text.count(OLD) != 1:
    sys.exit(f'{FILE}: the extended header\'s read is not there once')
path.write_text(text.replace(OLD, NEW))
