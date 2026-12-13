"""Builds the viewer's weapon paint and character hands configs from the game's tables.

    python -I tools/gen_skin_configs.py [--overwrite] <extracted game files> <viewer folder>

<viewer folder> is the folder of CSOMV.exe (bin/ in the repository); the files go to its data/csomv/.

<extracted game files> must hold the game paths of these files (extract them with csopak / nar.py first):

    lstrike/common/resource/WeaponPaint/WeaponPaint_Texture.csv   tbl_00000.pak
    lstrike/common/gfx/tattoo/tattoo.cso                          tbl_00000.pak (or a plain tattoo.csv)
    lstrike/locale_kr/resource/Item.csv                           kr2_00000.pak
    lstrike/locale_kr/resource/cso_koreana.txt                    kr2_00000.pak
    pak_list.txt, nar_list.txt (optional): listings of every pak/nar, used to note which tattoo files exist

Writes <viewer folder>/data/csomv/weaponpaints/<model file stem>.weaponpaint.json (one per model in the csv) and
<viewer folder>/data/csomv/character_hands.json. See "Weapon paints" and "Character hands" in README.md.

Files that already exist are kept (they may be hand edited); --overwrite replaces them and removes the
*.weaponpaint.json files of models that are no longer in the csv. While they exist these files come before the
game's own tables in the viewer, so a stale file hides newer game data.
"""
import csv
import io
import json
import os
import re
import struct
import sys

# gfx/tattoo/tattoo.cso and the other ".cso" tables: TEA, 32 rounds, 8-byte blocks, decrypted in place before the csv
# parser runs (hw.dll sub_180DB0420 -> sub_180DB0FB0). Trailing zero bytes are padding.
TEA_KEY = [(-1283120899) & 0xFFFFFFFF, 1597040479, (-487888928) & 0xFFFFFFFF, (-60316383) & 0xFFFFFFFF]
TEA_DELTA = 0x9E3779B9


