"""Builds the viewer's weapon paint configs from the game's table.

    python -I tools/gen_skin_configs.py [--overwrite] <extracted game files> <viewer folder>

<viewer folder> is the folder of CSOMV.exe (bin/ in the repository); the files go to its data/csomv/.

<extracted game files> must hold the game paths of these files (extract them with csopak / nar.py first):

    lstrike/common/resource/WeaponPaint/WeaponPaint_Texture.csv   tbl_00000.pak
    lstrike/locale_kr/resource/Item.csv                           kr2_00000.pak
    lstrike/locale_kr/resource/cso_koreana.txt                    kr2_00000.pak

Writes <viewer folder>/data/csomv/weaponpaints/<model file stem>.weaponpaint.json (one per model in the csv). See
"Weapon paints" in README.md. Character hands need no config: the viewer reads gfx/tattoo/tattoo.cso and the hand
texture table (data/csomv/engine_handtextures.json) itself.

Files that already exist are kept (they may be hand edited); --overwrite replaces them and removes the
*.weaponpaint.json files of models that are no longer in the csv. While they exist these files come before the
game's own table in the viewer, so a stale file hides newer game data.
"""
import csv
import io
import json
import os
import re
import sys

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

    n_models, n_rows, n_written = gen_weapon_paints(root, os.path.join(out, 'weaponpaints'), items, overwrite)
    print('weapon paint: %d rows -> %d model files, %d written, %d kept (exist; --overwrite replaces them)'
          % (n_rows, n_models, n_written, n_models - n_written))
    return 0


if __name__ == '__main__':
    sys.exit(main())
