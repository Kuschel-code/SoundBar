#!/usr/bin/env python3
# SoundBar pages in the same "pro" design language as DJ_Pro: Console, Equalizer, Matrix, Macros, Apps, Reference, Settings
import math, json, os
from gen_f import page, OUT
from gen_dj import MONO, FONTS, ACC

TABS = ['Console', 'Equalizer', 'Matrix', 'Macros', 'DJ', 'Apps', 'Reference', 'Settings']
BG, PANEL, RAISED, LINE, LINE2, TX, TX2, TX3 = '#0e0d0c', '#161513', '#1d1b18', '#2a2824', '#3e3b35', '#ece8e1', '#b3ada4', '#8e887e'
OK, WARN, CLIP = '#5cc08a', '#e0b050', '#e5674f'
BAND = ['#e5674f', '#e0b050', '#5cc08a', '#4fb8c4', '#7fa7e8', '#c77fa8']
CHCOL = ['#e0875f', '#7fa7e8', '#5cc08a', '#e0b050', '#c77fa8', '#4fb8c4', '#9a86d8']
GRAD = 'linear-gradient(to top,#5cc08a 0 64%,#e0b050 64% 91%,#e5674f 91% 100%)'
GRADH = 'linear-gradient(to right,#5cc08a 0 64%,#e0b050 64% 91%,#e5674f 91% 100%)'

def shell(active, body, status='48000 Hz · 480 smp', extra_status=''):
    tabs = ''.join('<span style="display:inline-flex;align-items:center;height:44px;padding:0 12px;box-sizing:border-box;border-top:2px solid %s;color:%s">%s</span>'
                   % (ACC if t == active else 'transparent', TX if t == active else TX2, t) for t in TABS)
    return f'''<div style="position:relative;width:1600px;height:1000px;box-sizing:border-box;background:{BG};color:{TX};font-family:'IBM Plex Sans','Segoe UI',system-ui,sans-serif;font-size:13px;line-height:1.4;overflow:hidden">
  <div style="position:absolute;left:0;top:0;width:1600px;height:45px;box-sizing:border-box;display:flex;align-items:center;gap:16px;padding:0 12px;border-bottom:1px solid {LINE};background:{PANEL}">
    <div style="display:flex;align-items:center;gap:8px;font-size:14px;font-weight:600"><svg width="16" height="16" viewBox="0 0 16 16" aria-hidden="true"><rect x="1" y="8" width="3.5" height="7" fill="{TX}"/><rect x="6.2" y="2" width="3.5" height="13" fill="{TX}"/><rect x="11.5" y="6" width="3.5" height="9" fill="{TX}"/></svg>SoundBar</div>
    <div style="display:flex">{tabs}</div>
    <div style="margin-left:auto;{MONO};font-size:12px;color:{TX2}">48000 Hz · Engine running</div></div>
  {body}
  <div style="position:absolute;left:0;top:975px;width:1600px;height:25px;box-sizing:border-box;display:flex;gap:16px;padding:4px 12px;border-top:1px solid {LINE};background:{PANEL};color:{TX3};{MONO};font-size:11px"><span>{status}</span><span>{extra_status}</span></div>
</div>'''

def box(x, y, w, h, inner, pad=14, extra=''):
    return f'<section style="position:absolute;left:{x}px;top:{y}px;width:{w}px;height:{h}px;box-sizing:border-box;padding:{pad}px;border:1px solid {LINE};border-radius:6px;background:{PANEL};{extra}">{inner}</section>'

def lab(t, extra=''):
    return f'<div style="font-size:11px;font-weight:500;letter-spacing:.08em;text-transform:uppercase;color:{TX3};{extra}">{t}</div>'

def sel(text, w=200, h=28):
    return f'<div style="width:{w}px;height:{h}px;box-sizing:border-box;border:1px solid {LINE2};border-radius:2px;background:{BG};display:flex;align-items:center;justify-content:space-between;padding:0 8px;font-size:12px;color:{TX}">{text}<span style="color:{TX3}">▾</span></div>'

def btn(t, on=False, w=None, h=28, col=None):
    c = col or ACC
    ww = f'width:{w}px;' if w else 'padding:0 12px;'
    return f'<button style="{ww}height:{h}px;border-radius:3px;border:1px solid {c if on else LINE2};background:{c if on else "transparent"};color:{"#0e1014" if on else TX};font-size:12px;font-weight:500;white-space:nowrap">{t}</button>'

def tog(on):
    return (f'<span style="display:inline-block;width:34px;height:18px;border-radius:9px;background:{ACC if on else LINE2};position:relative;flex:none"><span style="position:absolute;top:2px;left:{18 if on else 2}px;width:14px;height:14px;border-radius:50%;background:{"#0e1014" if on else TX2}"></span></span>')

def seg(opts, active, w=None):
    cells = ''.join(f'<span style="padding:0 12px;height:26px;display:inline-flex;align-items:center;font-size:12px;background:{ACC if o == active else "transparent"};color:{"#0e1014" if o == active else TX2};font-weight:{600 if o == active else 500}">{o}</span>' for o in opts)
    return f'<div style="display:inline-flex;border:1px solid {LINE2};border-radius:3px;overflow:hidden">{cells}</div>'

def knob_static(v, size=40, col=TX, label='', val=''):
    ang = -135 + v * 270
    return (f'<div style="display:flex;flex-direction:column;align-items:center;gap:3px;width:{size + 20}px"><div style="position:relative;width:{size}px;height:{size}px;border-radius:50%;background:radial-gradient(circle at 35% 30%,#2e2b27,#1a1917);border:2px solid {LINE2};box-sizing:border-box;transform:rotate({ang:.0f}deg)"><div style="position:absolute;left:calc(50% - 1px);top:2px;width:2px;height:{size // 3}px;border-radius:1px;background:{col}"></div></div>'
            f'<span style="font-size:10px;color:{TX3}">{label}</span><span style="{MONO};font-size:11px;color:{TX}">{val}</span></div>')

def vmeter(l, h=200, w=10):
    return f'<div style="position:relative;width:{w}px;height:{h}px;border-radius:2px;background:rgba(46,43,39,.55);overflow:hidden"><div style="position:absolute;inset:0;clip-path:inset({(1 - l) * 100:.0f}% 0 0 0);background:{GRAD}"></div></div>'

def hbar(l, w, h=8):
    return f'<div style="position:relative;width:{w}px;height:{h}px;border-radius:2px;background:rgba(46,43,39,.55);overflow:hidden"><div style="position:absolute;inset:0;clip-path:inset(0 {(1 - l) * 100:.0f}% 0 0);background:{GRADH}"></div></div>'

