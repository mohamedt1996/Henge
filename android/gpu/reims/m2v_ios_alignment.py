#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""iOS shaders' 16-byte loads from buffers bound at 4-byte offsets. Run by android_port.py on the metal2vulkan checkout.

iOS lets an app bind a constant buffer at any multiple of 4, and Apple's GPUs read a float4 there. The AIR still
says align 16, and metal2vulkan took it at its word: it read a whole uvec4 at the address rounded down to 16. iPadOS
27's default wallpaper binds its scene's settings at 0xac, so its matrix was read 12 bytes early and the whole scene
fell into one thin line. In a shader built for iOS (its target triple) such a load is now read as its four words.
macOS's shaders keep the one-uvec4 load.

Each edit must match exactly once, so a changed upstream stops the build.

usage: m2v_ios_alignment.py METAL2VULKAN_DIR"""
import pathlib
import sys

EDITS = {
    'crates/metal2vulkan/src/memory/leaf.rs': [
        ("""/// The leaf of an access of AIR type `ty` with alignment `align` bytes (1 when unstated), or the
""", """/// Whether `m` is built for iOS, where a buffer binds at any multiple of 4 whatever its type's
/// alignment: an access's stated 16 bytes are then a word's (Henge, m2v_ios_alignment.py).
pub fn word_bound(m: &metal2vulkan_air::ir::Module) -> bool {
    m.parts()
        .triple
        .and_then(|t| m.symbols().as_str(t))
        .is_some_and(|t| t.contains("-ios"))
}

/// The leaf of an access of AIR type `ty` with alignment `align` bytes (1 when unstated), or the
"""),
        ("""    let path = if bytes == 16 && align >= 16 {
""", """    let path = if bytes == 16 && align >= 16 && !word_bound(&e.module) {
"""),
    ],
    'crates/metal2vulkan/src/lower/access/copy.rs': [
        ("""    let unit = unit_of(
        (&dst, arg_align(call, 0)),
        from.as_ref().map(|f| (f, arg_align(call, 1))),
        &span,
    );
""", """    // An iOS shader's buffers are aligned to a word, whatever the call says (m2v_ios_alignment.py).
    let most = match crate::memory::leaf::word_bound(&cx.entry.module) {
        true => 4,
        false => u64::MAX,
    };
    let unit = unit_of(
        (&dst, arg_align(call, 0).min(most)),
        from.as_ref().map(|f| (f, arg_align(call, 1).min(most))),
        &span,
    );
"""),
    ],
}

for rel, edits in EDITS.items():
    path = pathlib.Path(sys.argv[1]) / rel
    text = path.read_text()
    for old, new in edits:
        if new in text:
            continue
        if text.count(old) != 1:
            sys.exit(f'm2v_ios_alignment: {rel}: {old.splitlines()[0].strip()!r} not found once; upstream changed')
        text = text.replace(old, new)
    path.write_text(text)
print('m2v_ios_alignment: iOS shaders read 16-byte values by the word')
