# Schnuert ToyStoryCore-Paket.zip: unser Code und Material, das angepasste psxrecomp und der Uebersetzer.
# Keine Disc, kein daraus erzeugter Code, keine Spieltexturen.
#   python paket.py <psxrecomp-Ordner> <psxrecomp-game.exe> <Ziel.zip>
import os, sys, zipfile, re
repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
framework, tool, out = sys.argv[1:4]
version = re.search(r'Version = "([0-9.]+)"', open(os.path.join(repo, 'launcher', 'Update.cs'), encoding='utf-8-sig').read()).group(1)
SKIP = {'.git', '.github', 'docs', 'tests', 'accuracy', 'overlay_toolchain', 'packaging', '__pycache__', '.cache', 'doc', 'examples'}
def add(z, root, prefix, skip=()):
    for path, dirs, files in os.walk(root):
        dirs[:] = sorted(d for d in dirs if d not in skip and not (path == os.path.join(root, 'recompiler') and d.startswith('build')))
        for f in sorted(files):
            full = os.path.join(path, f)
            z.write(full, prefix + '/' + os.path.relpath(full, root).replace('\\', '/'))
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    z.writestr('version.txt', version)
    add(z, framework, 'psxrecomp', SKIP)
    add(z, os.path.join(repo, 'game'), 'game', ('menu', 'skin'))
    add(z, os.path.join(repo, 'game', 'menu'), 'daten/menu')
    add(z, os.path.join(repo, 'game', 'skin'), 'daten/skin')
    z.write(tool, 'tools/psxrecomp-game.exe')
print(out, version, os.path.getsize(out) >> 20, 'MB')
