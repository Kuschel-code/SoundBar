#!/usr/bin/env python3
# Pro DJ board: 2 decks, scrolling waveforms, mixer with EQ/filter/FX, library, sampler. Interactive + live.
import json, math, random, os
from urllib.parse import quote
from gen_f import page, OUT

ACC = '#7fa7e8'
DECK_COL = ['#74d5cf', '#e5ad68']
MONO = "font-family:'IBM Plex Mono',ui-monospace,monospace"
FONTS = '<link href="https://fonts.googleapis.com/css2?family=IBM+Plex+Mono:wght@400;500&family=IBM+Plex+Sans:wght@400;500;600;650&display=swap" rel="stylesheet">'

def wave_tile(seedv, bpm):
    rnd = random.Random(seedv)
    bars = []; env = 0.4
    for i in range(160):
        beat = (i % 8) / 8.0
        kick = math.exp(-beat * 4.2)
        env = 0.8 * env + 0.2 * rnd.random()
        sec = 0.6 + 0.4 * math.sin(i / 53.0 + seedv)
        h = max(0.08, min(1.0, (0.22 + 0.62 * kick) * sec + env * 0.35))
        hi = h * (0.35 + 0.4 * rnd.random())
        bars.append('<rect x="%d" y="%d" width="4.4" height="%d" fill="@C@"/>' % (i * 6, round(40 - h * 38), round(h * 76)))
        bars.append('<rect x="%d" y="%d" width="4.4" height="%d" fill="#ece8e1" opacity=".55"/>' % (i * 6, round(40 - hi * 30), round(hi * 60)))
    svg = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 960 80" preserveAspectRatio="none">' + ''.join(bars) + '</svg>'
    return svg

TRACKS_RAW = [
    ('Night Drive', 'Mira Calder', 124.0, '8A', 243), ('Cargo Run', 'Tomas Eich', 128.0, '9A', 278),
    ('Glasshouse', 'Aya Roth', 122.0, '5A', 301), ('Low Tide', 'Fenn & Okoro', 126.0, '8A', 256),
    ('Rheinufer', 'Kuschel', 130.0, '10A', 232), ('Static Bloom', 'Nils Varga', 120.0, '6B', 319),
    ('Nachtbus 66', 'Pia Lenz', 132.0, '7A', 224), ('Afterglow', 'Mira Calder', 118.0, '4A', 347),
]

def tracks_js():
    out = []
    for i, (t, a, b, k, ln) in enumerate(TRACKS_RAW):
        svg = wave_tile((i % 4) + 3, b)
        urls = []
        for col in (DECK_COL if i < 4 else []):
            urls.append('url("data:image/svg+xml,' + svg.replace('@C@', col).replace('<', '%3C').replace('>', '%3E').replace('#', '%23').replace('"', "'") + '")')
        out.append({'t': t, 'a': a, 'bpm': b, 'key': k, 'len': ln, 'wave': urls, 'w': i % 4, 'stars': 3 + (i * 7) % 3})
    return json.dumps(out, ensure_ascii=False)

