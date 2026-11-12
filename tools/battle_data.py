#!/usr/bin/env python3
"""battle_data.py - what the scripts say about the battle: creatures, attacks, defenses, effects, gems, ailments, items, treasures, the damage table.

Usage: python3 tools/battle_data.py [OUT.json]        (default build/battle_data.json; build/ is git-ignored, the output is never committed)
Needs `make extract` (build/extracted/scripts/*.luc) and `make build/battle` (the PC engine; its --dump-data mode instantiates every class in the VM).

Two sources, merged:
  1. the VM (build/battle --dump-data): every creature/effect/item/treasure class built by its own constructor with gTimedMode false, so values are what
     the shipped scripts produce for Adventure mode (not Arena) - no hand re-reading of branches;
  2. the bytecode (tools/luac50.py): for each class which constructor argument ends up in which field (the "meaning of each number"), which methods a creature
     overrides, source lines and functions as evidence, and where the letter values are read.
Evidence strings are "scripts/<file>.luc:<function>:<source line>" (function names from the closure that defines them, as tools/dis.py shows).
Game text (names, lore, descriptions) goes into the JSON because that is the point of the dump; the JSON stays in build/ and docs/battle_data.md only has counts.
"""
import glob
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from luac50 import load            # noqa: E402
from dis import D, N               # noqa: E402

SCRIPTS = os.path.join(ROOT, 'build', 'extracted', 'scripts')
RAW = os.path.join(ROOT, 'build', 'battle_data_raw.json')

# ------------------------------------------------------------------ bytecode helpers
WRITES_A = {0, 1, 2, 3, 4, 5, 6, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 36, 37, 42, 43, 46, 48}   # ops that overwrite register A


def proto_names(f):
    """index of each child proto -> the name it is stored under (global, table field, member), as tools/dis.py finds it"""
    names = {}
    code = f['code']
    for pc, ins in enumerate(code):
        op, a, b, c, bx = D(ins)
        if op == 48:
            j = pc + 1 + f['protos'][bx]['nups']
            if j < len(code):
                op2, a2, b2, c2, bx2 = D(code[j])
                if op2 in (7, 39) and a2 == a and bx2 < len(f['k']):
                    names[bx] = str(f['k'][bx2])
                elif op2 in (9, 40) and c2 == a and b2 >= 250:
                    names[bx] = str(f['k'][b2 - 250])
                elif op2 == 41 and a2 == a and bx2 < len(f['k']):
                    names[bx] = str(f['k'][bx2])
    return names


def functions(f, base='main'):
    """yield (name, proto) for the chunk and every nested function"""
    yield base, f
    names = proto_names(f)
    for i, q in enumerate(f['protos']):
        yield from functions(q, names.get(i, '?'))


_cache = {}


def script(rel):
    """the parsed script, rel like 'creatures/Book1/Medusa' (case-insensitive file match)"""
    if rel in _cache:
        return _cache[rel]
    path = os.path.join(SCRIPTS, rel + '.luc')
    if not os.path.exists(path):
        d, b = os.path.split(path)
        for fn in os.listdir(d) if os.path.isdir(d) else []:
            if fn.lower() == b.lower():
                path = os.path.join(d, fn)
    _cache[rel] = load(path)[0] if os.path.exists(path) else None
    return _cache[rel]


def ev(rel, fname, line):
    return 'scripts/%s.luc:%s:%d' % (rel, fname, line)


