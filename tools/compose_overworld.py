# "Shadow over the Lands" - overland theme of Shadow Sorcerer Enhanced (music=opl3).
# Own composition, GPL-3.0-or-later. D minor, 4/4, 76 bpm, loops.
# python3 tools/compose_overworld.py out.mid  (needs mido); then put the bytes in src/opl3_theme.inc
import mido, sys
TPB = 480
NOTE = {'C':0,'D':2,'E':4,'F':5,'G':7,'A':9,'B':11}
def n(s):
    s = s.strip(); acc = 0; name = s[0]; i = 1
    while i < len(s) and s[i] in '#b': acc += 1 if s[i] == '#' else -1; i += 1
    return 12 * (int(s[i:]) + 1) + NOTE[name] + acc
events = []  # (tick, order, msg)
def note(ch, pitch, start, dur, vel):
    t0 = int(start * TPB); t1 = int((start + dur) * TPB) - 8
    events.append((t0, 1, mido.Message('note_on', channel=ch, note=pitch, velocity=vel)))
    events.append((t1, 0, mido.Message('note_off', channel=ch, note=pitch, velocity=0)))
def line(ch, start, text, vel, oct_shift=0):
    """text: 'D5:1.5 A4:.5 r:1 ...' durations in beats"""
    t = start
    for tok in text.split():
        p, d = tok.split(':'); d = float(d)
        if p != 'r':
            for q in p.split('+'): note(ch, n(q) + 12 * oct_shift, t, d, vel)
        t += d
    return t
def cc(ch, t, c, v): events.append((int(t * TPB), 0, mido.Message('control_change', channel=ch, control=c, value=v)))
def prog(ch, p): events.append((0, 0, mido.Message('program_change', channel=ch, program=p)))

HORN, STRMEL, PAD, BASS, HARP, BRASS, TIMP, TAIKO, DREAM, DR = 0, 1, 2, 3, 4, 5, 6, 7, 8, 9
for ch, p in [(HORN,93),(STRMEL,48),(PAD,49),(BASS,56),(HARP,58),(BRASS,26),(TIMP,112),(TAIKO,117),(DREAM,73)]: prog(ch, p)
for ch, v, pan in [(HORN,110,54),(STRMEL,100,74),(PAD,80,64),(BASS,105,64),(HARP,85,96),(BRASS,90,40),(TIMP,110,64),(TAIKO,100,64),(DREAM,112,64),(DR,90,64)]:
    cc(ch, 0, 7, v); cc(ch, 0, 10, pan)

CH = {'Dm':['D4','F4','A4'],'Bb':['D4','F4','Bb4'],'Gm':['D4','G4','Bb4'],'A':['C#4','E4','A4'],
      'F':['C4','F4','A4'],'C':['C4','E4','G4'],'Asus':['D4','E4','A4']}
ROOT = {'Dm':'D2','Bb':'Bb1','Gm':'G1','A':'A1','F':'F2','C':'C2','Asus':'A1'}
form = [  # (section, chords per bar)
 ('A', 'Dm Dm Bb Bb Gm Gm A A'),
 ('B', 'Dm Bb Gm A Dm F C A'),
 ('C', 'Bb C Dm Dm Gm Bb A Asus'),
 ('D', 'Dm C Bb A Gm A Dm A'),
]
bar = 0
for sec, chords in form:
    for i, c in enumerate(chords.split()):
        t = bar * 4
        pv = {'A':55,'B':70,'C':72,'D':88}[sec]
        if sec != 'A' or i >= 2:
            for q in CH[c]: note(PAD, n(q), t, 4, pv)
        else:   # opening: open fifth only, dark
            for q in ['D3','A3']: note(PAD, n(q), t, 4, 50)
        # bass
        if sec in 'BD':
            note(BASS, n(ROOT[c]), t, 2, pv + 15); note(BASS, n(ROOT[c]), t + 2, 1.5, pv + 5)
            note(BASS, n(ROOT[c]) + 7 if c != 'Bb' else n(ROOT[c]) + 12, t + 3.5, .5, pv)
        else:
            note(BASS, n(ROOT[c]), t, 4, pv + 10)
        # timpani: D or A
        tp = n('D2') if c in ('Dm','Bb','Gm','F') else n('A1')
        if sec in 'AD': note(TIMP, tp, t, 1, 100 if sec == 'D' else 80)
        if sec == 'B' and i % 2 == 0: note(TIMP, tp, t, 1, 70)
        # harp arpeggios in C
        if sec == 'C':
            arp = [n(q) for q in CH[c]] ; arp = [arp[0]-12, arp[1]-12, arp[2]-12, arp[0], arp[1], arp[2], arp[1], arp[0]]
            for k, p in enumerate(arp): note(HARP, p, t + k * .5, .5, 60 + (k == 0) * 15)
        # brass chords in D, on 1 and the "and" of 2
        if sec == 'D':
            for q in CH[c]:
                note(BRASS, n(q) - 12, t, 1.5, 90); note(BRASS, n(q) - 12, t + 1.5, 2.5, 80)
            if i % 2 == 0: note(TAIKO, n('C3'), t, 1, 110)
        # field drum
        if sec == 'D' or (sec == 'B' and i >= 4):
            for k, (o, v) in enumerate([(0,90),(1.5,60),(1.75,55),(2,80),(3,60),(3.5,70),(3.75,65)]):
                note(DR, 38, t + o, .25, v - (0 if sec == 'D' else 20))
        bar += 1

