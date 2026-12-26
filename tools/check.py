"""Plays the start of the game and its own demo without a window, and compares
every picture with a digest from a version that matched DOSBox.

check.py HEADLESS GAME [--accept]     GAME is the freeware SkyRoads, a ZIP or folder"""
import hashlib, pathlib, subprocess, sys, tempfile

digest = pathlib.Path(__file__).with_name('demo.sha256')
with tempfile.TemporaryDirectory() as d:
    film, save = pathlib.Path(d, 'film'), pathlib.Path(d, 'save')
    film.mkdir(); save.mkdir()
    subprocess.run([sys.argv[1], sys.argv[2], str(save)], input=f'0.5 film {film}\n70 quit\n', text=True, check=True)
    total, last, count = hashlib.sha256(), None, 0
    for f in sorted(film.iterdir()):
        px = f.read_bytes()
        if px != last: total.update(px); count += 1
        last = px
found = f'{total.hexdigest()} {count} pictures\n'
if '--accept' in sys.argv: digest.write_text(found)
same = digest.read_text() == found
print(('same: ' if same else 'DIFFERENT: ') + found, end='')
sys.exit(not same)