def ctor_arg_map(f, argreg):
    """which constructor argument (argTable[k] / arg[k], k 0-based) is stored in which field of the new object: {field: k}.
    A small register-source tracker over GETTABLE/MOVE/SETTABLE/SETMEMBER; branches are ignored (a field set from two arguments keeps the first)."""
    src, fields, last, last_pc = {}, {}, {}, {}      # last: the argument a register held a few instructions ago, kept across a `x = arg or default` default load
    code, kk = f['code'], f['k']
    for pc, ins in enumerate(code):
        op, a, b, c, bx = D(ins)
        if op in (6, 36) and b == argreg and c >= 250 and isinstance(kk[c - 250], (int, float)):
            src[a] = last[a] = int(kk[c - 250])
            last_pc[a] = pc
            continue
        if op == 0:
            if b in src:
                src[a] = last[a] = src[b]
                last_pc[a] = pc
            else:
                src.pop(a, None)
            continue
        if op in (9, 40) and b >= 250 and isinstance(kk[b - 250], str) and c < 250 and (c in src or (c in last and pc - last_pc[c] <= 8)):
            fields.setdefault(kk[b - 250], src.get(c, last.get(c)))
        elif op == 41 and (a in src or (a in last and pc - last_pc[a] <= 8)) and bx < len(kk) and isinstance(kk[bx], str):
            fields.setdefault(kk[bx], src.get(a, last.get(a)))
        elif op in WRITES_A:
            src.pop(a, None)
    return fields


def class_ctor_args(rel):
    """{'init_line', 'args': {field: k}} for the class script's Init (the function the C++-style constructors call)"""
    f = script(rel)
    if not f:
        return None
    best = None
    for name, p in functions(f):
        if name == 'Init' and p['line'] > 0:
            if p['va']:
                reg = p['np']
            else:
                reg = next((i for i, l in enumerate(p['locs'][:p['np']]) if l[0] in ('argTable', 'arg')), None)
            m = ctor_arg_map(p, reg) if reg is not None else {}
            if best is None or len(m) > len(best['args']):
                best = {'evidence': ev(rel, 'Init', p['line']), 'args': m}
    return best


def method_list(rel):
    f = script(rel)
    if not f:
        return []
    return sorted({n for n, p in functions(f) if p['line'] > 0 and n not in ('?', 'main')})


def lines_of_constant(rel, fname, const, ops=(5, 42, 37)):
    """source lines in function `fname` that read global/member `const`"""
    f = script(rel)
    out = []
    if not f:
        return out
    for name, p in functions(f):
        if name != fname:
            continue
        for pc, ins in enumerate(p['code']):
            op, a, b, c, bx = D(ins)
            if op in ops and bx < len(p['k']) and p['k'][bx] == const:
                out.append(p['lines'][pc] if pc < len(p['lines']) else 0)
    return sorted(set(out))


# ------------------------------------------------------------------ the data
def run_dump():
    exe = os.path.join(ROOT, 'build', 'battle')
    if not os.path.exists(exe):
        subprocess.check_call(['make', 'build/battle'], cwd=ROOT)
    pak = os.path.join(ROOT, 'input', 'main.pak')
    r = subprocess.run([exe, '--dump-data', RAW, pak], cwd=ROOT, capture_output=True, text=True)
    if r.returncode != 0 or not os.path.exists(RAW):
        sys.exit('dump failed:\n' + r.stdout[-2000:] + r.stderr[-2000:])
    return json.load(open(RAW))


# what the attack wrapper's constructor arguments are called in the scripts' own field names (checked against the bytecode below)
GLOSS = {
    'mMin': 'turns before the attack may be used (the creature counts one per turn; AttackBaseClass:CanAttack needs mMin <= mRateCounter)',
    'mMax': 'turns by which it becomes urgent (urgency grows from 1 to 100 between mMin and mMax; equal values = 100 at mMin; mMax below mMin = always 1)',
    'mAnim': 'the creature .pam played', 'mFrameName': 'the .pam label of the attack animation',
    'mLore': 'attack name shown in the lore panel', 'mExtraLore': 'second line shown in the lore panel (what it does)',
}


