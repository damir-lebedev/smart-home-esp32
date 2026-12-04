"""Turn the case STLs from make_case.py into case/relay-r1-case.3mf: an OrcaSlicer
project with print settings baked in: Bambu Lab A1, 0.4 nozzle, PETG.

    python tools/make_orca_3mf.py [path\\to\\OrcaSlicer]

Needs a local OrcaSlicer (default C:\\Damir\\Apps\\OrcaSlicer): system presets come from
its resources/profiles, the project file is written by its CLI. The PETG preset is the
owner's «NIT PETG Сух» when it exists in %APPDATA%\\OrcaSlicer, else Generic PETG @BBL A1.
"""
import glob
import json
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
CASE_DIR = os.path.join(HERE, '..', 'case')
CASE = os.path.join(CASE_DIR, 'relay-r1-case.3mf')
PARTS = ('relay-r1-base.stl', 'relay-r1-lid.stl')
ORCA = sys.argv[1] if len(sys.argv) > 1 else r'C:\Damir\Apps\OrcaSlicer'
PROFILES = os.path.join(ORCA, 'resources', 'profiles')
USER = os.path.expandvars(r'%APPDATA%\OrcaSlicer\user\default')

PRINTER = 'Bambu Lab A1 0.4 nozzle'
PROCESS = '0.20mm Standard @BBL A1'
BED = 'Textured PEI Plate'
USER_PETG = 'NIT PETG Сух'
GENERIC_PETG = 'Generic PETG @BBL A1'

# What differs from «0.20mm Standard @BBL A1» (see README, step 11)
PROCESS_CHANGES = {
    'wall_loops': '4',
    'top_shell_layers': '5',
    'bottom_shell_layers': '4',
    'sparse_infill_density': '25%',
    'sparse_infill_pattern': 'gyroid',
    'enable_support': '0',
    'brim_type': 'no_brim',
    'fuzzy_skin': 'external',            # «Контур»: only outer walls
    'fuzzy_skin_thickness': '0.3',
    'fuzzy_skin_point_distance': '0.8',
    'fuzzy_skin_first_layer': '0',
}

_index = {}


def index():
    if not _index:
        for f in glob.glob(os.path.join(PROFILES, '**', '*.json'), recursive=True):
            try:
                d = json.load(open(f, encoding='utf-8'))
            except (ValueError, UnicodeDecodeError):
                continue
            if isinstance(d, dict) and 'name' in d and 'type' in d:
                vendor = os.path.relpath(f, PROFILES).split(os.sep)[0]
                _index.setdefault((d['type'], d['name']), {})[vendor] = f
    return _index


def flat(typ, name, vendor='BBL'):
    """System preset with its whole «inherits» chain resolved (same vendor first)."""
    found = index()[(typ, name)]
    f = found.get(vendor) or found.get('OrcaFilamentLibrary') or next(iter(found.values()))
    d = json.load(open(f, encoding='utf-8'))
    vendor = os.path.relpath(f, PROFILES).split(os.sep)[0]
    out = flat(typ, d['inherits'], vendor) if d.get('inherits') else {}
    out.update({k: v for k, v in d.items() if k != 'inherits'})
    return out


def filament():
    path = os.path.join(USER, 'filament', USER_PETG + '.json')
    if os.path.exists(path):
        user = json.load(open(path, encoding='utf-8'))
        f = flat('filament', user['inherits'], 'OrcaFilamentLibrary')
        diff = [k for k in user if k not in ('inherits', 'version', 'from', 'name')]
        f.update({k: v for k, v in user.items() if k not in ('inherits', 'version')})
        return f, user['inherits'], diff
    return flat('filament', GENERIC_PETG), '', []


def clean(d):
    for k in ('setting_id', 'instantiation', 'description'):
        d.pop(k, None)
    d['from'] = 'User'
    return d


def main():
    sys.stdout.reconfigure(encoding='utf-8')

    machine = clean(flat('machine', PRINTER))
    process = clean(flat('process', PROCESS))
    process.update(PROCESS_CHANGES)
    process['compatible_printers'] = [PRINTER]
    process['curr_bed_type'] = BED
    fil, fil_inherits, fil_diff = filament()
    fil = clean(fil)

    tmp = tempfile.mkdtemp()
    try:
        for name, d in (('machine', machine), ('process', process), ('filament', fil)):
            json.dump(d, open(os.path.join(tmp, name + '.json'), 'w', encoding='utf-8'),
                      ensure_ascii=False, indent=1)
        out = os.path.join(tmp, 'out.3mf')
        for part in PARTS:
            shutil.copy(os.path.join(CASE_DIR, part), tmp)
        subprocess.run([os.path.join(ORCA, 'orca-slicer.exe'),
                        '--load-settings', 'machine.json;process.json',
                        '--load-filaments', 'filament.json',
                        '--arrange', '1', '--orient', '0',
                        '--export-3mf', 'out.3mf', *PARTS],
                       cwd=tmp, check=True, timeout=600)

        # Point the presets back at the system ones, so Orca opens the project as
        # «0.20mm Standard @BBL A1 (modified)» instead of inventing new presets.
        zin = zipfile.ZipFile(out)
        cfg = json.loads(zin.read('Metadata/project_settings.config'))
        cfg['print_settings_id'] = PROCESS
        cfg['printer_settings_id'] = PRINTER
        cfg['curr_bed_type'] = BED
        cfg['inherits_group'] = ['', fil_inherits, '']
        cfg['different_settings_to_system'] = [
            ';'.join(sorted(PROCESS_CHANGES)), ';'.join(sorted(fil_diff)), '']
        final = os.path.abspath(CASE)
        with zipfile.ZipFile(final + '.tmp', 'w', zipfile.ZIP_DEFLATED) as zout:
            for item in zin.infolist():
                data = zin.read(item.filename)
                if item.filename == 'Metadata/project_settings.config':
                    data = json.dumps(cfg, ensure_ascii=False, indent=4).encode('utf-8')
                zout.writestr(item, data)
        zin.close()
        os.replace(final + '.tmp', final)
        print(f'{final}: {PRINTER} · {PROCESS} (modified) · {fil["name"]} · {BED}')
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == '__main__':
    main()