def decrypt_cso(data):
    m = 0xFFFFFFFF
    k = TEA_KEY
    out = bytearray(data)
    for i in range(len(out) // 8):
        y, z = struct.unpack_from('<II', out, i * 8)
        s = (TEA_DELTA * 32) & m
        for _ in range(32):
            z = (z - (((s + y) & m) ^ ((y << 4) + k[2] & m) ^ (((y >> 5) + k[3]) & m))) & m
            y = (y - (((s + z) & m) ^ (((z << 4) + k[0]) & m) ^ (((z >> 5) + k[1]) & m))) & m
            s = (s - TEA_DELTA) & m
        struct.pack_into('<II', out, i * 8, y, z)
    return bytes(out).rstrip(b'\0')


PLAIN_TWINS = {'.cso': '.csv', '.jsoo': '.json'}


def read_table(path):
    """An encrypted table (.cso/.jsoo), decrypted; its plain twin (.csv/.json) as is if the encrypted one is missing."""
    stem, ext = os.path.splitext(path)
    plain = PLAIN_TWINS.get(ext.lower())
    if plain and not os.path.isfile(path) and os.path.isfile(stem + plain):
        return open(stem + plain, 'rb').read()
    data = open(path, 'rb').read()
    return decrypt_cso(data) if plain else data


def read_csv(data, encoding='cp949'):
    return list(csv.reader(io.StringIO(data.decode(encoding))))


def load_localization(path):
    if not os.path.isfile(path):
        return {}
    data = open(path, 'rb').read()
    text = data.decode('utf-16') if data[:2] in (b'\xff\xfe', b'\xfe\xff') else data.decode('cp949', 'replace')
    return {k.lower(): v for k, v in re.findall(r'"([^"\r\n]+)"\s+"([^"\r\n]*)"', text)}


class Items:
    def __init__(self, path, localization):
        self.by_id = {}
        self.classes = {}
        self.loc = localization
        if not os.path.isfile(path):
            return
        for r in read_csv(open(path, 'rb').read()):
            if len(r) < 6 or not r[0].lstrip('-').isdigit():
                continue
            self.by_id[int(r[0])] = r
            if r[3] == 'Class':
                self.classes.setdefault(r[2].lower(), r)

    def title(self, row):
        return self.loc.get(('CSO_Item_Name_' + row[1]).lower(), '') if row else ''


def write_json(path, value):
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        json.dump(value, f, ensure_ascii=False, indent=2)
        f.write('\n')


def write_new_json(path, value, overwrite):
    """write_json unless the file exists and overwrite is off. Returns whether it was written."""
    if not overwrite and os.path.exists(path):
        return False
    write_json(path, value)
    return True


def gen_weapon_paints(root, out_dir, items, overwrite):
    csv_path = os.path.join(root, 'lstrike/common/resource/WeaponPaint/WeaponPaint_Texture.csv')
    rows = read_csv(open(csv_path, 'rb').read())[1:]

    # Model file name -> paint id -> [(texture index, file)]. The game keys its table by
    # (model file name, texture index, paint item id) (hw.dll sub_1806FD0F0); the first row of a key is kept.
    models = {}
    seen = set()
    for r in rows:
        if len(r) < 4 or not r[1].strip().isdigit() or not r[2].strip().isdigit():
            continue
        model, index, paint, file = r[0].strip(), int(r[1]), int(r[2]), r[3].strip()
        key = (model.lower(), index, paint)
        if key in seen:
            continue
        seen.add(key)
        models.setdefault(model.lower(), (model, {}))[1].setdefault(paint, []).append((index, file))

    os.makedirs(out_dir, exist_ok=True)
    if overwrite:
        for name in os.listdir(out_dir):
            if name.endswith('.weaponpaint.json'):
                os.remove(os.path.join(out_dir, name))

    written = 0
    for lower, (model, paints) in sorted(models.items()):
        doc = {
            'model': model,
            'source': 'tbl_00000.pak lstrike/common/resource/WeaponPaint/WeaponPaint_Texture.csv; '
                      'names: kr2_00000.pak lstrike/locale_kr/resource/Item.csv, cso_koreana.txt',
            'paints': [],
        }
        for paint in sorted(paints):
            row = items.by_id.get(paint)
            entry = {'id': paint, 'name': row[1] if row else ''}
            title = items.title(row)
            if title:
                entry['title'] = title
            entry['textures'] = [{'index': i, 'file': f} for i, f in paints[paint]]
            doc['paints'].append(entry)
        stem = os.path.splitext(lower)[0]
        written += write_new_json(os.path.join(out_dir, stem + '.weaponpaint.json'), doc, overwrite)
    return len(models), len(rows), written


# The hand texture table in hw.dll (off_18175B0F0, 5 records of 40 bytes): file suffix in gfx/tattoo, the model
# texture it replaces, the texture height that selects a new coordinate size, that size, and an offset.
HAND_TEXTURES = [
    ('MaleLong', 'MaleLong.tga', 'cso_highq_hand__long_512.bmp', 502, 512, 512, 3, 4),
    ('MaleShort', 'MaleShort.tga', 'cso_highq_hand_512.bmp', 505, 512, 512, 2, 1),
    ('FemaleLong', 'FemaleLong.tga', 'cso_girl_hand_long.bmp', 505, 512, 512, 4, 3),
    ('FemaleShort', 'FemaleShort.tga', 'cso_girl_hand.bmp', 506, 512, 512, 2, 1),
    ('MaleOrg', 'MaleOrg.tga', 'hand.bmp', 252, 256, 256, 0, 2),
]


def gen_character_hands(root, out_file, items, listings, overwrite):
    rows = read_csv(read_table(os.path.join(root, 'lstrike/common/gfx/tattoo/tattoo.cso')))

    tattoo_files = {}
    for line in listings:
        m = re.search(r'gfx/tattoo/([^\s/]+)_(male|female)(long|short|org)\.(tga|dds)', line, re.I)
        if m:
            kind = {'malelong': 'MaleLong', 'maleshort': 'MaleShort', 'femalelong': 'FemaleLong',
                    'femaleshort': 'FemaleShort', 'maleorg': 'MaleOrg'}.get((m.group(2) + m.group(3)).lower())
            if kind:
                tattoo_files.setdefault(m.group(1).lower(), set()).add(kind)

    order = [h[0] for h in HAND_TEXTURES]
    entries = []
    for r in rows:
        if len(r) < 3 or not r[0].strip().lstrip('-').isdigit():
            continue
        game_id, resource, tattoo_able = int(r[0]), r[1].strip(), r[2].strip() == '1'
        entry = {'id': game_id, 'resource': resource, 'tattooAble': tattoo_able}
        if game_id > 0:
            row = items.by_id.get(game_id)
        else:
            low = resource.lower()
            row = items.classes.get(low) or items.classes.get(re.sub(r'(ct|tr)$', '', low))
        if row:
            entry['name'] = row[1]
            if game_id < 0 and row[5].strip().isdigit():
                entry['classId'] = int(row[5])
            title = items.title(row)
            if title:
                entry['title'] = title
        files = tattoo_files.get(resource.lower())
        if files is not None:
            entry['files'] = [k for k in order if k in files]
        entries.append(entry)

    doc = {
        'source': 'hw.dll hand table off_18175B0F0; tbl_00000.pak lstrike/common/gfx/tattoo/tattoo.cso '
                  '(TEA, see tools/gen_skin_configs.py); names: kr2_00000.pak Item.csv, cso_koreana.txt',
        'handTextures': [
            {'type': t, 'file': f, 'texture': tex, 'matchHeight': mh, 'width': w, 'height': h, 'offset': [ox, oy]}
            for t, f, tex, mh, w, h, ox, oy in HAND_TEXTURES
        ],
        'characters': [e for e in entries if e['id'] < 0],
        'tattoos': [e for e in entries if e['id'] > 0],
    }
    os.makedirs(os.path.dirname(out_file), exist_ok=True)
    written = write_new_json(out_file, doc, overwrite)
    return len(doc['characters']), len(doc['tattoos']), written


def main():
    args = sys.argv[1:]
    overwrite = '--overwrite' in args
    args = [a for a in args if a != '--overwrite']
    if len(args) != 2:
        print(__doc__)
        return 1
    root, viewer = args
    out = os.path.join(viewer, 'data', 'csomv')
    loc = load_localization(os.path.join(root, 'lstrike/locale_kr/resource/cso_koreana.txt'))
    items = Items(os.path.join(root, 'lstrike/locale_kr/resource/Item.csv'), loc)

    listings = []
    for name in ('pak_list.txt', 'nar_list.txt'):
        path = os.path.join(root, name)
        if os.path.isfile(path):
            listings += open(path, encoding='latin1').read().splitlines()

    n_models, n_rows, n_written = gen_weapon_paints(root, os.path.join(out, 'weaponpaints'), items, overwrite)
    print('weapon paint: %d rows -> %d model files, %d written, %d kept (exist; --overwrite replaces them)'
          % (n_rows, n_models, n_written, n_models - n_written))
    n_chars, n_tattoos, hands_written = gen_character_hands(
        root, os.path.join(out, 'character_hands.json'), items, listings, overwrite)
    print('character hands: %d characters, %d tattoos, %s' % (
        n_chars, n_tattoos, 'written' if hands_written else 'kept (exists; --overwrite replaces it)'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