def make(title, markup, script='class Component extends DCLogic { renderVals() { return {}; } }'):
    return page(title, 1600, 1000, '', FONTS, markup, script)

# ------------------------------------------------------------------ Console
def console():
    names = [('Microphone', 'Shure MV7', 0.80, 0.62), ('Discord', 'Discord.exe', 0.68, 0.40), ('Spotify', 'Night Drive', 0.62, 0.54), ('Game', 'eurotrucks2.exe', 0.72, 0.78), ('Browser', 'firefox.exe', 0.66, 0.30), ('DJ', 'DJ Decks', 0.76, 0.70)]
    outs = [('A1', 'Headphones', 0.90, 0.58), ('B1', 'Stream, VB-CABLE', 0.90, 0.50)]
    def strip(i, n, sub, f, m, out=False, x=16):
        c = CHCOL[i] if not out else ACC
        mute = (i == 1 and not out)
        assign = ''.join(f'<span style="flex:1;height:26px;display:grid;place-items:center;border:1px solid {ACC if on else LINE2};border-radius:2px;background:{ACC if on else "transparent"};color:{"#0e1014" if on else TX2};font-size:11px;font-weight:600">{b}</span>'
                          for b, on in (('A1', (i % 2 == 0) or i == 5), ('B1', i in (0, 2, 5)))) if not out else ''
        knobs = ''.join(knob_static(v, 30, TX, l_) for l_, v in (('GAIN', 0.5), ('PAN', 0.5))) if not out else ''
        db = f * 66 - 60
        return f'''<div style="position:relative;width:132px;height:880px;box-sizing:border-box;border:1px solid {LINE};border-radius:6px;background:{PANEL};display:flex;flex-direction:column;overflow:hidden">
  <div style="height:3px;background:{c}"></div>
  <div style="padding:10px 10px 6px"><div style="font-size:14px;font-weight:650">{n}</div><div style="font-size:11px;color:{TX3};white-space:nowrap;overflow:hidden;text-overflow:ellipsis">{sub}</div></div>
  <div style="display:flex;justify-content:center;gap:2px;padding:2px 0 8px;min-height:62px">{knobs}</div>
  <div style="display:flex;gap:4px;padding:0 10px 8px">{assign}</div>
  <div style="display:flex;gap:4px;padding:0 10px 10px"><span style="flex:1;height:28px;display:grid;place-items:center;border-radius:2px;background:{'#e06a55' if mute else 'transparent'};border:1px solid {'#e06a55' if mute else LINE2};color:{'#14110d' if mute else TX2};font-size:11px;font-weight:600">M</span>{'' if out else f'<span style="flex:1;height:28px;display:grid;place-items:center;border-radius:2px;border:1px solid {LINE2};color:{TX2};font-size:11px;font-weight:600">S</span>'}</div>
  <div style="flex:1;display:flex;justify-content:center;gap:12px;padding:4px 10px 8px;min-height:0">
    <div style="display:flex;gap:3px;height:100%;padding:3px;border-radius:4px;background:#0b0a09;box-sizing:border-box">{vmeter(m * 0.95, 600, 9)}{vmeter(m, 600, 9)}</div>
    <div style="position:relative;width:30px;height:600px"><div style="position:absolute;left:13px;top:0;bottom:0;width:3px;border-radius:2px;background:{LINE2}"></div>
      <div style="position:absolute;left:0;width:30px;height:22px;margin-top:-11px;top:{(1 - f) * 600:.0f}px;border-radius:3px;background:linear-gradient(#ece8e1,#b3ada4);box-shadow:0 0 0 2px {BG}"><div style="margin:10px 4px 0;height:2px;background:{c}"></div></div></div></div>
  <div style="padding:6px 0 10px;text-align:center;{MONO};font-size:12px;color:{TX2}">{db:+.1f} dB</div></div>'''
    row = ''.join(f'<div style="position:absolute;left:{16 + i * 140}px;top:56px">{strip(i, n, s, f, m)}</div>' for i, (n, s, f, m) in enumerate(names))
    row += ''.join(f'<div style="position:absolute;left:{1308 + i * 144}px;top:56px">{strip(7 + i, n, s, f, m, True)}</div>' for i, (n, s, f, m) in enumerate(outs))
    toolbar = f'<div style="position:absolute;left:16px;top:8px;display:flex;gap:8px;align-items:center;width:1568px;height:0"></div>'
    # inspector in the middle gap
    insp = box(868, 56, 424, 880, f'''{'<div style="font-size:18px;font-weight:650">Microphone</div>'}
<div style="margin-top:10px;background:{BG};border:1px solid {LINE};border-radius:5px;padding:10px;display:grid;gap:4px">{lab('Signal path')}
{''.join(f'<div style="display:grid;grid-template-columns:1fr auto;gap:2px 8px;padding:7px 0;border-top:1px solid {LINE};font-size:12px"><div>{a}<div style="font-size:11px;color:{TX3}">{b}</div></div><div style="{MONO}">{c_} dB</div><div style="grid-column:1/-1;height:3px;background:{LINE2}"><div style="height:3px;width:{p}%;background:{ACC}"></div></div></div>' for a, b, c_, p in (('Input signal', 'Shure MV7', '−29.3', 50), ('Gate', 'Threshold −42 dB', '−29.3', 50), ('Equalizer', '6 bands, voice preset', '−30.1', 47), ('After fader', 'Microphone', '−35.1', 40), ('A1', 'Headphones, WASAPI', '−33.8', 42), ('B1', 'Stream, VB-CABLE', '−34.2', 41)))}</div>
<div style="margin-top:12px">{lab('Device')}<div style="margin-top:6px">{sel('Shure MV7', 380)}</div></div>
<div style="display:flex;gap:8px;margin-top:10px">{btn('Armed inputs', w=186)}{btn('Add track', w=186)}</div>
<div style="margin-top:14px">{lab('Bus assignment')}<div style="display:grid;grid-template-columns:repeat(4,1fr);gap:4px;margin-top:6px">{btn('A1', True)}{btn('B1', True)}{btn('A2')}{btn('B2')}</div></div>
<div style="margin-top:14px">{lab('Processing')}<div style="display:flex;justify-content:space-between;margin-top:8px">{knob_static(0.62, 44, WARN, 'GATE', '−42')}{knob_static(0.46, 44, WARN, 'COMP', '3:1')}{knob_static(0.55, 44, WARN, 'DENOISE', '55%')}{knob_static(0.30, 44, WARN, 'LIMIT', '−3')}</div></div>''')
    return make('SoundBar Console Pro', shell('Console', row + insp, '48000 Hz · 480 smp', 'Mic: 7 outputs armed'))