FIELD_GLOSS = {
    'mDamage': 'damage in hearts (DamageEffect: dealt once; ailments: per turn)', 'mDuration': 'turns the effect lasts', 'mNumTurns': 'turns lost (stun/freeze/petrify)',
    'mChance': 'percent chance (resist/purify)', 'mResistAmt': 'percent chance to resist', 'mMinDamage': 'smallest damage per turn (bleed/burn decay)',
    'mOffensive': 'true if it is applied to the opponent', 'mWeakTo': 'word category it is weak to', 'mWeakMult': 'damage multiplier for that category',
    'mHealAmt': 'hearts restored', 'mNum': 'how many tiles', 'mNumToChange': 'how many vowels become consonants', 'mWordLen': 'word length that triggers it',
    'mDamageMult': 'multiplier applied to the damage', 'mReduceAmount': 'hearts of damage prevented', 'mApplyToSelf': 'applies to the caster',
    'mStackDuration': 'repeats extend the duration instead of stacking effects', 'mOnlyRemovableWhenUsed': 'lasts until the next attack, not for turns'}


def effect_summary(e):
    """one effect instance from the dump -> {class, numbers: {field: value}}"""
    if not isinstance(e, dict):
        return e
    nums = {k: v for k, v in e.items() if isinstance(v, (int, float, bool)) and k.startswith('m')}
    return {'class': e.get('_class'), 'fields': nums}


def creature_entry(book, name, ent, ctor):
    rel = 'creatures/Book%d/%s' % (book, name)
    o = ent.get('object')
    if o is None:
        return {'book': book, 'file': ent['file'], 'error': ent.get('error')}
    out = {'book': book, 'file': ent['file'], 'class': ent.get('class_name', name), 'name': o.get('mName'), 'xp': o.get('mXP'),
           'verbosity': o.get('mVerbosity'), 'boss_sequence_name': o.get('mBossSequenceName'),
           'mid_boss': o.get('mMidBoss'), 'final_boss': o.get('mFinalBoss'), 'health_hint': o.get('mHealth')}
    out['treasure_dropped'] = (o.get('mTreasure') or {}).get('_class') if isinstance(o.get('mTreasure'), dict) else None
    f = script(rel)
    out['evidence_init'] = [ev(rel, 'Init', p['line']) for n, p in functions(f) if n == 'Init' and p['line'] > 0][:1] if f else []
    attack_lines = lines_of_constant(rel, 'Init', 'PAMAttackWrapper')
    out['attacks'] = []
    for i, a in enumerate(o.get('mAttacks') or []):
        if not isinstance(a, dict):
            continue
        effs = [effect_summary(x) for x in (a.get('mEffectInstances') or [])]
        out['attacks'].append({
            'class': a.get('_class'), 'name': a.get('mLore'), 'description': a.get('mExtraLore'), 'label': a.get('mFrameName'),
            'min_turns': a.get('mMin'), 'max_turns': a.get('mMax'), 'type': a.get('mType'), 'effects': effs,
            'lore_icon_cels': a.get('mLoreIconCels'),
            'sounds': len(a.get('mAttackSounds') or []),
            'evidence': ev(rel, 'Init', attack_lines[i]) if i < len(attack_lines) else ev(rel, 'Init', 0)})
    out['attack_evidence_lines'] = attack_lines
    out['defenses'] = []
    for d in o.get('mDefenses') or []:
        if isinstance(d, dict):
            out['defenses'].append({'class': d.get('_class'), 'label': d.get('mFrameName') or d.get('mLabel'),
                                    'effects': [effect_summary(x) for x in (d.get('mEffectInstances') or [])],
                                    'fields': {k: v for k, v in d.items() if isinstance(v, (int, float, bool)) and k.startswith('m')}})
    methods = method_list(rel)
    out['methods_defined'] = methods
    out['overrides_attack_logic'] = [m for m in methods if m in ('GetAttack', 'ChooseAttack', 'StartAttack', 'PerformNextAttack', 'SetFirstAttack', 'CanAttack',
                                                                 'FinishedAttackSequence', 'AttackApplied', 'UpdateIdle', 'RespondToAttack', 'SubmitPressed')]
    fa = o.get('mFirstAttack')
    out['first_attack'] = fa.get('mLore') if isinstance(fa, dict) else None      # PAMBasedEnemy.SetFirstAttack(t, attack): performed once, before the normal choice (StartAttack)
    out['skip_turn'] = o.get('mSkipTurn')
    out['timer_threshold_arena'] = o.get('mTimerThreshhold')
    out['other_numbers'] = {k: v for k, v in o.items() if isinstance(v, (int, float, bool)) and k in (
        'mNudgeX', 'mNudgeY', 'mAllowOverkill', 'mNumHeads', 'mIntroSkipFrame')}
    return out


