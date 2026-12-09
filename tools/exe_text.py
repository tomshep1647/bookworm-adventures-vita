#!/usr/bin/env python3
"""exe_text.py EXE OUT - the menu and dialog text the original C++ engine drew, read from your own copy of the exe into the overlay.

The C++ side of the original (main menu, user dialogs, Hall of Fame defaults, ...) kept its text as strings in the exe. This port's source has none of
that text: it asks for each line by an ID (engine.c, xt()). Here each ID names the SHA-1 (first 16 hex digits) of the exe string it stands for, so the
repository holds no text from the game. The tool hashes every printable string in the exe and writes OUT as "ID<TAB>text" lines; OUT lives under
build/overlay (git-ignored). Without it the game shows its own neutral fallback wording.
"""
import hashlib, re, sys

TEXT = [
    ("ann_tome_a", "c3880a3901bea253"),
    ("ann_tome_b", "50da6d4fe572cbd6"),
    ("ann_mg_a", "a7e189742bbc925f"),
    ("ann_mg_b", "fb3075dfb3c5a0f7"),
    ("ann_mg_also", "00d5cdaa1a918886"),
    ("ann_arena_a", "4026bb0f99243cbd"),
    ("ann_arena_b", "a74506e1278d8d50"),
    ("ann_arena_also", "3a23f952ab0486e2"),
    ("ann_exp_a", "bb5483f758411905"),
    ("ann_exp_b", "03de58b44162d7a3"),
    ("ann_exp_also", "794f0460a836dda5"),
    ("ann_mp_a", "a57342db61e46903"),
    ("ann_mp_b", "9c0b79a2471c3211"),
    ("click_continue", "76eade2c713d2985"),
    ("click_skip", "4671c4163834f462"),
    ("user_blank", "41a26d8706a10d8c"),
    ("user_spaces", "e995118b0500dde6"),
    ("user_taken", "f7b6ae599aa3e072"),
    ("user_welcome", "c28b4711b67cdf5e"),
    ("quit_text", "e92d620b61685629"),
    ("arena_unlock", "32bf49c8dec7e4ff"),
    ("arena_title", "13a2f99273b63cd6"),
    ("change_user", "6e64537a87b8d0aa"),
    ("hof_word0", "d3968f1bde218a64"),
    ("hof_word1", "00e337445414e65d"),
    ("hof_word2", "dc79a66d89380a3f"),
    ("hof_word3", "6b9026da69516615"),
    ("hof_word4", "dc16dfa97b5897df"),
    ("hof_word5", "337211e265fe6889"),
    ("hof_word6", "f55fca33dd6dd203"),
    ("hof_word7", "f69d9b9b01867512"),
    ("hof_word8", "a8df7b671cd72e7f"),
    ("hof_word9", "b48813fa0aece2d1"),
    ("hof_wname0", "e6d377c01edf2157"),
    ("hof_wname1", "b0ad816b05c1e794"),
    ("hof_wname2", "8eb4d8cb5529ed70"),
    ("hof_wname3", "7bba72e7c51486f7"),
    ("hof_wname4", "cc042292474fdb58"),
    ("hof_wname5", "e6f732547934b82a"),
    ("hof_wname6", "8a2ab830100013d3"),
    ("hof_wname7", "5213715efe8b3a4f"),
    ("hof_wname8", "6c6b1b2b3ecc0e69"),
    ("hof_wname9", "a4384d5f5de1f598"),
    ("hof_power0", "4dca1b0ef825a55a"),
    ("hof_power1", "50f27cd8f4589ebe"),
    ("hof_power2", "c71e1074e6a6f99c"),
    ("hof_power3", "60b543bfaaf4e167"),
    ("hof_power4", "5d334d40745de2f5"),
    ("hof_power5", "472773a6ed75d541"),
    ("hof_power6", "a148b6cf46ce2d93"),
    ("hof_power7", "5d569dfc13001c8b"),
    ("hof_power8", "2121f63fa2843c8a"),
    ("hof_power9", "7a334b8538f531d0"),
    ("hof_boss0", "3d7346140016dfa4"),
    ("hof_boss1", "2121f63fa2843c8a"),
    ("hof_boss2", "7a126968f1064918"),
    ("hof_boss3", "0f9fe690f38da679"),
    ("hof_boss4", "50ccaf3595687ca5"),
    ("hof_boss5", "41126fc03289a05d"),
    ("hof_boss6", "75c450c3f963befb"),
    ("hof_boss7", "e7e312fea4c2c1aa"),
    ("hof_boss8", "5753a498f025464d"),
    ("hof_boss9", "d8cd6e39273c5a2b"),
    ("hof_skill0", "bc634fab808d81ba"),
    ("hof_skill1", "d5e6c5465edbd43c"),
    ("hof_skill2", "ef547badb8b0801d"),
    ("hof_skill3", "5679d1cbe2eea8da"),
    ("hof_skill4", "7a9e9bdd9f591c96"),
    ("hof_skill5", "24eda4b64b03f565"),
    ("hof_skill6", "3d1f68889f797b5c"),
    ("hof_skill7", "44dcdee3f51270bb"),
    ("hof_skill8", "54274c1b66e4db91"),
    ("hof_skill9", "9b82e34cf1b411b2"),
]


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    d = open(sys.argv[1], 'rb').read()
    found = {}
    for m in re.finditer(rb'[\x20-\x7e]{2,}', d):
        found.setdefault(hashlib.sha1(m.group()).hexdigest()[:16], m.group().decode('latin-1'))
    missing = [i for i, h in TEXT if h not in found]
    if missing:
        sys.exit('exe_text: %d of %d lines not found in %s (a different version of the game?): %s' % (len(missing), len(TEXT), sys.argv[1], ', '.join(missing)))
    with open(sys.argv[2], 'w') as f:
        for i, h in TEXT:
            f.write('%s\t%s\n' % (i, found[h]))
    print('exe_text: %d lines -> %s' % (len(TEXT), sys.argv[2]))


if __name__ == '__main__':
    main()