# ------------------------------------------------------------------ Equalizer
def peak(f, f0, g, q):
    return g * math.exp(-((math.log(f / f0)) ** 2) / (2 * (0.9 / q) ** 2))

def shelf(f, f0, g, low):
    x = math.log(f / f0) * 2.2
    s = 1 / (1 + math.exp(x if low else -x))
    return g * (s if low else s)

def equalizer():
    bands = [('lshelf', 80, -3.0, 0.7), ('peak', 250, -2.5, 1.1), ('peak', 800, 1.5, 1.0), ('peak', 2500, 4.0, 1.4), ('peak', 6000, -1.5, 1.2), ('hshelf', 12000, 3.0, 0.7)]
    W, H = 1290, 440
    fx = lambda f: (math.log(f / 20) / math.log(1000)) * W
    gy = lambda g: H / 2 - g * (H / 2 / 18)
    parts = []
    for f in (20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000):
        parts.append(f'<line x1="{fx(f):.0f}" y1="0" x2="{fx(f):.0f}" y2="{H}" stroke="#2a2824"/><text x="{fx(f):.0f}" y="{H + 18}" fill="#8e887e" font-size="11" text-anchor="middle" font-family="sans-serif">{f if f < 1000 else str(f // 1000) + "k"}</text>')
    for g in (-18, -12, -6, 0, 6, 12, 18):
        parts.append(f'<line x1="0" y1="{gy(g):.0f}" x2="{W}" y2="{gy(g):.0f}" stroke="{"#3e3b35" if g == 0 else "#2a2824"}"/><text x="-6" y="{gy(g) + 4:.0f}" fill="#8e887e" font-size="11" text-anchor="end" font-family="sans-serif">{g:+d}</text>')
    pts = []
    for i in range(0, 301):
        f = 20 * 1000 ** (i / 300)
        tot = 0
        for t, f0, g, q in bands:
            tot += shelf(f, f0, g, True) if t == 'lshelf' else (shelf(f, f0, g, False) if t == 'hshelf' else peak(f, f0, g, q))
        pts.append((fx(f), gy(tot)))
    d = 'M' + ' L'.join(f'{x:.1f} {y:.1f}' for x, y in pts)
    area = d + f' L{W} {gy(0):.0f} L0 {gy(0):.0f} Z'
    rnd = __import__('random').Random(5)
    spec = 'M0 %d ' % H + ' '.join('L%.0f %.0f' % (fx(20 * 1000 ** (i / 120)), H - (40 + 190 * math.exp(-((i - 38) / 34) ** 2) * (0.75 + 0.25 * rnd.random()) + 30 * rnd.random())) for i in range(121)) + ' L%d %d Z' % (W, H)
    def total(f):
        tt = 0
        for t, f0, g, q in bands:
            tt += shelf(f, f0, g, True) if t == 'lshelf' else (shelf(f, f0, g, False) if t == 'hshelf' else peak(f, f0, g, q))
        return tt
    handles = ''
    for n, (t, f0, g, q) in enumerate(bands):
        g = total(f0)
        handles += f'<circle cx="{fx(f0):.0f}" cy="{gy(g):.0f}" r="10" fill="{BAND[n]}" stroke="#0e0d0c" stroke-width="2"/><text x="{fx(f0):.0f}" y="{gy(g) + 4:.0f}" fill="#14110d" font-size="11" font-weight="700" text-anchor="middle" font-family="sans-serif">{n + 1}</text>'
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="-34 -10 {W + 50} {H + 34}" preserveAspectRatio="none">'
           f'<path d="{spec}" fill="#7fa7e8" opacity=".14"/>{"".join(parts)}<path d="{area}" fill="#e0b050" opacity=".12"/><path d="{d}" fill="none" stroke="#e0b050" stroke-width="2.5"/>{handles}</svg>')
    from urllib.parse import quote
    url = 'url(data:image/svg+xml,' + quote(svg, safe='/:=,;') + ')'
    plot = box(262, 56, 1322, 530, f'''<div style="display:flex;align-items:center;gap:10px;margin-bottom:10px"><span style="font-size:18px;font-weight:650">Microphone</span><span style="color:{TX3}">Six-band equalizer</span><span style="flex:1"></span>{lab('Preset')}{sel('Voice clarity', 190)}{btn('Reset')}<span style="display:flex;align-items:center;gap:8px;font-size:12px;color:{TX2}">Bypass {tog(False)}</span></div>
<div style="height:450px;background-image:{url};background-size:100% 100%;background-repeat:no-repeat"></div>''')
    lst = box(16, 56, 230, 530, f'''{lab('Strips')}<div style="margin-top:8px;display:grid;gap:2px">''' + ''.join(
        f'<div style="display:flex;align-items:center;gap:8px;padding:8px 10px;border-radius:3px;background:{RAISED if i == 0 else "transparent"};{"box-shadow:inset 3px 0 " + ACC if i == 0 else ""}"><span style="width:8px;height:8px;border-radius:50%;background:{c}"></span><span style="font-weight:{600 if i == 0 else 400}">{n}</span><span style="margin-left:auto;font-size:11px;color:{TX3}">{"on" if i in (0, 3, 6) else "off"}</span></div>'
        for i, (n, c) in enumerate([('Microphone', CHCOL[0]), ('Discord', CHCOL[1]), ('Spotify', CHCOL[2]), ('Game', CHCOL[3]), ('Browser', CHCOL[4]), ('A1', ACC), ('B1', ACC)])) + '</div>')
    names = {'lshelf': 'Low shelf', 'peak': 'Peak', 'hshelf': 'High shelf'}
    cards = ''
    for n, (t, f0, g, q) in enumerate(bands):
        fv = f'{f0 / 1000:g} kHz' if f0 >= 1000 else f'{f0} Hz'
        cards += (f'<div style="position:absolute;left:{262 + n * 222}px;top:600px;width:210px;height:366px;box-sizing:border-box;padding:12px;border:1px solid {LINE};border-radius:6px;background:{PANEL};border-top:3px solid {BAND[n]}">'
                  f'<div style="display:flex;align-items:center;gap:8px"><span style="width:20px;height:20px;border-radius:50%;background:{BAND[n]};color:#14110d;font-weight:700;font-size:11px;display:grid;place-items:center">{n + 1}</span><span style="font-weight:650">Band {n + 1}</span><span style="margin-left:auto">{tog(True)}</span></div>'
                  f'<div style="margin-top:12px">{lab("Type")}<div style="margin-top:4px">{sel(names[t], 184)}</div></div>'
                  f'<div style="display:flex;justify-content:space-between;margin-top:14px">{knob_static((math.log(f0 / 20) / math.log(1000)), 46, BAND[n], "FREQ", fv)}{knob_static(0.5 + g / 36, 46, BAND[n], "GAIN", f"{g:+.1f}")}{knob_static(min(1, q / 4), 46, BAND[n], "Q", f"{q:.1f}")}</div>'
                  f'<div style="margin-top:14px">{lab("Slope")}<div style="margin-top:4px">{seg(["12", "24", "36", "48"], "12")}</div></div></div>')
    return make('SoundBar Equalizer Pro', shell('Equalizer', lst + plot + cards, '48000 Hz · 480 smp', 'EQ: Microphone · live'))