def selection_rules():
    """how an enemy chooses its attack each turn: the functions, their evidence lines, and the rule in words (checked by reading the bytecode, see docs/battle_data.md)"""
    cb = script('creatures/CreatureBaseClass')
    rows = {n: p for n, p in functions(cb)} if cb else {}

    def e(fn, rel='creatures/CreatureBaseClass'):
        f = script(rel)
        for n, p in functions(f):
            if n == fn and p['line'] > 0:
                return ev(rel, fn, p['line'])
        return None
    return {
        'steps': [
            {'step': 'each turn every attack whose AttackBaseClass/PAMAttackWrapper:CanAttack is true is a candidate: mMin <= mRateCounter (and every effect instance AttackAllowed)',
             'evidence': [e('GetAttack'), ev('attacks/PAMAttackWrapper', 'CanAttack', 116)]},
            {'step': 'each candidate gets an urgency from GetUrgency: 100 if mMax == mMin and ready; 1 if mMax < mMin; otherwise int((counter - mMin + 1) / (mMax - mMin + 1) * 100) clamped to 1..100',
             'evidence': [ev('attacks/PAMAttackWrapper', 'GetUrgency', 98)]},
            {'step': 'common.UrgencyChooser: if any candidate has urgency >= 100 ("required") one of those is taken (the only one, or uniformly at random among several); otherwise a weighted random draw: rval = NextRand() % sum(urgencies), walk the list adding urgencies until rval is below the running total. The chosen attack\'s mRateCounter becomes 0',
             'evidence': [e('GetAttack'), 'scripts/common.luc:UrgencyChooser:648']},
            {'step': 'before the normal choice, a creature with a first attack (PAMBasedEnemy.SetFirstAttack(t, attack) in Init) performs it once: StartAttack sets mCurrentAttack = mFirstAttack unless mAlreadyPerformed',
             'evidence': [e('StartAttack')]},
            {'step': 'every turn the creature adds 1 to every attack\'s mRateCounter (and subtracts 1 from each defense\'s counter while it is above 0)',
             'evidence': [e('UpdateCommon')]},
        ],
        'overrides_in_creature_scripts': 'per creature: overrides_attack_logic (methods that replace the above) and first_attack_set',
        'note': 'whether the attack is announced or the first attack is forced (SetFirstAttack) is per creature; the urgency weighting itself is common.UrgencyChooser, read it before relying on probabilities',
    }