# timpani rolls into B and at the loop point
def roll(t, beats, v0, v1, pitch):
    k = int(beats * 4)
    for j in range(k): note(TIMP, pitch, t + j * .25, .25, int(v0 + (v1 - v0) * j / k))
roll(7 * 4, 4, 40, 100, n('A1'))
roll(31 * 4 + 2, 2, 50, 105, n('A1'))

# melody
line(HORN, 2*4, 'D4:1.5 A4:.5 A4:1 G4:.5 F4:.5 E4:1 F4:1 D4:2 '
              'D4:1.5 A4:.5 Bb4:1 A4:.5 G4:.5 A4:3 r:1', 78)
line(HORN, 8*4, 'D5:1.5 A4:.5 D5:1 E5:1 F5:2 E5:1 D5:1 D5:1.5 C5:.5 Bb4:1 G4:1 A4:3 r:1 '
              'D5:1.5 A4:.5 D5:1 F5:1 A5:2 G5:1 F5:1 E5:1.5 D5:.5 C5:1 E5:1 E5:1 C#5:1 A4:2', 92, -1)
line(DREAM, 16*4, 'F5:1 D5:1 Bb4:1 D5:1 E5:1 G5:1 E5:1 C5:1 F5:3 E5:.5 D5:.5 A5:4 '
                 'G5:1.5 F5:.5 D5:1 Bb4:1 D5:1.5 F5:.5 Bb5:2 A5:2 G5:1 F5:1 E5:4', 100, -1)
line(HORN, 24*4, 'D5:1.5 A4:.5 D5:1 E5:1 F5:1.5 E5:.5 G5:2 F5:1 D5:1 Bb4:1 D5:1 C#5:2 E5:2 '
               'G5:1.5 F5:.5 E5:1 D5:1 E5:2 C#5:1 A4:1 D5:4 A4:2 r:2', 105, -1)
line(STRMEL, 24*4, 'D5:1.5 A4:.5 D5:1 E5:1 F5:1.5 E5:.5 G5:2 F5:1 D5:1 Bb4:1 D5:1 C#5:2 E5:2 '
                 'G5:1.5 F5:.5 E5:1 D5:1 E5:2 C#5:1 A4:1 D5:4 A4:2 r:2', 80)
# loop marker at the end of bar 32
cc(15, 32 * 4, 110, 0)

mid = mido.MidiFile(type=0, ticks_per_beat=TPB); tr = mido.MidiTrack(); mid.tracks.append(tr)
tr.append(mido.MetaMessage('set_tempo', tempo=mido.bpm2tempo(76)))
events.sort(key=lambda e: (e[0], e[1])); last = 0
for t, _, m in events: tr.append(m.copy(time=t - last)); last = t
mido.MidiFile.save(mid, sys.argv[1])
print('length %.1fs' % mid.length)