# ------------------------------------------------------------------ Matrix (interactive)
def matrix():
    ins = ['Microphone', 'Discord', 'Spotify', 'Game', 'Browser', 'DJ Decks', 'System sounds']
    outs = ['A1 Headphones', 'A2 Speakers', 'B1 Stream', 'B2 Virtual mic', 'Record']
    markup = f'''<div style="position:relative;width:1600px;height:1000px;box-sizing:border-box;background:{BG};color:{TX};font-family:'IBM Plex Sans','Segoe UI',system-ui,sans-serif;font-size:13px;line-height:1.4;overflow:hidden">
  <div style="position:absolute;left:0;top:0;width:1600px;height:45px;box-sizing:border-box;display:flex;align-items:center;gap:16px;padding:0 12px;border-bottom:1px solid {LINE};background:{PANEL}">
    <div style="display:flex;align-items:center;gap:8px;font-size:14px;font-weight:600"><svg width="16" height="16" viewBox="0 0 16 16" aria-hidden="true"><rect x="1" y="8" width="3.5" height="7" fill="{TX}"/><rect x="6.2" y="2" width="3.5" height="13" fill="{TX}"/><rect x="11.5" y="6" width="3.5" height="9" fill="{TX}"/></svg>SoundBar</div>
    <div style="display:flex">{''.join('<span style="display:inline-flex;align-items:center;height:44px;padding:0 12px;box-sizing:border-box;border-top:2px solid %s;color:%s">%s</span>' % (ACC if t == 'Matrix' else 'transparent', TX if t == 'Matrix' else TX2, t) for t in TABS)}</div>
    <div style="margin-left:auto;{MONO};font-size:12px;color:{TX2}">48000 Hz · Engine running</div></div>
  <div style="position:absolute;left:16px;top:60px;width:1568px;display:flex;align-items:center;gap:12px"><h1 style="margin:0;font-size:21px;font-weight:650;letter-spacing:-.025em">Matrix</h1><span style="color:{TX3}">Click a crosspoint to send an input to an output.</span><span style="flex:1"></span>
    <div style="width:200px;height:28px;box-sizing:border-box;border:1px solid {LINE2};border-radius:2px;background:{BG};display:flex;align-items:center;padding:0 8px;color:{TX3};font-size:12px">Filter inputs</div><div style="width:200px;height:28px;box-sizing:border-box;border:1px solid {LINE2};border-radius:2px;background:{BG};display:flex;align-items:center;padding:0 8px;color:{TX3};font-size:12px">Filter outputs</div>
    <button style="height:28px;padding:0 10px;border:1px solid {LINE2};border-radius:3px;background:transparent;color:{TX2}">‹</button><button style="height:28px;padding:0 10px;border:1px solid {LINE2};border-radius:3px;background:transparent;color:{TX2}">›</button></div>
  <section style="position:absolute;left:16px;top:108px;width:1130px;height:{66 + 84 * len(ins)}px;box-sizing:border-box;border:1px solid {LINE};border-radius:6px;background:{PANEL};overflow:hidden">
    <div style="display:grid;grid-template-columns:230px repeat({len(outs)},1fr);height:64px;border-bottom:1px solid {LINE};align-items:end;padding-bottom:10px">
      <div style="padding-left:16px;font-size:11px;color:{TX3};letter-spacing:.08em;text-transform:uppercase">Input / Output</div>
      {''.join(f'<div style="text-align:center;font-weight:600;font-size:12px"><span style="display:block;width:8px;height:8px;border-radius:50%;margin:0 auto 6px;background:{ACC}"></span>{o}</div>' for o in outs)}</div>
    <sc-for list="{{{{rows}}}}" as="r" hint-placeholder-count="7">
      <div style="display:grid;grid-template-columns:230px repeat({len(outs)},1fr);height:84px;align-items:center;border-bottom:1px solid {LINE};background:{{{{r.bg}}}}">
        <div style="display:flex;align-items:center;gap:10px;padding-left:16px"><span style="width:8px;height:30px;border-radius:2px;background:{{{{r.color}}}}"></span><div><div style="font-weight:600">{{{{r.name}}}}</div><div style="font-size:11px;color:{TX3}">{{{{r.sub}}}}</div></div></div>
        <sc-for list="{{{{r.cells}}}}" as="c" hint-placeholder-count="5"><div style="display:grid;place-items:center"><button aria-label="{{{{c.label}}}}" aria-pressed="{{{{c.on}}}}" onClick="{{{{c.toggle}}}}" style="width:60px;height:44px;border-radius:4px;border:1px solid {{{{c.bd}}}};background:{{{{c.bg}}}};color:{{{{c.fg}}}};font-size:11px;font-weight:700">{{{{c.text}}}}</button></div></sc-for>
      </div>
    </sc-for></section>
  <section style="position:absolute;left:1162px;top:108px;width:422px;height:{66 + 84 * len(ins)}px;box-sizing:border-box;padding:16px;border:1px solid {LINE};border-radius:6px;background:{PANEL}">
    <div style="font-size:18px;font-weight:650">{{{{selName}}}}</div><div style="color:{TX3};margin-bottom:12px">{{{{selCount}}}} active sends</div>
    {lab('Level per output')}
    <sc-for list="{{{{sends}}}}" as="s" hint-placeholder-count="5"><div style="display:grid;grid-template-columns:130px 1fr 56px;gap:10px;align-items:center;margin-top:10px;font-size:12px;opacity:{{{{s.op}}}}"><span>{{{{s.name}}}}</span><div style="position:relative;height:18px;border:1px solid {LINE};border-radius:2px;background:{BG}"><div style="position:absolute;left:0;top:0;bottom:0;width:{{{{s.w}}}};background:rgba(127,167,232,.35)"></div></div><span style="{MONO};text-align:right">{{{{s.db}}}}</span></div></sc-for>
    <div style="margin-top:18px;display:flex;gap:8px"><button onClick="{{{{clearRow}}}}" style="height:28px;padding:0 12px;border:1px solid {LINE2};border-radius:3px;background:transparent;color:{TX};font-size:12px">Clear row</button><button onClick="{{{{allRow}}}}" style="height:28px;padding:0 12px;border:1px solid {LINE2};border-radius:3px;background:transparent;color:{TX};font-size:12px">Send to all</button></div>
  </section>
  <div style="position:absolute;left:0;top:975px;width:1600px;height:25px;box-sizing:border-box;display:flex;gap:16px;padding:4px 12px;border-top:1px solid {LINE};background:{PANEL};color:{TX3};{MONO};font-size:11px"><span>Matrix</span><span>{{{{total}}}} crosspoints active</span></div>
</div>'''
    script = '''const INS = %s, SUB = ['Shure MV7', 'Discord.exe', 'Night Drive', 'eurotrucks2.exe', 'firefox.exe', 'DJ Decks', 'Windows'];
const OUTS = %s, COL = %s;
const INIT = [[1,0,1,0,0],[1,0,0,0,0],[1,0,1,0,0],[1,0,0,0,0],[0,0,1,0,0],[1,0,1,0,1],[1,0,0,0,0]];
class Component extends DCLogic {
  ensure() { if (!this.state || !this.state.g) this.state = { g: INIT.map(r => r.slice()), sel: 0 }; }
  renderVals() {
    this.ensure(); const S = this.state;
    const rows = INS.map((name, i) => ({ name, sub: SUB[i], color: COL[i], bg: S.sel === i ? 'rgba(127,167,232,.08)' : 'transparent',
      cells: OUTS.map((o, j) => { const on = !!S.g[i][j]; return { on: on ? 'true' : 'false', label: name + ' to ' + o, text: on ? '0 dB' : '', bd: on ? '#7fa7e8' : '#3e3b35', bg: on ? 'rgba(127,167,232,.22)' : 'transparent', fg: on ? '#ece8e1' : '#8e887e',
        toggle: () => this.setState({ sel: i, g: S.g.map((r, a) => a === i ? r.map((v, b) => b === j ? (v ? 0 : 1) : v) : r) }) }; }) }));
    const cnt = S.g[S.sel].reduce((a, b) => a + b, 0);
    return { rows, selName: INS[S.sel], selCount: cnt, total: S.g.flat().reduce((a, b) => a + b, 0),
      sends: OUTS.map((o, j) => ({ name: o, w: S.g[S.sel][j] ? '78%%' : '0%%', db: S.g[S.sel][j] ? '0.0 dB' : '–', op: S.g[S.sel][j] ? '1' : '0.45' })),
      clearRow: () => this.setState({ g: S.g.map((r, a) => a === S.sel ? r.map(() => 0) : r) }), allRow: () => this.setState({ g: S.g.map((r, a) => a === S.sel ? r.map(() => 1) : r) }) };
  }
}''' % (json.dumps(ins), json.dumps(outs), json.dumps(CHCOL))
    return make('SoundBar Matrix Pro', markup, script)

