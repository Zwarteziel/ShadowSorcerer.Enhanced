# Arrange our own pieces (tools/compose_*.py output, OPL3 patch numbers) for an
# MT-32 / CM-32L: its tones (0-based capital tone numbers), its 8 melodic parts
# on MIDI channels 2-9 and the rhythm part on channel 10.
# Usage: python3 mt32_arrange.py in.mid out.mid
import sys, mido

TONE = {   # our patch -> MT-32 tone
    12: 12,    # pipe organ -> Pipe Org 1
    26: 95,    # brass chords -> Brs Sect 1
    32: 32,    # fantasy -> Fantasy
    38: 29,    # FM pluck -> Syn Bass 2
    48: 48,    # low strings -> Str Sect 1
    49: 49,    # string pad -> Str Sect 2
    51: 51,    # pizzicato -> Pizzicato
    53: 34,    # dreamy voice -> Chorale
    56: 56,    # contrabass -> Contrabass
    58: 57,    # harp -> Harp 1
    61: 88,    # trumpets -> Trumpet 1
    73: 72,    # alto flute -> Flute 1
    75: 77,    # pan pipes -> Pan Pipes
    76: 79,    # sax -> Sax 2
    83: 85,    # English horn -> Engl Horn
    92: 92, 93: 92,   # horns -> Fr Horn 1
    112: 112,  # timpani -> Timpani
    117: 117,  # taiko -> Taiko
    122: 122,  # orchestra hit -> Orche Hit
}

def intervals(mid):
    t, on, iv = 0, {}, {}
    for e in mid:
        t += e.time
        if e.type == 'note_on' and e.velocity: on[(e.channel, e.note)] = t
        elif e.type in ('note_on', 'note_off') and (e.channel, e.note) in on:
            iv.setdefault(e.channel, []).append((on.pop((e.channel, e.note)), t))
    return iv

def main(src, dst):
    mid = mido.MidiFile(src)
    iv = intervals(mid)
    mel = sorted(c for c in iv if c != 9)
    merge = {}
    while len(mel) > 8:   # fold the two parts that sound together least
        def ov(a, b): return sum(max(0, min(x2, y2) - max(x1, y1)) for x1, x2 in iv[a] for y1, y2 in iv[b])
        o, a, b = min((ov(a, b), a, b) for a in mel for b in mel if a < b)
        if len(iv[a]) < len(iv[b]): a, b = b, a
        merge[b] = a; mel.remove(b); iv[a] = iv[a] + iv[b]
        print('fold channel %d into %d (overlap %.2f s)' % (b, a, o))
    chan = {c: i + 1 for i, c in enumerate(mel)}
    for b, a in merge.items(): chan[b] = chan[a]
    chan[9] = 9
    vol = {}        # source channel -> its CC 7, to scale a folded part's velocities
    for e in mid:
        if e.type == 'control_change' and e.control == 7: vol.setdefault(e.channel, e.value)
    prog = {}       # source channel -> MT-32 tone
    cur = {}        # MT-32 channel -> tone now set
    out = mido.MidiFile(type=1, ticks_per_beat=mid.ticks_per_beat)
    for tr in mid.tracks:
        nt = mido.MidiTrack(); out.tracks.append(nt); pend = 0
        for e in tr:
            pend += e.time
            if not hasattr(e, 'channel'):
                nt.append(e.copy(time=pend)); pend = 0; continue
            c = e.channel; oc = chan.get(c, c)
            if e.type == 'program_change':
                if c == 9: continue
                prog[c] = TONE.get(e.program, e.program)
                if c in merge: continue   # set before its notes
                cur[oc] = prog[c]
                nt.append(e.copy(channel=oc, program=prog[c], time=pend)); pend = 0; continue
            if e.type == 'control_change' and c in merge: continue   # the host part's settings
            if e.type == 'note_on' and e.velocity and c != 9 and cur.get(oc) != prog.get(c, cur.get(oc)):
                cur[oc] = prog[c]
                nt.append(mido.Message('program_change', channel=oc, program=prog[c], time=pend)); pend = 0
            if e.type == 'pitchwheel': print('warning: pitch bend (MT-32 range is 12)')
            if e.type == 'note_on' and e.velocity and c in merge:
                v = round(e.velocity * vol.get(c, 100) / max(1, vol.get(merge[c], 100)))
                e = e.copy(velocity=max(1, min(127, v)))
            nt.append(e.copy(channel=oc, time=pend)); pend = 0
    out.save(dst)
    # the host part takes the folded part's tone back at its next note
    print('%s: parts %s' % (dst, {c: chan[c] for c in sorted(chan)}))

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
