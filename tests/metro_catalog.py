"""Offline catalog CLI and lossless image conversion. No window or GPU needed."""
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import zlib

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools import metro_catalog as catalog

planner = Path(sys.argv[1]).resolve()


def run(target, *args, valid=True):
    result = subprocess.run([sys.executable, '-B', catalog.__file__, '--output', target, *args],
                            capture_output=True, text=True, timeout=300)
    if valid:
        assert result.returncode == 0, (args, result.stdout, result.stderr)
    else:
        assert result.returncode > 0 and result.stderr and 'Traceback' not in result.stderr, result
    return result.stdout


def records(index):
    html = index.read_text(encoding='utf-8')
    assert 'http://' not in html and 'https://' not in html and 'fetch(' not in html
    assert str(index.parent) not in html and str(planner) not in html
    data = html.split('<script id="catalog" type="application/json">', 1)[1].split('</script>', 1)[0]
    return {s['study']: s for s in json.loads(data)}


def check_gallery_motion(index):
    # Keep the real offline DOM, including the fallback when the partner
    # only has a map. Drive transition callbacks without a compositor clock.
    probe = index.with_name('probe.html')
    script = r"""<script>
    (async()=>{
      let pending, skipped=0, animated=0, reduce=false;
      Object.defineProperty(reduced,'matches',{get:()=>reduce});
      const check=(condition,why)=>{if(!condition)throw Error(why)};
      document.startViewTransition=update=>{
        animated++;
        pending=update();
        return {skipTransition(){skipped++}};
      };
      const move=async hash=>{
        // Virtual time can expire before Chrome dispatches a queued fragment
        // navigation. Dispatch just that event here, keeping the real router,
        // image decode and transition callback in the assertion path.
        const oldURL=location.href;
        history.replaceState(null,'','#'+hash);
        dispatchEvent(new HashChangeEvent('hashchange',{oldURL,newURL:location.href}));
        await pending;
      };
      await move('xiangzhou/top/guangzhou');
      check(primary.study==='xiangzhou'&&partner.study==='guangzhou','partner');
      check(document.images.length===1&&document.images[0].naturalWidth===257,'decode');
      check(document.querySelector('.secondary .scene.plan'),'missing partner photo');
      await move('guangzhou/map');
      check(!partner&&view==='map'&&document.querySelector('.primary .plan svg'),'map');
      check(skipped===1&&animated===2,'redirect');
      reduce=true;
      await move('xiangzhou/top');
      check(animated===2&&primary.study==='xiangzhou'&&!partner,'reduced motion');
      document.body.dataset.motion='passed';
    })().catch(e=>document.body.dataset.error=e.message);
    </script>"""
    probe.write_text(index.read_text(encoding='utf-8').replace('</html>', script + '</html>'),
                     encoding='utf-8')
    with TemporaryDirectory() as tmp:
        result = subprocess.run([os.environ['OMG_METRO_BROWSER'], '--headless', '--disable-gpu',
                                 '--no-first-run', '--disable-background-networking',
                                 '--user-data-dir=' + tmp, '--virtual-time-budget=3000',
                                 '--dump-dom', probe.as_uri()], capture_output=True, timeout=90)
    # Chrome may quote a single non-UTF-8 byte in a platform diagnostic.
    assert result.returncode == 0, result.stderr.decode('utf-8', errors='backslashreplace')
    dom = result.stdout.decode('utf-8')
    assert '<body data-motion="passed">' in dom, dom.partition('<body')[2][:150]
    probe.unlink()