# ------------------------------------------------------------------ Macros (interactive)
def macros():
    markup = f'''<div style="position:relative;width:1600px;height:1000px;box-sizing:border-box;background:{BG};color:{TX};font-family:'IBM Plex Sans','Segoe UI',system-ui,sans-serif;font-size:13px;line-height:1.4;overflow:hidden">
  <div style="position:absolute;left:0;top:0;width:1600px;height:45px;box-sizing:border-box;display:flex;align-items:center;gap:16px;padding:0 12px;border-bottom:1px solid {LINE};background:{PANEL}">
    <div style="display:flex;align-items:center;gap:8px;font-size:14px;font-weight:600"><svg width="16" height="16" viewBox="0 0 16 16" aria-hidden="true"><rect x="1" y="8" width="3.5" height="7" fill="{TX}"/><rect x="6.2" y="2" width="3.5" height="13" fill="{TX}"/><rect x="11.5" y="6" width="3.5" height="9" fill="{TX}"/></svg>SoundBar</div>
    <div style="display:flex">{''.join('<span style="display:inline-flex;align-items:center;height:44px;padding:0 12px;box-sizing:border-box;border-top:2px solid %s;color:%s">%s</span>' % (ACC if t == 'Macros' else 'transparent', TX if t == 'Macros' else TX2, t) for t in TABS)}</div>
    <div style="margin-left:auto;{MONO};font-size:12px;color:{TX2}">48000 Hz · Engine running</div></div>
  <div style="position:absolute;left:16px;top:60px;width:1568px;display:flex;align-items:center;gap:12px"><h1 style="margin:0;font-size:21px;font-weight:650;letter-spacing:-.025em">Macros</h1><span style="color:{TX3}">Buttons run scripts. Hotkeys work in every program.</span><span style="flex:1"></span>
    <button style="height:28px;padding:0 12px;border:1px solid {ACC};border-radius:3px;background:{ACC};color:#0e1014;font-size:12px;font-weight:600">Edit</button><button style="height:28px;padding:0 12px;border:1px solid {LINE2};border-radius:3px;background:transparent;color:{TX};font-size:12px">Add button</button></div>
  <div style="position:absolute;left:16px;top:108px;width:1090px;display:grid;grid-template-columns:repeat(4,1fr);gap:14px">
    <sc-for list="{{{{btns}}}}" as="b" hint-placeholder-count="8"><button onClick="{{{{b.pick}}}}" style="position:relative;height:210px;box-sizing:border-box;padding:16px;text-align:left;border-radius:8px;border:2px solid {{{{b.bd}}}};background:{{{{b.bg}}}};color:{{{{b.fg}}}};display:flex;flex-direction:column;justify-content:space-between">
      <span style="display:flex;justify-content:space-between;align-items:center"><span style="width:12px;height:12px;border-radius:50%;background:{{{{b.color}}}};box-shadow:0 0 0 2px rgba(0,0,0,.35)"></span><span style="{MONO};font-size:11px;padding:2px 6px;border-radius:3px;border:1px solid {{{{b.chipBd}}}}">{{{{b.key}}}}</span></span>
      <span><span style="display:block;font-size:17px;font-weight:650">{{{{b.label}}}}</span><span style="display:block;font-size:11px;margin-top:2px;opacity:.75">{{{{b.mode}}}} · {{{{b.state}}}}</span></span></button></sc-for></div>
  <section style="position:absolute;left:1122px;top:108px;width:462px;height:700px;box-sizing:border-box;padding:16px;border:1px solid {LINE};border-radius:6px;background:{PANEL};display:flex;flex-direction:column;gap:12px">
    <div style="font-size:18px;font-weight:650">{{{{selLabel}}}}</div>
    <div>{lab('Label')}<div style="margin-top:4px;height:28px;box-sizing:border-box;border:1px solid {LINE2};border-radius:2px;background:{BG};display:flex;align-items:center;padding:0 8px">{{{{selLabel}}}}</div></div>
    <div>{lab('Color')}<div style="display:flex;gap:8px;margin-top:6px">{''.join(f'<span style="width:24px;height:24px;border-radius:50%;background:{c};box-shadow:0 0 0 2px {BG}"></span>' for c in CHCOL)}</div></div>
    <div style="display:flex;gap:12px"><div style="flex:1">{lab('Hotkey')}<div style="margin-top:4px;height:28px;box-sizing:border-box;border:1px solid {LINE2};border-radius:2px;background:{BG};display:flex;align-items:center;padding:0 8px;{MONO};font-size:12px">{{{{selKey}}}}</div><div style="font-size:11px;color:{TX3};margin-top:3px">Click and press keys</div></div>
      <div>{lab('Mode')}<div style="margin-top:4px">{seg(['Toggle', 'Push'], 'Toggle')}</div></div></div>
    <div>{lab('Script when pressed / on')}<div style="margin-top:4px;height:84px;box-sizing:border-box;border:1px solid {LINE2};border-radius:2px;background:{BG};padding:8px;{MONO};font-size:12px;color:{TX2}">{{{{selOn}}}}</div></div>
    <div>{lab('Script when released / off')}<div style="margin-top:4px;height:84px;box-sizing:border-box;border:1px solid {LINE2};border-radius:2px;background:{BG};padding:8px;{MONO};font-size:12px;color:{TX2}">{{{{selOff}}}}</div></div>
    <div style="font-size:11px;color:{TX3}">Scripts use the remote syntax, e.g. Strip(0).Mute = 1; Bus(0).Gain += 3.</div>
    <div style="margin-top:auto;display:flex;gap:8px"><button style="height:28px;padding:0 12px;border:1px solid {LINE2};border-radius:3px;background:transparent;color:{TX};font-size:12px">Duplicate</button><button style="height:28px;padding:0 12px;border:1px solid {CLIP};border-radius:3px;background:transparent;color:{CLIP};font-size:12px">Delete</button></div>
  </section>
  <div style="position:absolute;left:0;top:975px;width:1600px;height:25px;box-sizing:border-box;display:flex;gap:16px;padding:4px 12px;border-top:1px solid {LINE};background:{PANEL};color:{TX3};{MONO};font-size:11px"><span>Macros</span><span>{{{{activeCount}}}} active</span></div>
</div>'''
    script = '''const M = [
 { label: 'Mute mic', key: 'F9', mode: 'Toggle', color: '#e5674f', on: 'Strip(0).Mute = 1', off: 'Strip(0).Mute = 0' },
 { label: 'Game mode', key: 'Ctrl+1', mode: 'Toggle', color: '#e0b050', on: 'Strip(3).Gain = 0; Strip(4).Mute = 1', off: 'Strip(4).Mute = 0' },
 { label: 'Stream scene', key: 'Ctrl+2', mode: 'Toggle', color: '#7fa7e8', on: 'Bus(1).Gain = 0; Strip(5).Gain -= 6', off: 'Bus(1).Gain = -6' },
 { label: 'Push to talk', key: 'Mouse 4', mode: 'Push', color: '#5cc08a', on: 'Strip(0).Mute = 0', off: 'Strip(0).Mute = 1' },
 { label: 'Night volume', key: 'Ctrl+N', mode: 'Toggle', color: '#9a86d8', on: 'Bus(0).Gain = -18', off: 'Bus(0).Gain = 0' },
 { label: 'Music duck', key: 'F10', mode: 'Push', color: '#4fb8c4', on: 'Strip(2).Gain -= 12', off: 'Strip(2).Gain += 12' },
 { label: 'DJ on air', key: 'Ctrl+D', mode: 'Toggle', color: '#c77fa8', on: 'Strip(5).Mute = 0; Bus(1).Mute = 0', off: 'Strip(5).Mute = 1' },
 { label: 'Cough', key: 'F8', mode: 'Push', color: '#e0875f', on: 'Strip(0).Mute = 1', off: 'Strip(0).Mute = 0' },
 { label: 'Record on/off', key: 'Ctrl+R', mode: 'Toggle', color: '#e5674f', on: 'Recorder.Record = 1', off: 'Recorder.Record = 0' },
 { label: 'Reset EQ', key: 'Ctrl+E', mode: 'Push', color: '#7fa7e8', on: 'Strip(0).EQ.Band(2).Gain = 0', off: '' },
 { label: 'Panic mute', key: 'Esc', mode: 'Push', color: '#e0875f', on: 'Bus(0).Mute = 1; Bus(1).Mute = 1', off: 'Bus(0).Mute = 0; Bus(1).Mute = 0' }];
class Component extends DCLogic {
  ensure() { if (!this.state || !this.state.on) this.state = { on: [true, false, false, false, false, false, true, false, false, false, false, false], sel: 0 }; }
  renderVals() {
    this.ensure(); const S = this.state;
    return { btns: M.map((m, i) => ({ label: m.label, key: m.key, mode: m.mode, color: m.color, state: S.on[i] ? 'on' : 'off',
        bg: S.on[i] ? m.color : '#161513', fg: S.on[i] ? '#14110d' : '#ece8e1', bd: S.sel === i ? '#ece8e1' : (S.on[i] ? m.color : '#2a2824'), chipBd: S.on[i] ? 'rgba(20,17,13,.5)' : '#3e3b35',
        pick: () => this.setState({ sel: i, on: S.on.map((v, k) => k === i ? !v : v) }) })),
      selLabel: M[S.sel].label, selKey: M[S.sel].key, selOn: M[S.sel].on, selOff: M[S.sel].off, activeCount: S.on.filter(Boolean).length };
  }
}'''
    return make('SoundBar Macros Pro', markup, script)

