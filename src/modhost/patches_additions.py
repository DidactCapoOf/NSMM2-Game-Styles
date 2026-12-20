# Additions to SMM2Recomp's gamelib-src/patches.py made by this mod.
# 1) In player_update_hook, call the mod host before the original hook:
#      { extern void modhost_player_frame(Cpu *); modhost_player_frame(c); }
# 2) Append the two sections below at the end of patches.py (they read probes.txt and probes2.txt).
# 3) In gamelib_entry.c, add at the end:  #include "modhost.c"

# Mod host probes / call hooks (modhost.c): at the entry of each function listed in probes.txt (main+0x1600000 ..
# 0x1c00000: the editor, course requests, scenes), before its first instruction. With no probe log and no code mod
# hooking anything, it is one flag test; else modhost_call() logs the call (mods-code\probe_on.txt = 1) and gives it to
# the code mods that asked for that function (they may change the registers, or skip the function: return value x0).
def _probe_patch(gen, addr):
    ins = gen.lift(addr)
    if ins.kind != 'op':
        raise SystemExit(f'patches.py: probe at {addr:#x}: first instruction is {ins.kind}, not a plain one')
    return ('{ extern volatile int g_modprobe; if (__builtin_expect(g_modprobe, 0)) { extern int modhost_call(Cpu *, '
            f'uint64_t); if (modhost_call(c, {addr:#x}ull)) return; }} }} ' + ins.code)


for _line in open(_os.path.join(_os.path.dirname(_os.path.abspath(__file__)), 'probes.txt')):
    _line = _line.strip()
    if _line and not _line.startswith('#'):
        _a = MAIN + int(_line, 16)
        if _a not in PATCHES:
            PATCHES[_a] = _probe_patch


# Every other function entry (probes2.txt): its own flag byte g_hkmap[index], set by modhost.c only while a code mod
# hooks that function, so the cost when nobody hooks it is one byte test. (Entries whose first instruction is not a
# plain one are left without a hook.)
_P2 = {}


def _probe2_patch(gen, addr):
    ins = gen.lift(addr)
    if ins.kind != 'op':
        raise SystemExit(f'patches.py: probes2 at {addr:#x}: first instruction is {ins.kind}, not a plain one')
    return ('{ extern volatile unsigned char g_hkmap[]; if (__builtin_expect(g_hkmap[' + str(_P2[addr]) + '], 0)) { '
            f'extern int modhost_call(Cpu *, uint64_t); if (modhost_call(c, {addr:#x}ull)) return; }} }} ' + ins.code)


_i = 0
for _line in open(_os.path.join(_os.path.dirname(_os.path.abspath(__file__)), 'probes2.txt')):
    _line = _line.strip()
    if _line and not _line.startswith('#'):
        _a = MAIN + int(_line, 16)
        _P2[_a] = _i
        _i += 1
for _a in list(_P2):
    if _a not in PATCHES:
        PATCHES[_a] = _probe2_patch
