"""NSMB Wii enemies that SMM2 does not have, drawn over SMM2 parts the Wii style does not use otherwise (no new part
IDs: saved courses keep working). Same pipeline as enemy_wii.py (pre-rendered frame sequences re-rendered from the
Wii model and animation, framed like the NSMBU frames they replace). Only the look changes; the behaviour is the host
part's (see notas/enemigos_nuevos.md)."""
import sys
sys.path.insert(0, '/home/claude/tools')
import enemy_wii as EW
E = EW.E

HOSTS = {
    # Spike (throws rolling spike balls; NSMB Wii has no Spike) -> Huckit Crab (throws rocks)
    'WU_Enemy_gabon': ('kanibo', -35, {'wait': E('kanibo', 'wait_L'), 'parawait': E('kanibo', 'wait_L'),
                                        'throw': E('kanibo', 'throw_L1'), 'throw_held': E('kanibo', 'throw_L1')}),
    'WU_Enemy_gabonball': ('kanibo', 0, {'ball_model': E('kanibo_rock')}),
    # Goombrat (walks, turns at ledges; not in NSMB Wii) -> Walking Piranha Plant
    'WU_Enemy_kakibo': ('pakkun_walk', -35, {'walk1': E('pakkun_walk', 'walk'), 'damage': E('pakkun_walk', 'walk', 8),
                                              'swim': E('pakkun_walk', 'walk'), 'swim_wait': E('pakkun_walk', 'walk')}),
    # Grinder / saw (moves on tracks, hurts; not in NSMB Wii) -> Urchin (moves on paths, hurts). (Fuzzy was tried:
    # its fur and eyes are made by the Wii's TEV stages from an 8x8 texture, our renderer draws a black blob)
    'WU_Object_saw': ('unizo', 0, {'saw_model': E('unizo', 'wait', 320),
                                    'saw_maru_blink_model': E('unizo', 'wait', 320)}),
    # (segunda vuelta, 25-12) blue Spike Top (NSMBU only: walks on any surface, fast; the Wii style's Spike Top is
    # the red met_toge) -> Cooligan (slides along the ground; sunglasses attached at glasses_point). Its winged
    # version ('fly' frames) -> Para-Beetle (flying Buzzy you can ride), from another Wii archive.
    'WU_Enemy_togemetB': ('penguin2', -35, {'walk': E('penguin+glasses', 'attack_slow'),
                                             'fly': E('met_pata:met_pata', 'wait')}),
    # (tercera vuelta, 25-12: Diego eligió) Rocky Wrench (pops out of a manhole and throws wrenches; not in NSMB Wii)
    # -> Broozer (its body groups); its winged version ('fly' frames) -> Crowber, from the crow archive. The wrench
    # (spanner) stays NSMBU's: the host still throws it. (Broozer's 'wait' turns its back: its walk is used instead)
    'WU_Enemy_poo': ('crasher', -35, {'poo_half': E('crasher', 'walk'), 'throw_2': E('crasher', 'walk'),
                                       'throw_4_left_hand': E('crasher', 'run'), 'throw_held': E('crasher', 'walk'),
                                       'dead': E('crasher', 'dead'), 'fly': E('crow:crow', 'fly')}),
    # Stretch (walks along the top of a ground block, comes out/in; not in NSMB Wii) -> Bramball (walks over things)
    'WU_Enemy_netchi': ('ibaramushi', -20, {'walk': E('ibaramushi', 'walk_st_AR_m', 18),
                                            'in': E('ibaramushi', 'wait_A_LmRm'), 'out': E('ibaramushi', 'wait_A_LmRm'),
                                            'netch_shay': E('ibaramushi', 'wait_B_LmRm')}),
    # baby Blooper (chases swimming; NSMBU only) -> Cheep Chomp (chases swimming). One frame in NSMBU.
    'WU_Enemy_gessomini': ('bakubaku', -60, {'gesso_mini': E('bakubaku', 'swim')}),
}
EW.ENEMIES.update(HOSTS)

if __name__ == '__main__':
    import os
    from PIL import Image
    out = sys.argv[1] if len(sys.argv) > 1 else '/mnt/user-data/outputs/subir/enemigos_nuevos'
    os.makedirs(out + '/fuentes', exist_ok=True)
    for name in (sys.argv[2:] or HOSTS):
        data, sheets = EW.convert(name)
        open(f'{out}/{name.replace("WU_", "WW_")}.Nin_NX_NVN.zs', 'wb').write(data)
        rows = [r for g, r in sheets]
        if rows:
            w = max(sum(im.width for im in r[:12]) for r in rows); h = sum(max(im.height for im in r[:12]) for r in rows)
            sheet = Image.new('RGBA', (w, h), (80, 110, 160, 255)); y = 0
            for r in rows:
                x = 0
                for im in r[:12]:
                    sheet.alpha_composite(im.convert('RGBA'), (x, y)); x += im.width
                y += max(im.height for im in r[:12])
            sheet.save(f'/home/claude/notas/enemigo_{name[3:]}.png')
        print(name, len(data), [g for g, r in sheets])