# ------------------------------------------------------------------ Apps
def apps():
    items = [('DJ Decks', 'SoundBar', '1.4.0', 'Installed', 'DJ tab with two decks, mixer, FX and library'), ('Equalizer', 'SoundBar', '2.1.0', 'Built in', 'Six-band EQ for inputs and buses'),
             ('Soundboard', 'SoundBar', '1.2.3', 'Update', 'Trigger sounds with hotkeys'), ('Now Playing', 'SoundBar', '1.0.2', 'Built in', 'Show the current track in the console'),
             ('Voice Changer', 'Community', '0.9.1', 'Not installed', 'Pitch and formant effects for inputs'), ('OBS Bridge', 'Community', '1.1.0', 'Update', 'Switch scenes with macros'),
             ('Loudness Meter', 'SoundBar', '1.3.0', 'Installed', 'EBU R128 meter for the master bus'), ('Room Reverb', 'Community', '0.4.2', 'Not installed', 'Convolution reverb with impulse responses')]
    chipc = {'Installed': OK, 'Built in': TX3, 'Update': WARN, 'Not installed': TX3}
    rows = ''
    for i, (n, p, v, s, d) in enumerate(items):
        rows += (f'<div style="display:grid;grid-template-columns:44px 1fr 110px 120px;gap:12px;align-items:center;padding:10px 12px;border-bottom:1px solid {LINE};background:{RAISED if i == 0 else "transparent"};{"box-shadow:inset 3px 0 " + ACC if i == 0 else ""}">'
                 f'<span style="width:40px;height:40px;border-radius:6px;background:{BG};border:1px solid {LINE};display:grid;place-items:center;color:{CHCOL[i % 7]};font-weight:700">{n[0]}</span>'
                 f'<div><div style="font-weight:600">{n}</div><div style="font-size:11px;color:{TX3}">{d}</div></div><span style="{MONO};font-size:12px;color:{TX2}">{v}</span>'
                 f'<span style="font-size:12px;color:{chipc[s]};font-weight:600">{s}</span></div>')
    left = box(16, 108, 900, 860, f'''<div style="display:flex;align-items:center;gap:10px;margin-bottom:12px"><div style="width:260px;height:28px;box-sizing:border-box;border:1px solid {LINE2};border-radius:2px;background:{BG};display:flex;align-items:center;padding:0 8px;color:{TX3};font-size:12px">Name, feature or ID</div>{seg(['All', 'Built in', 'Updates 2'], 'All')}<span style="flex:1"></span><span style="font-size:11px;color:{TX3}">Sort</span>{sel('Status', 130)}</div>
<div style="border:1px solid {LINE};border-radius:5px;overflow:hidden">{rows}</div>''', 14)
    right = box(932, 108, 652, 860, f'''<div style="display:flex;align-items:center;gap:12px"><span style="width:56px;height:56px;border-radius:8px;background:{BG};border:1px solid {LINE};display:grid;place-items:center;color:{CHCOL[0]};font-weight:700;font-size:22px">D</span><div><div style="font-size:20px;font-weight:650">DJ Decks</div><div style="color:{TX3}">Version 1.4.0 · Installed</div></div><span style="flex:1"></span>{btn('Remove')}</div>
<div style="margin-top:16px">{seg(['Overview', 'Features', 'Permissions', 'Changes', 'Settings'], 'Overview')}</div>
<div style="margin-top:16px;color:{TX2}">Two decks with scrolling waveforms, a mixer with EQ and filter per channel, two effect units, hot cues, loops and a track library. The mix passes through the DJ track in the console.</div>
<div style="margin-top:16px;display:grid;grid-template-columns:150px 1fr;gap:10px 12px;font-size:12px">{''.join(f'<span style="color:{TX3}">{a}</span><span>{b}</span>' for a, b in (('Publisher', 'SoundBar'), ('Version', '1.4.0'), ('Size', '1.2 MB'), ('Source', 'Official catalog'), ('Verification', '<span style="color:' + OK + '">Signed</span> · technically enforced'), ('Needs', 'SoundBar 2.6 or later'), ('Categories', 'Performance, Creative')))}</div>
<div style="margin-top:20px">{lab('Permissions')}<div style="margin-top:8px;display:grid;gap:6px;font-size:12px">{''.join(f'<div style="display:flex;align-items:center;gap:10px;padding:8px 10px;border:1px solid {LINE};border-radius:4px;background:{BG}"><span style="color:{OK}">●</span>{t}</div>' for t in ('Adds a track to the console', 'Adds the DJ tab', 'Plays audio into the mixer', 'Reads audio files you choose'))}</div></div>
<div style="margin-top:20px;display:flex;align-items:center;gap:10px;font-size:12px;color:{TX2}">{tog(True)} Keep settings when removing</div>''', 18)
    head = f'<div style="position:absolute;left:16px;top:60px;display:flex;align-items:baseline;gap:12px"><h1 style="margin:0;font-size:21px;font-weight:650;letter-spacing:-.025em">Apps</h1><span style="color:{TX3}">Official catalog</span></div>'
    return make('SoundBar Apps Pro', shell('Apps', head + left + right, 'Apps', '2 updates available'))