def letter_values(raw):
    """where per-letter values live: nothing in the scripts assigns them; list every function that reads the tables"""
    readers, writers = [], []
    for rel_path in glob.glob(os.path.join(SCRIPTS, '**', '*.luc'), recursive=True):
        rel = os.path.relpath(rel_path, SCRIPTS)[:-4].replace(os.sep, '/')
        if '/wordlists/' in rel or '/dialog/' in rel:
            continue
        f = load(rel_path)[0]
        for name, p in functions(f):
            code = p['code']
            for pc, ins in enumerate(code):
                op, a, b, c, bx = D(ins)
                if op in (5, 37, 42) and bx < len(p['k']) and p['k'][bx] in ('LETTER_BONUSES', 'ORIGINAL_LETTER_BONUSES'):
                    tbl = p['k'][bx]
                    line = p['lines'][pc] if pc < len(p['lines']) else 0
                    readers.append({'where': ev(rel, name, line), 'table': tbl})
                    for j in range(pc + 1, min(pc + 12, len(code))):       # a store into the table loaded in register a, before the register is reused
                        op2, a2, b2, c2, bx2 = D(code[j])
                        if op2 in (9, 38, 40) and b2 < 250 and b2 == a:
                            writers.append({'where': ev(rel, name, p['lines'][j] if j < len(p['lines']) else 0), 'table': tbl})
                        if op2 in WRITES_A and a2 == a:
                            break
    orig_writers = [w for w in writers if w['table'] == 'ORIGINAL_LETTER_BONUSES']
    return {
        'values_defined_in_scripts': bool(orig_writers),
        'stores_into_ORIGINAL_LETTER_BONUSES_in_scripts': orig_writers,
        'stores_into_LETTER_BONUSES_in_scripts (treasures, restore)': sorted(w['where'] for w in writers if w['table'] == 'LETTER_BONUSES'),
        'who_fills_it': 'C++: main.lua only creates the empty ORIGINAL_LETTER_BONUSES, flags it "lidw" and copies it into LETTER_BONUSES in RestoreLetterValues; no script stores a letter value into it',
        'applied_in': 'script: TileEngine:GetWordValue / GetFullWordValue / ChangeLetter use 1 + LETTER_BONUSES[letter]; Tile:ComputePipCel reads it for the pip colour; treasures edit LETTER_BONUSES',
        'readme_values_used_by_our_engine': {'A E I O U D G L N R S T': 1, 'B C F H M P': 1.25, 'V W Y': 1.5, 'J K': 1.75, 'X Z': 2, 'Qu': 2.75,
                                             'source': "the owner's readme.html (adjusted word length); stored as bonus = value - 1"},
        'readers': sorted(readers, key=lambda r: r['where'])}