def rgb_fixture(folder):
    # Exercise the exact P6 readback layout, including whitespace-valued pixels.
    w, h = 257, 127
    pixels = bytes(range(10, 13)) + bytes(range(256)) * (w * h * 3 // 256 + 1)
    pixels = pixels[:w * h * 3]
    ppm, png = folder / 'test.ppm', folder / 'test.png'
    ppm.write_bytes(f'P6\n{w} {h}\n255\n'.encode() + pixels)
    catalog.convert(ppm, png)
    with png.open('rb') as src:
        assert src.read(8) == catalog.PNG
        compressed = bytearray()
        while True:
            length, tag = struct.unpack('>I4s', src.read(8))
            data = src.read(length)
            assert struct.unpack('>I', src.read(4))[0] == zlib.crc32(tag + data)
            if tag == b'IHDR':
                assert struct.unpack('>IIBBBBB', data) == (w, h, 8, 2, 0, 0, 0)
            elif tag == b'IDAT':
                compressed.extend(data)
            else:
                assert tag == b'IEND' and not data and not src.read(1)
                break
    assert zlib.decompress(compressed) == b''.join(
        b'\0' + pixels[pos:pos + w * 3] for pos in range(0, len(pixels), w * 3))
    ppm.write_bytes(ppm.read_bytes()[:-1])
    try:
        catalog.convert(ppm, folder / 'bad.png')
        raise AssertionError('accepted a partial readback')
    except ValueError:
        pass
    return png


with TemporaryDirectory() as tmp:
    base = Path(tmp)
    output = base / '离线 图集'
    generate = ('--planner', planner, '--studies')
    for args in ((*generate, 'global'), (*generate, '../escape'), (*generate, 'river', 'river'),
                 (*generate, 'river', '--size', '640x360'), (*generate, 'river', '--validation'),
                 (*generate, 'river', '--runtime', planner, '--size', '0x360'),
                 ('--reindex',), ('--reindex', '--planner', planner)):
        run(output, *args, valid=False)
        assert not output.exists() and not (base / 'escape').exists()
    output.mkdir()
    # Feeding a planner the runtime options forces failure after the first export.
    run(output, *generate, 'xiangzhou', '--runtime', planner, valid=False)
    assert not list(output.iterdir()) and list(base.iterdir()) == [output]

    log = run(output, *generate, 'guangzhou', 'xiangzhou')
    index = output / 'index.html'
    original = index.read_bytes()
    data = records(index)
    assert list(data) == ['guangzhou', 'xiangzhou']
    for key, study in data.items():
        summary = json.loads((output / key / 'summary.json').read_text(encoding='utf-8'))
        for field in ('metro_id', 'revision', 'seed', 'totals', 'area_km2', 'budget_source',
                      'budget_km2', 'continuity', 'reference_population', 'reference_urban_percent'):
            assert study[field] == summary[field]
        assert isinstance(study['metro_id'], str) and isinstance(study['revision'], str)
        assert f"metro_id={study['metro_id']} revision={study['revision']}" in log
        assert not study['images'] and not study['videos']
        outline = study['outline']
        assert len(outline['districts']) == summary['counts']['districts']
        assert len(outline['centers']) == 1 + summary['counts']['secondary_centers']
        assert all(re.fullmatch('[M0-9Z, -]+Z', path) for _, path in outline['districts'])
    assert data['guangzhou']['budget_source']['built'] == 'reference'
    assert data['xiangzhou']['budget_source']['built'] == 'model'
    assert data['xiangzhou']['rural_reference']['basis'] == 'protection_and_orchards'
    assert data['guangzhou']['rural_reference']['basis'] == 'survey'
    assert abs(data['guangzhou']['area_km2']['woodland'] - 2594.655469) < .14
    run(output, *generate, 'xiangzhou', valid=False)
    assert index.read_bytes() == original

    site = output / 'xiangzhou'
    raw = {p: p.read_bytes() for p in site.iterdir()}
    run(output, '--reindex')
    assert index.read_bytes() == original
    for name, replacement in [('summary.json', b'{}'), ('index.html', b'broken'),
                              ('districts.csv', b'district_id\n'),
                              ('boundaries.csv', b'layer,id\n'), ('street.png', b'not PNG')]:
        file = site / name
        file.write_bytes(replacement)
        run(output, '--reindex', valid=False)
        assert index.read_bytes() == original
        if file in raw:
            file.write_bytes(raw[file])
        else:
            file.unlink()

    # Side-loaded test data must never be certified as an engine capture.
    png = site / 'top.png'
    rgb_fixture(base).rename(png)
    movies = [site / name for name in ('descent.mp4', 'crossing.mp4', 'fringe.mp4', 'districts.mp4')]
    for movie in movies:
        movie.write_bytes(b'link fixture')
    run(output, '--reindex')
    media = records(index)['xiangzhou']
    assert media['images'] == {'top': {'width': 257, 'height': 127, 'verified': False}}
    assert set(media['videos']) == {p.name for p in movies}
    if os.environ.get('OMG_METRO_BROWSER'):
        check_gallery_motion(index)
    previous = index.read_bytes()
    stale = site / 'top.log'
    # A change in parcel addressing invalidates the image even if its place,
    # budget and building count are unchanged.
    for other in (data['guangzhou'], dict(media, revision=str(int(media['revision']) ^ 1))):
        stale.write_text(f"Metropolitan id={other['metro_id']} revision={other['revision']} "
                         f"place={other['place_id']} buildings={other['totals']['buildings']} edited=0\n"
                         "Metro camera=0\nRendered=8\n", encoding='utf-8')
        run(output, '--reindex', valid=False)
        assert index.read_bytes() == previous
    for file in (*movies, png, stale):
        file.unlink()
    run(output, '--reindex')
    assert index.read_bytes() == original and {p: p.read_bytes() for p in site.iterdir()} == raw
    index.write_bytes(b'unrelated document')
    run(output, '--reindex', valid=False)
    assert index.read_bytes() == b'unrelated document'
    print('Guangzhou and Xiangzhou verified. Offline reindex, rollback and RGB8 roundtrip passed.')