# ------------------------------------------------------------------ Reference
def reference():
    cats = ['Strip', 'Bus', 'Equalizer', 'Gate and compressor', 'Recorder', 'Macros', 'Command', 'Option']
    ent = [('Strip(i).Gain', 'float', '−60 … +12', 'Fader gain of an input in dB.'), ('Strip(i).Mute', 'bool', '0 | 1', 'Mutes the input.'), ('Strip(i).Solo', 'bool', '0 | 1', 'Solo, the others are silenced.'),
           ('Strip(i).Pan', 'float', '−1 … +1', 'Stereo position.'), ('Strip(i).Bus(j)', 'bool', '0 | 1', 'Sends the input to bus j.'), ('Strip(i).EQ.Band(b).Gain', 'float', '−36 … +18', 'Gain of one equalizer band in dB.'),
           ('Strip(i).EQ.Band(b).Freq', 'float', '20 … 20000', 'Center frequency in Hz.'), ('Strip(i).Gate.Threshold', 'float', '−80 … 0', 'Gate threshold in dB.'), ('Strip(i).Comp.Ratio', 'float', '1 … 20', 'Compressor ratio.')]
    rows = ''.join(f'<div style="display:grid;grid-template-columns:300px 80px 140px 1fr;gap:12px;align-items:center;padding:10px 12px;border-bottom:1px solid {LINE};background:{RAISED if i == 5 else "transparent"}"><span style="{MONO};font-size:12px;color:{ACC}">{a}</span><span style="{MONO};font-size:11px;color:{TX3}">{b}</span><span style="{MONO};font-size:12px">{c}</span><span style="color:{TX2}">{d}</span></div>' for i, (a, b, c, d) in enumerate(ent))
    left = box(16, 108, 260, 860, f'''<div style="height:28px;box-sizing:border-box;border:1px solid {LINE2};border-radius:2px;background:{BG};display:flex;align-items:center;padding:0 8px;color:{TX3};font-size:12px;margin-bottom:12px">Search the reference</div>
''' + ''.join(f'<div style="padding:7px 10px;border-radius:3px;background:{RAISED if i == 0 else "transparent"};{"box-shadow:inset 3px 0 " + ACC if i == 0 else ""};font-weight:{600 if i == 0 else 400}">{c}</div>' for i, c in enumerate(cats)), 12)
    right = box(292, 108, 1292, 860, f'''<div style="font-size:18px;font-weight:650">Strip</div><div style="color:{TX3};margin-bottom:12px">Parameters of the input strips. Use them in macros, MIDI bindings and the web remote.</div>
<div style="display:grid;grid-template-columns:300px 80px 140px 1fr;gap:12px;padding:6px 12px;font-size:11px;color:{TX3};letter-spacing:.08em;text-transform:uppercase;border-bottom:1px solid {LINE}"><span>Parameter</span><span>Type</span><span>Range</span><span>Description</span></div>
<div>{rows}</div>
<div style="margin-top:20px;border:1px solid {LINE};border-radius:5px;background:{BG};padding:14px">{lab('Example')}<div style="{MONO};font-size:12px;color:{TX2};margin-top:8px;line-height:1.8">Strip(0).Mute = 1<br>Strip(3).EQ.Band(2).Gain += 3<br>Bus(0).Gain = -12</div></div>''', 16)
    head = f'<div style="position:absolute;left:16px;top:60px;display:flex;align-items:baseline;gap:12px"><h1 style="margin:0;font-size:21px;font-weight:650;letter-spacing:-.025em">Reference</h1><span style="color:{TX3}">Remote syntax</span></div>'
    return make('SoundBar Reference Pro', shell('Reference', head + left + right, 'Reference', '9 entries'))

