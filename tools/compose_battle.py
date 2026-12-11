# "Steel and Sorcery" - battle theme of Shadow Sorcerer Enhanced (music=opl3).
# Own composition, GPL-3.0-or-later. C minor, 4/4, 138 bpm, loops.
# python3 tools/compose_battle.py out.mid  (needs mido); then put the bytes in src/opl3_theme.inc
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


HORN, STR, OST, BASS, BRASS, TIMP, TAIKO, HIT, DR = 0, 1, 2, 3, 5, 6, 7, 8, 9
for ch, p in [(HORN,93),(STR,48),(OST,49),(BASS,56),(BRASS,26),(TIMP,112),(TAIKO,117),(HIT,122)]: prog(ch, p)
for ch, v, pan in [(HORN,95,50),(STR,82,78),(OST,70,64),(BASS,85,64),(BRASS,75,40),(TIMP,90,64),(TAIKO,85,64),(HIT,75,64),(DR,80,64)]:
    cc(ch, 0, 7, v); cc(ch, 0, 10, pan)

CH = {'Cm':['C4','Eb4','G4'],'Ab':['C4','Eb4','Ab4'],'Fm':['C4','F4','Ab4'],'G':['B3','D4','G4'],
      'Bb':['D4','F4','Bb4'],'Db':['Db4','F4','Ab4'],'Eb':['Eb4','G4','Bb4']}
ROOT = {'Cm':'C2','Ab':'Ab1','Fm':'F1','G':'G1','Bb':'Bb1','Db':'Db2','Eb':'Eb2'}
form = [
 ('A', 'Cm Cm Ab G Cm Cm Db G'),
 ('B', 'Cm Ab Fm G Cm Ab Bb G'),
 ('C', 'Fm Fm Cm Cm Ab Bb G G'),
]
bar = 0
for sec, chords in form:
    for i, c in enumerate(chords.split()):
        t = bar * 4
        r = n(ROOT[c]) + 12
        # driving ostinato: eighths, root-root-fifth-root ... with an accent on 1 and 2-and
        pat = [0,0,7,0, 0,12,7,0]
        for k, iv in enumerate(pat): note(OST, r + 12 + iv, t + k * .5, .45, 95 if k in (0,3,6) else 70)
        # bass: on 1 and 3-and
        note(BASS, r, t, 1.5, 110); note(BASS, r, t + 2.5, 1.5, 100)
        # percussion: taiko 1, 2-and, 3; snare backbeat with a fill at section end
        note(TAIKO, n('C3'), t, 1, 115); note(TAIKO, n('C3'), t + 1.5, .5, 90); note(TAIKO, n('C3'), t + 2, 1, 105)
        if sec != 'A' or i >= 4:
            note(DR, 38, t + 1, .25, 95); note(DR, 38, t + 3, .25, 100)
            if i == 7:
                for j in range(8): note(DR, 38, t + 2 + j * .25, .25, 60 + j * 8)
        note(DR, 42, t + 0.5, .25, 50); note(DR, 42, t + 2.5, .25, 50)
        # brass stabs on 1 and 2-and
        if sec in 'BC':
            for q in CH[c]:
                note(BRASS, n(q) - 12, t, .75, 100); note(BRASS, n(q) - 12, t + 1.5, 1, 90)
        # orchestra hit + timpani at each phrase start, crash at section start
        if i % 4 == 0:
            note(HIT, n(CH[c][0]), t, 1, 100); note(TIMP, n('C2'), t, 1, 110)
        if i == 0: note(DR, 49, t, 2, 100)
        # timpani roll into the next section
        if i == 7:
            for j in range(8): note(TIMP, n('G1'), t + j * .5, .5, 70 + j * 6)
        bar += 1

# A: horn call, B: theme on horns + strings, C: strings climb, horns answer
line(HORN, 0, 'G4:1.5 C5:.5 C5:2 Eb5:1 D5:1 C5:2 '
              'G4:1.5 Ab4:.5 G4:1 F4:1 G4:4 '
              'G4:1.5 C5:.5 C5:2 Eb5:1 F5:1 G5:2 '
              'F5:1 Eb5:1 Db5:1 C5:1 B4:4', 100, -1)
line(HORN, 8*4, 'C5:1 Eb5:1 G5:2 Ab5:1.5 G5:.5 F5:1 Eb5:1 F5:1 Ab5:1 C6:2 B5:3 G5:1 '
                'C5:1 Eb5:1 G5:2 Ab5:1.5 G5:.5 F5:1 Eb5:1 D5:1 F5:1 Bb5:2 G5:4', 110, -1)
line(STR, 8*4, 'C5:1 Eb5:1 G5:2 Ab5:1.5 G5:.5 F5:1 Eb5:1 F5:1 Ab5:1 C6:2 B5:3 G5:1 '
               'C5:1 Eb5:1 G5:2 Ab5:1.5 G5:.5 F5:1 Eb5:1 D5:1 F5:1 Bb5:2 G5:4', 85)
line(STR, 16*4, 'C5:.5 D5:.5 Eb5:.5 F5:.5 G5:2 Ab5:.5 G5:.5 F5:.5 Eb5:.5 F5:2 '
                'Eb5:.5 F5:.5 G5:.5 Ab5:.5 Bb5:2 C6:4 '
                'Ab5:2 G5:1 F5:1 Bb5:2 Ab5:1 G5:1 G5:4 B4:2 D5:2', 95)
line(HORN, 16*4, 'r:4 C4:1.5 Eb4:.5 F4:2 r:4 G4:4 r:4 Ab4:1.5 G4:.5 F4:2 G4:8', 105)
cc(15, 24 * 4, 110, 0)

mid = mido.MidiFile(type=0, ticks_per_beat=TPB); tr = mido.MidiTrack(); mid.tracks.append(tr)
tr.append(mido.MetaMessage('set_tempo', tempo=mido.bpm2tempo(138)))
events.sort(key=lambda e: (e[0], e[1])); last = 0
for t, _, m in events: tr.append(m.copy(time=t - last)); last = t
mido.MidiFile.save(mid, sys.argv[1])
print('length %.1fs' % mid.length)
