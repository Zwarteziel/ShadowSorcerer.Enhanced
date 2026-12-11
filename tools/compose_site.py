# "Halls of Shadow" - site theme of Shadow Sorcerer Enhanced (music=opl3).
# Own composition, GPL-3.0-or-later. A minor (phrygian colour), 4/4, 60 bpm, loops.
# python3 tools/compose_site.py out.mid  (needs mido); then put the bytes in src/opl3_theme.inc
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


FLUTE, EHORN, PAD, BASS, HARP, BRASS, TIMP, TAIKO, VOICE, DR = 0, 1, 2, 3, 4, 5, 6, 7, 8, 9
for ch, p in [(FLUTE,73),(EHORN,83),(PAD,49),(BASS,56),(HARP,58),(BRASS,26),(TIMP,112),(TAIKO,117),(VOICE,53)]: prog(ch, p)
for ch, v, pan in [(FLUTE,100,50),(EHORN,95,78),(PAD,70,64),(BASS,100,64),(HARP,75,96),(BRASS,80,40),(TIMP,95,64),(TAIKO,90,64),(VOICE,85,64),(DR,70,64)]:
    cc(ch, 0, 7, v); cc(ch, 0, 10, pan)

CH = {'Am':['C4','E4','A4'],'Bb':['D4','F4','Bb4'],'F':['C4','F4','A4'],'Dm':['D4','F4','A4'],
      'E':['B3','E4','G#4'],'Esus':['B3','E4','A4'],'Gm':['D4','G4','Bb4'],'C':['C4','E4','G4']}
ROOT = {'Am':'A1','Bb':'Bb1','F':'F1','Dm':'D2','E':'E1','Esus':'E1','Gm':'G1','C':'C2'}
form = [
 ('A', 'Am Bb Am Bb Am Bb Esus E'),
 ('B', 'Am F Dm E Am F Bb E'),
 ('C', 'Dm Bb Gm Am Dm Bb F E'),
 ('D', 'Am F Bb E Am Bb Esus E'),
]
bar = 0
for sec, chords in form:
    for i, c in enumerate(chords.split()):
        t = bar * 4
        pv = {'A':45,'B':55,'C':60,'D':68}[sec]
        # pad: in A only an open fifth on A with the half step above
        if sec == 'A':
            for q in (['A2','E3'] if c != 'Bb' else ['Bb2','F3']): note(PAD, n(q), t, 4, 48)
        else:
            for q in CH[c]: note(PAD, n(q) - 12, t, 4, pv)
        # bass: long pedal notes
        note(BASS, n(ROOT[c]) + (12 if n(ROOT[c]) < 30 else 0), t, 4, pv + 20)
        # heartbeat: taiko + low tom, beats 1 and 1-and (soft), every bar in A and D, every other bar elsewhere
        if sec in 'AD' or i % 2 == 0:
            note(TAIKO, n('C3'), t, 1, 70 + (sec == 'D') * 20)
            note(TAIKO, n('C3'), t + 0.75, 1, 50 + (sec == 'D') * 15)
        # timpani swell at the end of each section
        if i == 7:
            for j in range(16): note(TIMP, n('E2'), t + j * .25, .25, 30 + j * 4)
        # harp: slow broken chord, rising, in B and C
        if sec in 'BC':
            arp = [n(q) - 12 for q in CH[c]] + [n(CH[c][0])]
            for k, p in enumerate(arp): note(HARP, p, t + k * .75, 1.5, 55)
        # dark voice pad in C and D
        if sec in 'CD':
            note(VOICE, n(CH[c][1]) - 12, t, 4, 70)
        # low brass swells in D, held whole bars
        if sec == 'D':
            for q in CH[c][:2]: note(BRASS, n(q) - 12, t, 4, 60 + (i % 4) * 8)
        bar += 1

# melodies: sparse, with breaths
line(FLUTE, 2*4, 'r:2 E5:1 F5:1 E5:3 r:1 r:2 A4:1 C5:1 B4:2 Bb4:2 A4:4 r:4 '
                'r:2 G#4:1 A4:1 B4:4', 82, -1)
line(FLUTE, 8*4, 'A4:1.5 C5:.5 E5:2 F5:1 E5:1 C5:2 D5:1.5 C5:.5 A4:2 B4:2 G#4:2 '
                'A4:1.5 C5:.5 E5:2 A5:2 G5:1 F5:1 F5:1.5 E5:.5 D5:2 E5:4', 88, -1)
line(EHORN, 16*4, 'F4:2 E4:1 D4:1 D4:3 r:1 Bb3:2 A3:1 G3:1 A3:4 '
                'F4:2 G4:1 A4:1 Bb4:3 A4:1 A4:2 G4:1 F4:1 E4:4', 88)
line(FLUTE, 24*4, 'E5:2 C5:1 A4:1 F5:3 E5:1 D5:2 C5:1 Bb4:1 B4:4 '
                'C5:1.5 B4:.5 A4:2 Bb4:3 A4:1 G#4:4 r:4', 85, -1)
cc(15, 32 * 4, 110, 0)

mid = mido.MidiFile(type=0, ticks_per_beat=TPB); tr = mido.MidiTrack(); mid.tracks.append(tr)
tr.append(mido.MetaMessage('set_tempo', tempo=mido.bpm2tempo(60)))
events.sort(key=lambda e: (e[0], e[1])); last = 0
for t, _, m in events: tr.append(m.copy(time=t - last)); last = t
mido.MidiFile.save(mid, sys.argv[1])
print('length %.1fs' % mid.length)