def main():
    out_path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'build', 'battle_data.json')
    if not os.path.isdir(SCRIPTS):
        sys.exit('run make extract first (build/extracted/scripts is missing)')
    raw = run_dump()
    consts = raw['constants']
    data = {'meta': {'sources': ['build/battle --dump-data (the scripts run in our VM, gTimedMode false)', 'bytecode via tools/luac50.py'],
                     'note': 'git-ignored; contains game text; do not commit or share'}}
    # damage table: gDamageByWordLength is indexed by adjusted word length - 1 in the 0-based dialect
    dmg = consts.get('gDamageByWordLength')
    data['damage'] = {'table': dmg, 'index': 'adjusted word length minus 1 (the 0-based table: length 3 is [2])',
                      'by_length': {str(i + 1): v for i, v in enumerate(dmg)} if dmg else None,
                      'evidence': 'scripts/TileEngine.luc:main (gDamageByWordLength); users: BattleEngine/TileEngine (see readers below)',
                      'unit': 'hearts'}
    data['gems'] = {'bonus_pct': consts.get('GEM_BONUS_PCT'), 'original_bonus_pct': consts.get('ORIGINAL_GEM_BONUS_PCT'),
                    'spawn_by_word_length': consts.get('WORD_LENGTH_GEM_SPAWN_CHANCES'), 'max_spawn_word_length': consts.get('MAX_GEM_SPAWN_WORD_LENGTH'),
                    'alchemy_values': consts.get('GEM_ALCHEMY_VALUES'), 'highest_alchemy': consts.get('HIGHEST_GEM_ALCHEMY_VALUE'),
                    'classes_order': ['Amethyst', 'Sapphire', 'Emerald', 'Garnet', 'Ruby', 'Crystal', 'Diamond'],
                    'tile_classes': {k: v.get('class_fields') for k, v in raw['tiles'].items()},
                    'evidence': 'scripts/BattleEngine.luc:main (GEM_*, WORD_LENGTH_GEM_SPAWN_CHANCES); scripts/tiles/*.luc',
                    'spawn_index': 'adjusted word length itself (index 6 = 6 letters: the first with a 100% entry, an Amethyst, matching the readme\'s "at least 6"); unlike the damage table, which is length - 1',
                    'note': 'entries are [[percent, gem class], ...] per length; a Topaz tile exists in scripts/tiles (not in the readme)'}
    data['letters'] = letter_values(raw)
    data['effects'] = {}
    for name, ent in raw['effects'].items():
        rel = 'effects/' + name
        info = class_ctor_args(rel)
        data['effects'][name] = {'file': ent.get('file'), 'ctor_args': info['args'] if info else None, 'ctor_evidence': info['evidence'] if info else None,
                                 'ctor_args_note': 'field -> index in the constructor arguments (0-based). Heuristic register tracking over the Init bytecode: a field set from a default constant near an argument load (mType, mDone, ...) can appear as a false hit; read the evidence function when it matters',
                                 'field_gloss': {k: FIELD_GLOSS[k] for k in (info['args'] if info else {}) if k in FIELD_GLOSS},
                                 'class_fields': ent.get('class_fields'), 'default_instance': ent.get('object'), 'error': ent.get('error')}
    data['ailments'] = {k: data['effects'][k] for k in data['effects'] if 'Ailment' in k or k in (
        'StunEffect', 'FreezeEffect', 'PetrifyEffect', 'DamageMultiplierEffect', 'InvincibleEffect', 'LockTileEffect', 'PoisonTileEffect', 'DestroyedTileEffect', 'FireTileEffect')}
    data['items'] = {k: {'file': v['file'], 'class_fields': v.get('class_fields'), 'object': v.get('object'), 'error': v.get('error')} for k, v in raw['items'].items()}
    data['treasures'] = {k: {'file': v['file'], 'class_fields': v.get('class_fields'), 'object': v.get('object'), 'error': v.get('error'),
                             'methods': method_list('treasures/' + k)} for k, v in raw['treasures'].items()}
    data['attack_classes'] = {}
    for name in ('PAMAttackWrapper', 'PAMDefaultDefend', 'RegenerateHealth', 'LexDefaultAttack'):
        rel = ('defenses/' if 'Defend' in name else 'attacks/') + name
        info = class_ctor_args(rel)
        data['attack_classes'][name] = {'ctor_args': info['args'] if info else None, 'ctor_evidence': info['evidence'] if info else None,
                                        'ctor_args_note': 'field -> index in the constructor arguments (0-based); the effect instance is argument 0 (stored in mEffectInstances[0])',
                                        'gloss': {k: GLOSS[k] for k in (info['args'] if info else {}) if k in GLOSS}}
    data['selection'] = selection_rules()
    data['creatures'] = {}
    for book in (1, 2, 3):
        for name, ent in raw['creatures_book%d' % book].items():
            data['creatures']['Book%d/%s' % (book, name)] = creature_entry(book, name, ent, None)
    data['constants_all'] = consts
    # counts, for the summary line and docs/battle_data.md
    cr = data['creatures']
    data['meta']['counts'] = {
        'creatures': len(cr), 'creatures_with_error': sum(1 for c in cr.values() if c.get('error')),
        'attacks': sum(len(c.get('attacks', [])) for c in cr.values()), 'defenses': sum(len(c.get('defenses', [])) for c in cr.values()),
        'creatures_overriding_attack_logic': sum(1 for c in cr.values() if c.get('overrides_attack_logic')),
        'effect_classes': len(data['effects']), 'item_classes': len(data['items']), 'treasure_classes': len(data['treasures']),
        'tile_classes': len(raw['tiles']), 'constants': len(consts)}
    with open(out_path, 'w') as fh:
        json.dump(data, fh, indent=1, sort_keys=False)
    print('wrote %s: %s' % (out_path, json.dumps(data['meta']['counts'])))


if __name__ == '__main__':
    main()