def knob(i, key, label, col, size=38):
    s = '''<div style="position:relative;display:flex;flex-direction:column;align-items:center;gap:2px;width:56px">
  <div style="position:relative;width:@S@px;height:@S@px;border-radius:50%;background:radial-gradient(circle at 35% 30%,#2e2b27,#1a1917);border:2px solid #3e3b35;box-sizing:border-box;transform:rotate({{d@I@.r_@K@}})"><div style="position:absolute;left:calc(50% - 1px);top:2px;width:2px;height:@H@px;border-radius:1px;background:@C@"></div></div>
  <button aria-label="@L@ deck @N@" onMouseDown="{{d@I@.k_@K@}}" style="position:absolute;top:0;left:calc(50% - @HS@px);width:@S@px;height:@S@px;padding:0;border:none;background:none;opacity:0;cursor:ns-resize"></button>
  <span style="font-size:10px;color:#8e887e;line-height:1">@L@</span></div>'''
    return (s.replace('@HS@', str(size // 2)).replace('@S@', str(size)).replace('@H@', str(size // 3)).replace('@I@', str(i)).replace('@K@', key)
             .replace('@L@', label).replace('@C@', col).replace('@N@', 'AB'[i]))

def btn(text, bg, fg, onclick, extra='', w=None, h=30, bd='#3e3b35', fs=12):
    ww = ('width:%spx;' % w) if w else 'padding:0 10px;'
    return ('<button onClick="{{%s}}" style="%sheight:%dpx;border-radius:3px;border:1px solid %s;background:{{%s}};color:{{%s}};font-size:%dpx;font-weight:500;%s">%s</button>'
            % (onclick, ww, h, bd, bg, fg, fs, extra, text))

def deck_lane(i):
    c = DECK_COL[i]
    y = 51 + i * 100
    s = '''<div style="position:absolute;left:16px;top:@Y@px;width:1568px;height:96px;box-sizing:border-box;border:1px solid #2a2824;border-radius:4px;background:#0b0a09;overflow:hidden">
    <div style="position:absolute;inset:0;background-repeat:repeat-x,repeat-x;background-image:linear-gradient(90deg,rgba(236,232,225,.22) 1px,transparent 1px),{{d@I@.waveBg}};background-size:{{d@I@.gridSize}},960px 100%;background-position:{{d@I@.wavePos}}"></div>
    <div style="position:absolute;top:0;bottom:0;left:{{d@I@.loopLeft}};width:{{d@I@.loopW}};background:rgba(224,176,80,.2);border-left:2px solid #e0b050;border-right:2px solid #e0b050;display:{{d@I@.loopVis}}"></div>
    @FLAGS@
    <div style="position:absolute;top:0;bottom:0;left:50%;width:2px;margin-left:-1px;background:#f3f5f4;box-shadow:0 0 8px rgba(255,255,255,.5)"></div>
    <div style="position:absolute;left:0;top:0;bottom:0;width:230px;background:linear-gradient(90deg,#0b0a09 55%,transparent);pointer-events:none"></div>
    <div style="position:absolute;left:10px;top:8px;display:flex;align-items:center;gap:8px"><span style="min-width:26px;padding:4px 7px;box-sizing:border-box;text-align:center;border-radius:3px;background:@C@;color:#14171a;font-weight:700">@L@</span><div><div style="font-size:13px;font-weight:650;line-height:1.2">{{d@I@.title}}</div><div style="font-size:11px;color:#b3ada4">{{d@I@.artist}}</div></div></div>
    <div style="position:absolute;left:10px;bottom:7px;@MONO@;font-size:12px;color:#ece8e1">{{d@I@.timeEl}} <span style="color:#8e887e">−{{d@I@.timeRem}}</span></div>
    <div style="position:absolute;right:12px;top:8px;display:flex;align-items:baseline;gap:6px;background:rgba(11,10,9,.7);padding:2px 6px;border-radius:3px"><span style="@MONO@;font-size:18px">{{d@I@.bpm}}</span><span style="font-size:10px;color:#b3ada4">BPM</span><span style="@MONO@;font-size:12px;color:@C@;margin-left:6px">{{d@I@.key}}</span></div>
  </div>'''
    flags = ''.join(
        '<div style="position:absolute;top:0;bottom:0;width:2px;left:{{d@I@.hx%d}};background:%s;display:{{d@I@.hv%d}}"><span style="position:absolute;top:0;left:2px;padding:0 4px;font-size:9px;font-weight:700;color:#14110d;background:%s">%d</span></div>' % (k, HC[k], k, HC[k], k + 1)
        for k in range(8))
    return s.replace('@FLAGS@', flags).replace('@Y@', str(y)).replace('@I@', str(i)).replace('@C@', c).replace('@L@', 'AB'[i]).replace('@MONO@', MONO)

HC = ['#e5674f', '#e0b050', '#5cc08a', '#4fb8c4', '#7fa7e8', '#9a86d8', '#c77fa8', '#ece8e1']

def deck_panel(i):
    c = DECK_COL[i]
    x = 16 if i == 0 else 1064
    pads = ''
    for k in range(8):
        pads += ('<button onClick="{{d@I@.hot%d}}" style="height:42px;border-radius:3px;border:1px solid #3e3b35;background:{{d@I@.hotBg%d}};color:{{d@I@.hotFg%d}};font-size:11px;font-weight:600;line-height:1.1;padding:0">%d<br><span style="font-weight:400;@MONO@;font-size:10px">{{d@I@.hotT%d}}</span></button>' % (k, k, k, k + 1, k))
    s = '''<section style="position:absolute;left:@X@px;top:255px;width:520px;height:440px;box-sizing:border-box;padding:12px;border:1px solid #2a2824;border-radius:6px;background:#161513;display:flex;flex-direction:column;gap:10px">
  <div style="display:flex;align-items:center;gap:10px"><span style="min-width:26px;padding:4px 7px;box-sizing:border-box;text-align:center;border-radius:3px;background:@C@;color:#14171a;font-weight:700">@L@</span>
    <div style="flex:1;min-width:0"><div style="font-size:13px;font-weight:650;white-space:nowrap;overflow:hidden;text-overflow:ellipsis">{{d@I@.title}}</div><div style="font-size:11px;color:#b3ada4">{{d@I@.artist}}</div></div>
    <span style="@MONO@;font-size:22px;line-height:1">{{d@I@.bpm}}</span><span style="font-size:10px;color:#b3ada4">BPM</span>
    <span style="@MONO@;font-size:12px;padding:3px 6px;border-radius:3px;border:1px solid #3e3b35;color:@C@">{{d@I@.key}}</span></div>
  <div style="position:relative;height:30px;border:1px solid #2a2824;border-radius:4px;background:#0b0a09;background-repeat:no-repeat;background-size:100% 100%;background-image:{{d@I@.ovBg}};overflow:hidden">
    <div style="position:absolute;left:0;top:0;bottom:0;width:{{d@I@.ovPos}};background:rgba(236,232,225,.14)"></div>
    <div style="position:absolute;top:0;bottom:0;width:2px;left:{{d@I@.ovPos}};background:#f3f5f4"></div></div>
  <div style="display:grid;grid-template-columns:226px minmax(0,1fr) 46px;gap:12px;flex:1;min-height:0">
    <div style="display:flex;flex-direction:column;align-items:center;gap:10px">
      <div style="position:relative;width:186px;height:186px;border-radius:50%;box-sizing:border-box;border:2px solid #3e3b35;background:#1b1e22;box-shadow:0 0 0 4px #0e1013;display:grid;place-items:center">
        <div style="position:absolute;inset:6%;border-radius:50%;background:repeating-radial-gradient(circle,#141519 0 3px,#24262a 4px 5px,#191b1e 6px 9px);transform:{{d@I@.jogRot}}">
          <div style="position:absolute;inset:30%;border-radius:50%;background:@C@;opacity:.82"></div>
          <div style="position:absolute;left:calc(50% - 2px);top:7%;width:4px;height:14%;background:#f3f5f4"></div></div>
        <div style="position:relative;width:14px;height:14px;border-radius:50%;background:#171b20;border:1px solid #d5dad9"></div></div>
      <div style="display:flex;gap:8px;width:100%">
        <button onClick="{{d@I@.cue}}" style="flex:1;height:38px;border-radius:3px;border:1px solid {{d@I@.cueBd}};background:transparent;color:#ece8e1;font-size:13px;font-weight:600">CUE</button>
        <button aria-pressed="{{d@I@.playing}}" onClick="{{d@I@.play}}" style="flex:1.3;height:38px;border-radius:3px;border:1px solid {{d@I@.playBg}};background:{{d@I@.playBg}};color:{{d@I@.playFg}};font-size:13px;font-weight:600">{{d@I@.playLabel}}</button>
        <button onClick="{{d@I@.sync}}" style="flex:1;height:38px;border-radius:3px;border:1px solid #3e3b35;background:{{d@I@.syncBg}};color:{{d@I@.syncFg}};font-size:13px;font-weight:600">SYNC</button></div>
    </div>
    <div style="display:flex;flex-direction:column;gap:10px;min-width:0">
      <div style="font-size:11px;color:#8e887e">Hot cues</div>
      <div style="display:grid;grid-template-columns:repeat(4,1fr);gap:6px">@PADS@</div>
      <div style="display:flex;align-items:center;gap:6px"><span style="font-size:11px;color:#8e887e;width:34px">Loop</span>
        @LOOP@ <span style="@MONO@;font-size:12px;color:#ece8e1;min-width:34px;text-align:center">{{d@I@.loopText}}</span> @HALF@ @DBL@</div>
      <div style="display:flex;gap:6px;flex-wrap:wrap">@KEYLOCK@ @SLIP@ @DEL@</div>
      <div style="@MONO@;font-size:11px;color:#8e887e;display:flex;gap:10px"><span>{{d@I@.timeEl}}</span><span>−{{d@I@.timeRem}}</span><span style="margin-left:auto">{{d@I@.pitchText}}</span></div>
    </div>
    <div style="display:flex;flex-direction:column;align-items:center;gap:4px"><span style="font-size:10px;color:#8e887e">Pitch</span>
      <div style="position:relative;width:34px;flex:1;min-height:0"><div style="position:absolute;left:16px;top:0;bottom:0;width:3px;border-radius:2px;background:#3e3b35"></div><div style="position:absolute;left:8px;width:18px;height:2px;top:50%;background:#8e887e"></div>
        <div style="position:absolute;left:3px;width:28px;height:16px;margin-top:-8px;top:{{d@I@.pitchTop}};border-radius:3px;background:#ece8e1;box-shadow:0 0 0 2px #121110"></div>
        <button aria-label="Pitch fader deck @L@" onMouseDown="{{d@I@.pitchDown}}" style="position:absolute;inset:0;width:100%;height:100%;padding:0;border:none;background:none;opacity:0;cursor:ns-resize"></button></div></div>
  </div>
</section>'''
    loop = btn('Loop', 'd%d.loopBg' % i, 'd%d.loopFg' % i, 'd%d.loopToggle' % i, w=52, h=26, fs=11)
    half = btn('½', 'd%d.neutBg' % i, 'd%d.neutFg' % i, 'd%d.loopHalf' % i, w=30, h=26, fs=12)
    dbl = btn('×2', 'd%d.neutBg' % i, 'd%d.neutFg' % i, 'd%d.loopDouble' % i, w=30, h=26, fs=12)
    kl = btn('Key lock', 'd%d.klBg' % i, 'd%d.klFg' % i, 'd%d.klToggle' % i, h=26, fs=11)
    sl = btn('Slip', 'd%d.slBg' % i, 'd%d.slFg' % i, 'd%d.slToggle' % i, h=26, fs=11)
    de = btn('Delete cue', 'd%d.dlBg' % i, 'd%d.dlFg' % i, 'd%d.dlToggle' % i, h=26, fs=11)
    s = (s.replace('@PADS@', pads).replace('@LOOP@', loop).replace('@HALF@', half).replace('@DBL@', dbl)
          .replace('@KEYLOCK@', kl).replace('@SLIP@', sl).replace('@DEL@', de))
    return s.replace('@X@', str(x)).replace('@I@', str(i)).replace('@C@', c).replace('@L@', 'AB'[i]).replace('@MONO@', MONO)

def strip(i):
    c = DECK_COL[i]
    s = '''<div style="width:150px;display:flex;flex-direction:column;gap:6px">
  <div style="display:flex;gap:6px">
    <div style="display:grid;grid-template-columns:56px 56px;grid-auto-rows:60px;gap:0">@K1@@K2@@K3@@K4@@K5@
      <button aria-pressed="{{d@I@.pfl}}" onClick="{{d@I@.pflToggle}}" style="margin:10px 6px;height:28px;border-radius:3px;border:1px solid #3e3b35;background:{{d@I@.pflBg}};color:{{d@I@.pflFg}};font-size:11px;font-weight:600">CUE</button></div>
    <div style="display:flex;gap:4px;height:186px">
      <div style="position:relative;width:12px;border-radius:2px;background:#0b0a09;overflow:hidden"><div style="position:absolute;inset:0;clip-path:{{d@I@.mclip}};background:linear-gradient(to top,#5cc08a 0 64%,#e0b050 64% 91%,#e5674f 91% 100%)"></div></div>
      <div style="position:relative;width:26px"><div style="position:absolute;left:11px;top:0;bottom:0;width:3px;border-radius:2px;background:#3e3b35"></div>
        <div style="position:absolute;left:0;width:26px;height:20px;margin-top:-10px;top:{{d@I@.faderTop}};border-radius:3px;background:linear-gradient(#ece8e1,#b3ada4);box-shadow:0 0 0 2px #121110"><div style="margin:9px 4px 0;height:2px;background:@C@"></div></div>
        <button aria-label="Channel fader @L@" onMouseDown="{{d@I@.faderDown}}" style="position:absolute;inset:0;width:100%;height:100%;padding:0;border:none;background:none;opacity:0;cursor:ns-resize"></button></div></div>
  </div></div>'''
    ks = [knob(i, 'gain', 'GAIN', c), knob(i, 'hi', 'HI', '#ece8e1'), knob(i, 'mid', 'MID', '#ece8e1'), knob(i, 'lo', 'LOW', '#ece8e1'), knob(i, 'filt', 'FILTER', ACC)]
    for n, k in enumerate(ks): s = s.replace('@K%d@' % (n + 1), k)
    return s.replace('@I@', str(i)).replace('@C@', c).replace('@L@', 'AB'[i])

def fx_unit(j):
    s = '''<div style="flex:1;min-width:0;height:96px;box-sizing:border-box;padding:8px;border:1px solid #2a2824;border-radius:5px;background:#121110;display:flex;flex-direction:column;gap:6px">
  <div style="display:flex;align-items:center;gap:6px"><span style="font-size:10px;color:#8e887e">FX @N@</span>
    <button onClick="{{fx@J@.prev}}" style="width:20px;height:22px;padding:0;border:1px solid #3e3b35;border-radius:3px;background:transparent;color:#b3ada4">‹</button>
    <span style="flex:1;text-align:center;font-size:12px;font-weight:600">{{fx@J@.name}}</span>
    <button onClick="{{fx@J@.next}}" style="width:20px;height:22px;padding:0;border:1px solid #3e3b35;border-radius:3px;background:transparent;color:#b3ada4">›</button>
    <button onClick="{{fx@J@.toggle}}" style="width:34px;height:22px;padding:0;border:1px solid {{fx@J@.onBd}};border-radius:3px;background:{{fx@J@.onBg}};color:{{fx@J@.onFg}};font-size:10px;font-weight:700">ON</button></div>
  <div style="display:flex;align-items:center;gap:2px;justify-content:space-between">@KN@
    <div style="display:flex;flex-direction:column;gap:3px"><span style="font-size:9px;color:#8e887e">ASSIGN</span><div style="display:flex;gap:3px">@AS@</div></div></div>
  </div>'''
    kn = ''
    for key, lab in (('wet', 'DRY/WET'), ('p1', 'TIME'), ('p2', 'FDBK')):
        kn += '''<div style="position:relative;display:flex;flex-direction:column;align-items:center;gap:1px;width:48px"><div style="position:relative;width:30px;height:30px;border-radius:50%;background:radial-gradient(circle at 35% 30%,#2e2b27,#1a1917);border:2px solid #3e3b35;box-sizing:border-box;transform:rotate({{fx@J@.r_@K@}})"><div style="position:absolute;left:calc(50% - 1px);top:2px;width:2px;height:9px;border-radius:1px;background:#e0b050"></div></div>
<button aria-label="FX @J@ @L@" onMouseDown="{{fx@J@.k_@K@}}" style="position:absolute;top:0;left:calc(50% - 15px);width:30px;height:30px;padding:0;border:none;background:none;opacity:0;cursor:ns-resize"></button><span style="font-size:8px;color:#8e887e">@L@</span></div>'''.replace('@K@', key).replace('@L@', lab)
    asg = ''
    for a, lab in enumerate(('A', 'B', 'M')):
        asg += '<button onClick="{{fx@J@.as%d}}" style="width:22px;height:20px;padding:0;border:1px solid #3e3b35;border-radius:3px;background:{{fx@J@.asBg%d}};color:{{fx@J@.asFg%d}};font-size:10px;font-weight:600">%s</button>' % (a, a, a, lab)
    return s.replace('@KN@', kn).replace('@AS@', asg).replace('@J@', str(j)).replace('@N@', str(j + 1))

def center():
    s = '''<div style="width:168px;display:flex;flex-direction:column;align-items:center;gap:8px">
  <div style="display:flex;gap:6px;height:120px;padding:4px;border-radius:5px;background:#0b0a09;box-sizing:border-box">
    <div style="position:relative;width:14px;border-radius:2px;overflow:hidden;background:rgba(46,43,39,.55)"><div style="position:absolute;inset:0;clip-path:{{mix.clipL}};background:linear-gradient(to top,#5cc08a 0 64%,#e0b050 64% 91%,#e5674f 91% 100%)"></div></div>
    <div style="position:relative;width:14px;border-radius:2px;overflow:hidden;background:rgba(46,43,39,.55)"><div style="position:absolute;inset:0;clip-path:{{mix.clipR}};background:linear-gradient(to top,#5cc08a 0 64%,#e0b050 64% 91%,#e5674f 91% 100%)"></div></div></div>
  <div style="display:flex;justify-content:space-between;width:100%">@MK@</div>
  <div style="display:flex;gap:6px;align-items:center;width:100%">
    <button onClick="{{mix.recToggle}}" style="flex:1;height:28px;border-radius:3px;border:1px solid {{mix.recBd}};background:{{mix.recBg}};color:{{mix.recFg}};font-size:11px;font-weight:700">{{mix.recText}}</button>
    <button onClick="{{mix.quantToggle}}" style="flex:1;height:28px;border-radius:3px;border:1px solid #3e3b35;background:{{mix.quantBg}};color:{{mix.quantFg}};font-size:11px;font-weight:600">QUANT</button></div>
  <div style="@MONO@;font-size:11px;color:#8e887e">MASTER {{mix.bpm}} BPM</div>
</div>'''
    mk = ''
    for key, lab in (('master', 'MASTER'), ('booth', 'BOOTH'), ('phones', 'PHONES')):
        mk += '''<div style="position:relative;display:flex;flex-direction:column;align-items:center;gap:1px;width:52px"><div style="position:relative;width:34px;height:34px;border-radius:50%;background:radial-gradient(circle at 35% 30%,#2e2b27,#1a1917);border:2px solid #3e3b35;box-sizing:border-box;transform:rotate({{mix.r_@K@}})"><div style="position:absolute;left:calc(50% - 1px);top:2px;width:2px;height:11px;border-radius:1px;background:#ece8e1"></div></div>
<button aria-label="@L@" onMouseDown="{{mix.k_@K@}}" style="position:absolute;top:0;left:calc(50% - 17px);width:34px;height:34px;padding:0;border:none;background:none;opacity:0;cursor:ns-resize"></button><span style="font-size:8px;color:#8e887e">@L@</span></div>'''.replace('@K@', key).replace('@L@', lab)
    return s.replace('@MK@', mk).replace('@MONO@', MONO)

def mixer():
    return '''<section style="position:absolute;left:548px;top:255px;width:504px;height:440px;box-sizing:border-box;padding:10px;border:1px solid #2a2824;border-radius:6px;background:#161513;display:flex;flex-direction:column;gap:8px">
  <div style="display:flex;gap:10px">@FX0@@FX1@</div>
  <div style="display:flex;justify-content:space-between;align-items:flex-start;flex:1">@S0@@C@@S1@</div>
  <div style="display:grid;gap:4px">
    <div style="display:flex;justify-content:space-between;align-items:center;font-size:11px"><span style="color:#74d5cf;font-weight:700">A</span>
      <button onClick="{{mix.curveToggle}}" style="height:22px;padding:0 8px;border:1px solid #3e3b35;border-radius:3px;background:transparent;color:#b3ada4;font-size:10px">Curve · {{mix.curve}}</button><span style="color:#e5ad68;font-weight:700">B</span></div>
    <div style="position:relative;height:34px"><div style="position:absolute;left:0;right:0;top:15px;height:4px;border-radius:2px;background:#3e3b35"></div>
      <div style="position:absolute;top:3px;width:34px;height:28px;margin-left:-17px;left:{{mix.cfPct}};border-radius:3px;background:linear-gradient(#ece8e1,#b3ada4);box-shadow:0 0 0 2px #121110"><div style="margin:13px 6px 0;height:2px;background:#14110d"></div></div>
      <button aria-label="Crossfader" onMouseDown="{{mix.cfDown}}" style="position:absolute;inset:0;width:100%;height:100%;padding:0;border:none;background:none;opacity:0;cursor:ew-resize"></button></div></div>
</section>'''.replace('@FX0@', fx_unit(0)).replace('@FX1@', fx_unit(1)).replace('@S0@', strip(0)).replace('@S1@', strip(1)).replace('@C@', center())

def library():
    s = '''<section style="position:absolute;left:16px;top:705px;width:1568px;height:268px;box-sizing:border-box;border:1px solid #2a2824;border-radius:6px;background:#161513;display:grid;grid-template-columns:190px minmax(0,1fr) 296px;overflow:hidden">
  <div style="border-right:1px solid #2a2824;padding:10px 0;font-size:12px;color:#b3ada4;display:flex;flex-direction:column;gap:2px">
    <div style="padding:2px 14px;font-size:10px;color:#8e887e">LIBRARY</div>
    <div style="padding:5px 14px;background:#201e1b;color:#ece8e1;border-left:3px solid @A@">Collection</div><div style="padding:5px 14px">Recently added</div>
    <div style="padding:8px 14px 2px;font-size:10px;color:#8e887e">PLAYLISTS</div><div style="padding:5px 14px">Warm-up</div><div style="padding:5px 14px">Peak time</div>
    <div style="padding:8px 14px 2px;font-size:10px;color:#8e887e">CRATES</div><div style="padding:5px 14px">House</div><div style="padding:5px 14px">Techno</div></div>
  <div style="display:flex;flex-direction:column;min-width:0">
    <div style="display:flex;align-items:center;gap:8px;padding:8px 10px;border-bottom:1px solid #2a2824">
      <div style="width:240px;height:26px;box-sizing:border-box;border:1px solid #3e3b35;border-radius:3px;background:#121110;display:flex;align-items:center;padding:0 8px;color:#8e887e;font-size:12px">Search title, artist, key</div><span style="flex:1"></span>
      <button onClick="{{loadA}}" style="height:26px;padding:0 12px;border:1px solid #74d5cf;border-radius:3px;background:transparent;color:#74d5cf;font-size:12px;font-weight:600">Load to A</button>
      <button onClick="{{loadB}}" style="height:26px;padding:0 12px;border:1px solid #e5ad68;border-radius:3px;background:transparent;color:#e5ad68;font-size:12px;font-weight:600">Load to B</button></div>
    <div style="display:grid;grid-template-columns:34px minmax(0,2fr) minmax(0,1.4fr) 70px 50px 60px 80px 40px;padding:5px 10px;font-size:10px;color:#8e887e;border-bottom:1px solid #2a2824"><span>#</span><span>Title</span><span>Artist</span><span>BPM</span><span>Key</span><span>Time</span><span>Rating</span><span>Deck</span></div>
    <sc-for list="{{rows}}" as="r" hint-placeholder-count="8">
      <button onClick="{{r.select}}" style="display:grid;grid-template-columns:34px minmax(0,2fr) minmax(0,1.4fr) 70px 50px 60px 80px 40px;height:24px;align-items:center;padding:0 10px;border:none;border-bottom:1px solid #201e1b;background:{{r.bg}};color:#ece8e1;font-size:12px;text-align:left;border-radius:0"><span style="color:#8e887e">{{r.n}}</span><span style="font-weight:600;white-space:nowrap;overflow:hidden;text-overflow:ellipsis">{{r.t}}</span><span style="color:#b3ada4;white-space:nowrap;overflow:hidden;text-overflow:ellipsis">{{r.a}}</span><span style="@MONO@">{{r.bpm}}</span><span style="@MONO@">{{r.key}}</span><span style="@MONO@">{{r.len}}</span><span style="color:#e0b050;letter-spacing:1px">{{r.stars}}</span><span style="font-weight:700;color:{{r.dc}}">{{r.deck}}</span></button>
    </sc-for></div>
  <div style="border-left:1px solid #2a2824;padding:10px;display:flex;flex-direction:column;gap:8px">
    <div style="display:flex;justify-content:space-between;font-size:10px;color:#8e887e"><span>SAMPLER</span><span>Bank 1</span></div>
    <div style="display:grid;grid-template-columns:repeat(4,1fr);gap:6px">
      <sc-for list="{{pads}}" as="p" hint-placeholder-count="8"><button onClick="{{p.hit}}" style="height:54px;border-radius:4px;border:1px solid #3e3b35;background:{{p.bg}};color:{{p.fg}};font-size:11px;font-weight:600;padding:2px">{{p.name}}</button></sc-for></div>
    <div style="display:flex;align-items:center;gap:8px;font-size:11px;color:#b3ada4;margin-top:4px"><span>Vol</span><div style="flex:1;height:3px;background:#3e3b35;position:relative"><div style="position:absolute;left:0;top:0;bottom:0;width:72%;background:#7fa7e8"></div></div><span style="@MONO@">−3 dB</span></div>
    <div style="font-size:11px;color:#8e887e">Trigger samples over the mix. Output follows the master bus.</div></div>
</section>'''.replace('@MONO@', MONO).replace('@A@', ACC)
    return s

JS = r'''
const TR = __TRACKS__;
TR.forEach((x, n) => { if (!x.wave.length) x.wave = TR[n % 4].wave; });
const HC = __HC__;
const FXN = ['Echo', 'Reverb', 'Flanger', 'Filter', 'Gate', 'Phaser'];
const SAMP = ['Air horn', 'Siren', 'Rewind', 'Clap', 'Impact', 'Riser', 'Vox A', 'Vox B'];
const KEYS = { hi: 1, mid: 1, lo: 1 };
const clamp = (x, a = 0, b = 1) => Math.max(a, Math.min(b, x));
const clock = (s) => Math.floor(s / 60) + ':' + String(Math.floor(s % 60)).padStart(2, '0');
const PXS = 14;
const mkDeck = (i, tr, p0) => ({ track: tr, p0, t0: 0, playing: true, rate: 1, gain: 0.5, hi: 0.5, mid: 0.5, lo: 0.5, filt: 0.5, fader: 0.85, pfl: i === 0,
  loop: { on: false, start: 0, beats: 4 }, hot: [null, null, null, null, null, null, null, null], hotDel: false, keylock: true, slip: false, cueSec: 0 });

class Component extends DCLogic {
  ensure() {
    if (!this.state || !this.state.decks) {
      const d0 = mkDeck(0, 0, 18); d0.hot[0] = 18; d0.hot[1] = 62; d0.hot[3] = 120; d0.cueSec = 18;
      const d1 = mkDeck(1, 1, 52); d1.hot[0] = 52; d1.hot[2] = 140; d1.cueSec = 52; d1.rate = 0.97; d1.fader = 0.78;
      this.state = { ph: 0, cf: 0.5, curve: 0, master: 0.8, booth: 0.6, phones: 0.7, quant: true, rec: false, recT0: 0, sel: 2, decks: [d0, d1],
        fx: [{ type: 0, on: true, wet: 0.35, p1: 0.5, p2: 0.4, a: [true, false, false] }, { type: 1, on: false, wet: 0.3, p1: 0.6, p2: 0.5, a: [false, true, false] }],
        samp: [-9, -9, -9, -9, -9, -9, -9, -9] };
    }
  }
  componentDidMount() {
    this.t0 = Date.now();
    this.timer = setInterval(() => {
      if (this.props && this.props.live === false) return;
      if (this.state && this.state.busy) return;
      this.setState({ ph: (Date.now() - this.t0) / 1000 });
    }, 70);
  }
  componentWillUnmount() { if (this.timer) clearInterval(this.timer); }
  pos(d, t) {
    const tr = TR[d.track];
    let p = d.playing ? d.p0 + (t - d.t0) * d.rate : d.p0;
    if (d.loop.on) { const L = d.loop.beats * 60 / tr.bpm; if (p >= d.loop.start + L && d.playing) p = d.loop.start + ((p - d.loop.start) % L); }
    return ((p % tr.len) + tr.len) % tr.len;
  }
  setDeck(i, patch) { this.setState({ decks: this.state.decks.map((d, k) => k === i ? { ...d, ...patch } : d) }); }
  snap(i) { const d = this.state.decks[i], t = this.state.ph || 0; return { p0: this.pos(d, t), t0: t }; }
  play(i) { return () => { const d = this.state.decks[i]; this.setDeck(i, { ...this.snap(i), playing: !d.playing }); }; }
  cue(i) { return () => { const d = this.state.decks[i]; if (d.playing) this.setDeck(i, { p0: d.cueSec, t0: this.state.ph || 0, playing: false }); else this.setDeck(i, { cueSec: d.p0 }); }; }
  sync(i) {
    return () => {
      const S = this.state, d = S.decks[i], o = S.decks[1 - i], t = S.ph || 0;
      const eff = TR[o.track].bpm * o.rate;
      this.setDeck(i, { ...this.snap(i), rate: clamp(eff / TR[d.track].bpm, 0.84, 1.16) });
    };
  }
  hot(i, k) {
    return () => {
      const d = this.state.decks[i], t = this.state.ph || 0, p = this.pos(d, t);
      const hot = d.hot.slice();
      if (d.hotDel && hot[k] != null) { hot[k] = null; this.setDeck(i, { hot }); return; }
      if (hot[k] == null) { hot[k] = p; this.setDeck(i, { hot }); return; }
      this.setDeck(i, { p0: hot[k], t0: t });
    };
  }
  loopToggle(i) {
    return () => {
      const d = this.state.decks[i], s = this.snap(i), bl = 60 / TR[d.track].bpm;
      const start = this.state.quant ? Math.floor(s.p0 / bl) * bl : s.p0;
      this.setDeck(i, { ...s, loop: { ...d.loop, on: !d.loop.on, start } });
    };
  }
  loopSize(i, f) { return () => { const d = this.state.decks[i]; this.setDeck(i, { ...this.snap(i), loop: { ...d.loop, beats: clamp(d.loop.beats * f, 0.25, 32) } }); }; }
  knob(i, key) {
    return (e) => {
      e.preventDefault();
      const y0 = e.clientY, v0 = this.state.decks[i][key], doc = e.currentTarget.ownerDocument;
      const mv = (ev) => this.setDeck(i, { [key]: clamp(v0 + (y0 - ev.clientY) / 110) });
      const up = () => { doc.removeEventListener('mousemove', mv); doc.removeEventListener('mouseup', up); };
      doc.addEventListener('mousemove', mv); doc.addEventListener('mouseup', up);
    };
  }
  gknob(key) {
    return (e) => {
      e.preventDefault();
      const y0 = e.clientY, v0 = this.state[key], doc = e.currentTarget.ownerDocument;
      const mv = (ev) => this.setState({ [key]: clamp(v0 + (y0 - ev.clientY) / 110) });
      const up = () => { doc.removeEventListener('mousemove', mv); doc.removeEventListener('mouseup', up); };
      doc.addEventListener('mousemove', mv); doc.addEventListener('mouseup', up);
    };
  }
  fxKnob(j, key) {
    return (e) => {
      e.preventDefault();
      const y0 = e.clientY, v0 = this.state.fx[j][key], doc = e.currentTarget.ownerDocument;
      const mv = (ev) => this.setFx(j, { [key]: clamp(v0 + (y0 - ev.clientY) / 90) });
      const up = () => { doc.removeEventListener('mousemove', mv); doc.removeEventListener('mouseup', up); };
      doc.addEventListener('mousemove', mv); doc.addEventListener('mouseup', up);
    };
  }
  setFx(j, patch) { this.setState({ fx: this.state.fx.map((f, k) => k === j ? { ...f, ...patch } : f) }); }
  slide(e, vertical, apply) {
    e.preventDefault();
    const el = e.currentTarget, r = el.getBoundingClientRect(), doc = el.ownerDocument;
    const set = (ev) => apply(clamp(vertical ? 1 - (ev.clientY - r.top) / r.height : (ev.clientX - r.left) / r.width));
    set(e);
    const up = () => { doc.removeEventListener('mousemove', set); doc.removeEventListener('mouseup', up); };
    doc.addEventListener('mousemove', set); doc.addEventListener('mouseup', up);
  }
  load(i) {
    return () => {
      const S = this.state, t = S.ph || 0;
      const d = mkDeck(i, S.sel, 0); d.t0 = t; d.playing = false; d.pfl = S.decks[i].pfl; d.fader = S.decks[i].fader;
      this.setState({ decks: S.decks.map((x, k) => k === i ? d : x) });
    };
  }
  gains(S) {
    const x = S.cf;
    if (S.curve === 0) return [Math.min(1, 2 * (1 - x)), Math.min(1, 2 * x)];
    if (S.curve === 1) return [x < 0.9 ? 1 : (1 - x) / 0.1, x > 0.1 ? 1 : x / 0.1];
    return [Math.cos(x * Math.PI / 2), Math.sin(x * Math.PI / 2)];
  }
  chan(i, t) {
    const d = this.state.decks[i];
    if (!d.playing) return 0;
    const tr = TR[d.track], p = this.pos(d, t);
    const phase = (p * tr.bpm * d.rate / 60) % 1;
    const kick = Math.exp(-phase * 5);
    const sig = 0.42 + 0.46 * kick * (0.85 + 0.15 * Math.sin(p * 3.1 + i)) + 0.06 * Math.sin(p * 11 + i);
    const eq = 0.7 + 0.3 * ((d.hi + d.mid + d.lo) / 1.5);
    const kill = (d.hi < 0.04 ? 0.9 : 1) * (d.mid < 0.04 ? 0.8 : 1) * (d.lo < 0.04 ? 0.6 : 1);
    const f = Math.abs(d.filt - 0.5) * 2;
    return clamp(sig * (0.35 + d.gain * 1.0) * eq * kill * (1 - 0.55 * f * f) * Math.pow(d.fader, 1.3));
  }
  renderVals() {
    this.ensure();
    const S = this.state, t = S.ph || 0, out = {};
    const g = this.gains(S);
    const lv = [this.chan(0, t), this.chan(1, t)];
    S.decks.forEach((d, i) => {
      const tr = TR[d.track], p = this.pos(d, t), col = i ? '#e5ad68' : '#74d5cf';
      const bpm = tr.bpm * d.rate, mclip = 'inset(' + ((1 - lv[i]) * 100).toFixed(1) + '% 0 0 0)';
      const o = {
        title: tr.t, artist: tr.a, bpm: bpm.toFixed(1), key: tr.key, timeEl: clock(p), timeRem: clock(tr.len - p),
        ovBg: tr.wave[i], ovPos: (p / tr.len * 100).toFixed(2) + '%',
        waveBg: tr.wave[i], gridSize: (PXS * 60 / tr.bpm).toFixed(2) + 'px 100%',
        wavePos: 'calc(50% - ' + (p * PXS).toFixed(1) + 'px) 0, calc(50% - ' + (p * PXS).toFixed(1) + 'px) 0',
        loopLeft: 'calc(50% + ' + ((d.loop.start - p) * PXS).toFixed(1) + 'px)', loopW: (d.loop.beats * 60 / tr.bpm * PXS).toFixed(1) + 'px', loopVis: d.loop.on ? 'block' : 'none',
        jogRot: 'rotate(' + (d.playing ? ((t * 200 * d.rate * 0.6) % 360).toFixed(1) : (p * 120 % 360).toFixed(1)) + 'deg)',
        playing: d.playing ? 'true' : 'false', playBg: d.playing ? col : 'transparent', playFg: d.playing ? '#11191a' : '#ece8e1', playLabel: d.playing ? 'PAUSE' : 'PLAY',
        cueBd: d.playing ? '#3e3b35' : '#e0b050', syncBg: Math.abs(bpm - TR[S.decks[1 - i].track].bpm * S.decks[1 - i].rate) < 0.15 ? '#7fa7e8' : 'transparent',
        syncFg: Math.abs(bpm - TR[S.decks[1 - i].track].bpm * S.decks[1 - i].rate) < 0.15 ? '#0e1014' : '#ece8e1',
        pitchTop: ((1 - (d.rate - 0.84) / 0.32) * 100).toFixed(1) + '%', pitchText: (d.rate >= 1 ? '+' : '−') + Math.abs((d.rate - 1) * 100).toFixed(1) + '%',
        loopBg: d.loop.on ? '#e0b050' : 'transparent', loopFg: d.loop.on ? '#14110d' : '#ece8e1', loopText: d.loop.beats < 1 ? '1/' + Math.round(1 / d.loop.beats) : String(d.loop.beats),
        neutBg: 'transparent', neutFg: '#ece8e1',
        klBg: d.keylock ? '#7fa7e8' : 'transparent', klFg: d.keylock ? '#0e1014' : '#ece8e1', slBg: d.slip ? '#7fa7e8' : 'transparent', slFg: d.slip ? '#0e1014' : '#ece8e1',
        dlBg: d.hotDel ? '#e5674f' : 'transparent', dlFg: d.hotDel ? '#14110d' : '#ece8e1',
        pfl: d.pfl ? 'true' : 'false', pflBg: d.pfl ? '#e0b050' : 'transparent', pflFg: d.pfl ? '#14110d' : '#b3ada4',
        mclip, faderTop: ((1 - d.fader) * 100).toFixed(1) + '%',
        play: this.play(i), cue: this.cue(i), sync: this.sync(i),
        pitchDown: (e) => this.slide(e, true, (x) => this.setDeck(i, { ...this.snap(i), rate: 0.84 + x * 0.32 })),
        faderDown: (e) => this.slide(e, true, (x) => this.setDeck(i, { fader: x })),
        loopToggle: this.loopToggle(i), loopHalf: this.loopSize(i, 0.5), loopDouble: this.loopSize(i, 2),
        klToggle: () => this.setDeck(i, { keylock: !d.keylock }), slToggle: () => this.setDeck(i, { slip: !d.slip }), dlToggle: () => this.setDeck(i, { hotDel: !d.hotDel }),
        pflToggle: () => this.setDeck(i, { pfl: !d.pfl })
      };
      for (let k = 0; k < 8; k++) {
        const h = d.hot[k], on = h != null;
        o['hot' + k] = this.hot(i, k);
        o['hotBg' + k] = on ? HC[k] : 'transparent'; o['hotFg' + k] = on ? '#14110d' : '#8e887e'; o['hotT' + k] = on ? clock(h) : '–';
        o['hx' + k] = 'calc(50% + ' + (((h || 0) - p) * PXS).toFixed(1) + 'px)'; o['hv' + k] = on ? 'block' : 'none';
      }
      ['gain', 'hi', 'mid', 'lo', 'filt'].forEach((key) => { o['r_' + key] = (-135 + d[key] * 270).toFixed(1) + 'deg'; o['k_' + key] = this.knob(i, key); });
      out['d' + i] = o;
    });
    const m = clamp(Math.sqrt((lv[0] * g[0]) ** 2 + (lv[1] * g[1]) ** 2) * S.master * 1.2);
    const bpmM = TR[S.decks[0].track].bpm * S.decks[0].rate;
    const rec = S.rec ? Math.floor(t - S.recT0) : 0;
    const mix = {
      clipL: 'inset(' + ((1 - m) * 100).toFixed(1) + '% 0 0 0)', clipR: 'inset(' + ((1 - clamp(m * (0.93 + 0.07 * Math.sin(t * 2.3)))) * 100).toFixed(1) + '% 0 0 0)',
      bpm: bpmM.toFixed(1), cfPct: (S.cf * 100).toFixed(1) + '%', cfDown: (e) => this.slide(e, false, (x) => this.setState({ cf: x })),
      curve: ['Smooth', 'Sharp', 'Fade'][S.curve], curveToggle: () => this.setState({ curve: (S.curve + 1) % 3 }),
      quantBg: S.quant ? '#7fa7e8' : 'transparent', quantFg: S.quant ? '#0e1014' : '#ece8e1', quantToggle: () => this.setState({ quant: !S.quant }),
      recBg: S.rec ? '#e5674f' : 'transparent', recFg: S.rec ? '#14110d' : '#ece8e1', recBd: S.rec ? '#e5674f' : '#3e3b35',
      recText: S.rec ? '● ' + clock(rec) : '● REC', recToggle: () => this.setState({ rec: !S.rec, recT0: t })
    };
    ['master', 'booth', 'phones'].forEach((key) => { mix['r_' + key] = (-135 + S[key] * 270).toFixed(1) + 'deg'; mix['k_' + key] = this.gknob(key); });
    out.mix = mix;
    S.fx.forEach((f, j) => {
      const o = { name: FXN[f.type], onBg: f.on ? '#e0b050' : 'transparent', onFg: f.on ? '#14110d' : '#b3ada4', onBd: f.on ? '#e0b050' : '#3e3b35',
        prev: () => this.setFx(j, { type: (f.type + FXN.length - 1) % FXN.length }), next: () => this.setFx(j, { type: (f.type + 1) % FXN.length }), toggle: () => this.setFx(j, { on: !f.on }) };
      ['wet', 'p1', 'p2'].forEach((key) => { o['r_' + key] = (-135 + f[key] * 270).toFixed(1) + 'deg'; o['k_' + key] = this.fxKnob(j, key); });
      [0, 1, 2].forEach((a) => { o['as' + a] = () => this.setFx(j, { a: f.a.map((v, q) => q === a ? !v : v) }); o['asBg' + a] = f.a[a] ? '#7fa7e8' : 'transparent'; o['asFg' + a] = f.a[a] ? '#0e1014' : '#b3ada4'; });
      out['fx' + j] = o;
    });
    out.rows = TR.map((tr, n) => {
      const la = S.decks[0].track === n, lb = S.decks[1].track === n;
      return { n: n + 1, t: tr.t, a: tr.a, bpm: tr.bpm.toFixed(1), key: tr.key, len: clock(tr.len), stars: '★★★★★'.slice(0, tr.stars) + '☆☆☆☆☆'.slice(0, 5 - tr.stars),
        bg: S.sel === n ? 'rgba(127,167,232,.18)' : 'transparent', deck: (la ? 'A' : '') + (lb ? 'B' : ''), dc: la ? '#74d5cf' : '#e5ad68', select: () => this.setState({ sel: n }) };
    });
    out.pads = SAMP.map((name, k) => {
      const age = t - S.samp[k], lit = clamp(1 - age / 0.5);
      return { name, bg: lit > 0 ? 'rgba(127,167,232,' + (0.15 + lit * 0.8).toFixed(2) + ')' : '#1d1b18', fg: lit > 0.4 ? '#0e1014' : '#ece8e1', hit: () => this.setState({ samp: S.samp.map((v, q) => q === k ? (this.state.ph || 0) : v) }) };
    });
    out.loadA = this.load(0); out.loadB = this.load(1);
    out.tabs = TABS;
    return out;
  }
}
'''

TABS = [{"l": t, "bd": ACC if t == 'DJ' else 'transparent', "fg": '#ece8e1' if t == 'DJ' else '#b3ada4'}
        for t in ['Console', 'Equalizer', 'Matrix', 'Macros', 'DJ', 'Apps', 'Reference', 'Settings']]

def build():
    js = JS.replace('__TRACKS__', tracks_js()).replace('__HC__', json.dumps(HC)).replace('out.tabs = TABS;', 'out.tabs = ' + json.dumps(TABS) + ';')
    markup = '''<div style="position:relative;width:1600px;height:1000px;box-sizing:border-box;background:#0e0d0c;color:#ece8e1;font-family:'IBM Plex Sans','Segoe UI',system-ui,sans-serif;font-size:13px;line-height:1.4;overflow:hidden">
  <div style="position:absolute;left:0;top:0;width:1600px;height:45px;box-sizing:border-box;display:flex;align-items:center;gap:16px;padding:0 12px;border-bottom:1px solid #2a2824;background:#161513">
    <div style="display:flex;align-items:center;gap:8px;font-size:14px;font-weight:600"><svg width="16" height="16" viewBox="0 0 16 16" aria-hidden="true"><rect x="1" y="8" width="3.5" height="7" fill="#ece8e1"/><rect x="6.2" y="2" width="3.5" height="13" fill="#ece8e1"/><rect x="11.5" y="6" width="3.5" height="9" fill="#ece8e1"/></svg>SoundBar</div>
    <div style="display:flex"><sc-for list="{{tabs}}" as="t" hint-placeholder-count="8"><span style="display:inline-flex;align-items:center;height:44px;padding:0 12px;box-sizing:border-box;border-top:2px solid {{t.bd}};color:{{t.fg}}">{{t.l}}</span></sc-for></div>
    <div style="margin-left:auto;@MONO@;font-size:12px;color:#b3ada4">48000 Hz · Engine running</div></div>
  @L0@@L1@
  @D0@@MIX@@D1@
  @LIB@
  <div style="position:absolute;left:0;top:975px;width:1600px;height:25px;box-sizing:border-box;display:flex;gap:16px;padding:4px 12px;border-top:1px solid #2a2824;background:#161513;color:#8e887e;@MONO@;font-size:11px"><span>DJ · 2 decks</span><span>Drag knobs up and down. Click a library row, then Load to A or B.</span></div>
</div>'''
    markup = (markup.replace('@L0@', deck_lane(0)).replace('@L1@', deck_lane(1)).replace('@D0@', deck_panel(0)).replace('@D1@', deck_panel(1))
              .replace('@MIX@', mixer()).replace('@LIB@', library()).replace('@MONO@', MONO))
    return page('SoundBar DJ Pro', 1600, 1000, '', FONTS, markup, js)

if __name__ == '__main__':
    open(os.path.join(OUT, 'DJ_Pro.dc.html'), 'w').write(build())
    print('ok')