# ------------------------------------------------------------------ Settings
def settings():
    nav = ['General', 'Appearance', 'Devices', 'Audio engine', 'Recorder', 'Network', 'MIDI', 'Web remote', 'MQTT', 'Advanced']
    navh = ''.join(f'<div style="padding:8px 12px;border-radius:3px;background:{RAISED if i == 1 else "transparent"};{"box-shadow:inset 3px 0 " + ACC if i == 1 else ""};font-weight:{600 if i == 1 else 400};color:{TX if i == 1 else TX2}">{n}</div>' for i, n in enumerate(nav))
    def row(a, hint, ctrl):
        return f'<div style="display:grid;grid-template-columns:1fr auto;gap:20px;align-items:center;padding:14px 0;border-bottom:1px solid {LINE}"><div><div style="font-weight:600">{a}</div><div style="font-size:12px;color:{TX3};margin-top:2px;max-width:560px">{hint}</div></div>{ctrl}</div>'
    sw = ''.join(f'<span style="width:26px;height:26px;border-radius:50%;background:{c};box-shadow:0 0 0 2px {BG}{", 0 0 0 4px " + TX if c == ACC else ""}"></span>' for c in (ACC, '#e0b050', '#5cc08a', '#e5674f', '#c77fa8', '#9a86d8'))
    scale = f'<div style="display:flex;align-items:center;gap:10px"><div style="position:relative;width:200px;height:3px;background:{LINE2}"><div style="position:absolute;left:0;top:0;bottom:0;width:30%;background:{ACC}"></div><div style="position:absolute;left:30%;top:-6px;width:14px;height:14px;margin-left:-7px;border-radius:50%;background:{TX}"></div></div><span style="{MONO};font-size:12px">110%</span></div>'
    content = box(262, 108, 1322, 860, f'''<div style="font-size:18px;font-weight:650;margin-bottom:4px">Appearance</div>
{row('Language', 'Uses the system language by default.', sel('System language', 220))}
{row('Theme', 'Dark is the default. Follow the system to switch with Windows.', seg(['System', 'Dark', 'Light'], 'Dark'))}
{row('Accent color', 'Used for selections, active buttons and meters.', f'<div style="display:flex;gap:10px">{sw}</div>')}
{row('Scaling', 'Make the interface larger or smaller.', scale)}
{row('Master clock', 'Source for the sample rate of the whole engine.', sel('A1 Headphones, WASAPI', 220))}
<div style="font-size:18px;font-weight:650;margin:26px 0 4px">Audio engine</div>
{row('Sample rate', 'Changes apply after a restart of the engine.', seg(['44100', '48000', '96000'], '48000'))}
{row('Buffer size', 'Smaller buffers lower the latency and raise the CPU load.', seg(['128', '240', '480', '960'], '480'))}
{row('Virtual microphone', 'VB-CABLE is installed. B2 is available as a microphone in other programs.', f'<span style="display:flex;align-items:center;gap:8px;font-size:12px;color:{OK}">● Ready {tog(True)}</span>')}
{row('Network (VBAN)', 'Send and receive audio to other PCs on the local network.', tog(False))}''', 22)
    sidebar = box(16, 108, 230, 860, f'<div style="height:28px;box-sizing:border-box;border:1px solid {LINE2};border-radius:2px;background:{BG};display:flex;align-items:center;padding:0 8px;color:{TX3};font-size:12px;margin-bottom:10px">Search settings</div>' + navh, 12)
    head = f'<div style="position:absolute;left:16px;top:60px"><h1 style="margin:0;font-size:21px;font-weight:650;letter-spacing:-.025em">Settings</h1></div>'
    return make('SoundBar Settings Pro', shell('Settings', head + sidebar + content, 'Settings', 'Restart needed for engine changes'))

if __name__ == '__main__':
    for name, fn in (('Pro_Console', console), ('Pro_Equalizer', equalizer), ('Pro_Matrix', matrix), ('Pro_Macros', macros), ('Pro_Apps', apps), ('Pro_Reference', reference), ('Pro_Settings', settings)):
        open(os.path.join(OUT, name + '.dc.html'), 'w').write(fn())
        print(name)
