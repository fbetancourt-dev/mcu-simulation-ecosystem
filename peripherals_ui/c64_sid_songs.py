"""SID 6581 Chiptune Sequencer Data for Commodore 64 Demos."""

# NTSC SID frequency formula: Fn = freq_hz / 0.059604645
_NOTE_INDEX = {
    "C": 0, "C#": 1, "Db": 1, "D": 2, "D#": 3, "Eb": 3,
    "E": 4, "F": 5, "F#": 6, "Gb": 6, "G": 7, "G#": 8, "Ab": 8,
    "A": 9, "A#": 10, "Bb": 10, "B": 11,
}


def note_to_sid_freq(note: str | None) -> int:
    """Convert musical note like 'G#4' or 'Bb5' to 16-bit NTSC SID frequency register."""
    if not note or note == "-":
        return 0
    if len(note) >= 3 and note[1] in ("#", "b"):
        name, octave = note[:2], int(note[2:])
    else:
        name, octave = note[:1], int(note[1:])
    midi = (octave + 1) * 12 + _NOTE_INDEX[name]
    hz = 440.0 * (2.0 ** ((midi - 69) / 12.0))
    return max(1, min(65535, int(round(hz / 0.059604645))))


def build_giana_sisters_frames():
    """Return (step_seconds, frames) for 'The Great Giana Sisters' C64 Title Theme.

    Each frame is a list of (sid_reg_offset, value) writes across all 3 SID voices:
      - Voice 1 ($00-$06): Pulse Lead Melody
      - Voice 2 ($07-$0D): Sawtooth Driving Bassline
      - Voice 3 ($0E-$14): Triangle Harmony / Arpeggio + Noise Percussion
    """
    step_s = 0.115  # ~130-140 BPM 16th/8th feel

    # Intro: pulsing G minor bass + shimmering Gm arpeggio (16 steps)
    intro_bass = ["G2", "-", "G3", "-", "G2", "-", "G3", "-", "Eb2", "-", "Eb3", "-", "F2", "-", "F3", "-"]
    intro_arp = ["G3", "Bb3", "D4", "G4", "G3", "Bb3", "D4", "G4", "Eb3", "G3", "Bb3", "Eb4", "F3", "A3", "C4", "F4"]

    # Part A: Iconic Giana Sisters opening motif (Gm -> F -> Eb -> D) (32 steps x2)
    part_a_lead = [
        "D5", None, "G5", None, "F#5", None, "G5", None, "A5", None, "Bb5", None, "A5", None, "G5", None,
        "D5", None, "F5", None, "E5", None, "F5", None, "G5", None, "A5", None, "G5", None, "F5", None,
        "Eb5", None, "G5", None, "F5", None, "Eb5", None, "D5", None, "F5", None, "Eb5", None, "D5", None,
        "C5", None, "Eb5", None, "D5", None, "C5", None, "D5", None, "-", "-", "D5", None, "-", "-",
    ]
    part_a_bass = [
        "G2", "G3", "G2", "G3", "G2", "G3", "G2", "G3", "G2", "G3", "G2", "G3", "G2", "G3", "G2", "G3",
        "F2", "F3", "F2", "F3", "F2", "F3", "F2", "F3", "F2", "F3", "F2", "F3", "F2", "F3", "F2", "F3",
        "Eb2", "Eb3", "Eb2", "Eb3", "Eb2", "Eb3", "Eb2", "Eb3", "Bb2", "Bb3", "Bb2", "Bb3", "Bb2", "Bb3", "Bb2", "Bb3",
        "C2", "C3", "C2", "C3", "C2", "C3", "C2", "C3", "D2", "D3", "D2", "D3", "D2", "D3", "A2", "D3",
    ]
    part_a_arp = [
        "G3", "Bb3", "D4", "Bb3", "G3", "Bb3", "D4", "Bb3", "G3", "Bb3", "D4", "Bb3", "G3", "Bb3", "D4", "Bb3",
        "F3", "A3", "C4", "A3", "F3", "A3", "C4", "A3", "F3", "A3", "C4", "A3", "F3", "A3", "C4", "A3",
        "Eb3", "G3", "Bb3", "G3", "Eb3", "G3", "Bb3", "G3", "Bb3", "D4", "F4", "D4", "Bb3", "D4", "F4", "D4",
        "C3", "Eb3", "G3", "Eb3", "C3", "Eb3", "G3", "Eb3", "D3", "F#3", "A3", "F#3", "D3", "F#3", "A3", "D4",
    ]

    # Part B: Energetic chorus lift (Bb -> F -> C -> D) (64 steps)
    part_b_lead = [
        "Bb5", None, "Bb5", None, "A5", None, "G5", None, "F5", None, "D5", None, "F5", None, "G5", None,
        "A5", None, "A5", None, "G5", None, "F5", None, "E5", None, "C5", None, "E5", None, "F5", None,
        "G5", None, "G5", None, "F5", None, "Eb5", None, "D5", None, "Eb5", None, "F5", None, "G5", None,
        "A5", None, "G5", None, "F#5", None, "G5", None, "A5", None, "-", "-", "D6", None, "-", "-",
    ]
    part_b_bass = [
        "Bb2", "Bb3", "Bb2", "Bb3", "Bb2", "Bb3", "Bb2", "Bb3", "Bb2", "Bb3", "Bb2", "Bb3", "Bb2", "Bb3", "Bb2", "Bb3",
        "F2", "F3", "F2", "F3", "F2", "F3", "F2", "F3", "F2", "F3", "F2", "F3", "F2", "F3", "F2", "F3",
        "Eb2", "Eb3", "Eb2", "Eb3", "Eb2", "Eb3", "Eb2", "Eb3", "Eb2", "Eb3", "Eb2", "Eb3", "Eb2", "Eb3", "Eb2", "Eb3",
        "D2", "D3", "D2", "D3", "D2", "D3", "D2", "D3", "D2", "D3", "D2", "D3", "D2", "D3", "A2", "D3",
    ]
    part_b_arp = [
        "Bb3", "D4", "F4", "D4", "Bb3", "D4", "F4", "D4", "Bb3", "D4", "F4", "D4", "Bb3", "D4", "F4", "D4",
        "F3", "A3", "C4", "A3", "F3", "A3", "C4", "A3", "F3", "A3", "C4", "A3", "F3", "A3", "C4", "A3",
        "Eb3", "G3", "Bb3", "G3", "Eb3", "G3", "Bb3", "G3", "Eb3", "G3", "Bb3", "G3", "Eb3", "G3", "Bb3", "G3",
        "D3", "F#3", "A3", "F#3", "D3", "F#3", "A3", "F#3", "D3", "F#3", "A3", "D4", "F#4", "A4", "D5", "-",
    ]

    # Combine sections: Intro + Part A + Part B + Part A + Final Chord
    lead_seq = (["-"] * len(intro_bass)) + part_a_lead + part_b_lead + part_a_lead + ["G5", None, None, None, "-"]
    bass_seq = intro_bass + part_a_bass + part_b_bass + part_a_bass + ["G2", None, None, None, "-"]
    arp_seq = intro_arp + part_a_arp + part_b_arp + part_a_arp + ["D4", None, None, None, "-"]

    # Initial SID setup: Master volume 15, Pulse Widths & ADSR
    init_writes = [
        (0x18, 15),           # Master Volume = 15
        (0x02, 0x00), (0x03, 0x08),  # V1 Pulse Width 50%
        (0x05, 0x15), (0x06, 0xA4),  # V1 AD/SR
        (0x0C, 0x04), (0x0D, 0x82),  # V2 AD/SR
        (0x13, 0x03), (0x14, 0x62),  # V3 AD/SR
    ]

    frames = []
    for idx, (l_note, b_note, a_note) in enumerate(zip(lead_seq, bass_seq, arp_seq)):
        writes = list(init_writes) if idx == 0 else []

        # Voice 1: Lead (Pulse $41)
        if l_note == "-":
            writes.append((0x04, 0x40))  # Gate OFF
        elif l_note is not None:
            fn = note_to_sid_freq(l_note)
            writes.extend([(0x04, 0x40), (0x00, fn & 0xFF), (0x01, fn >> 8), (0x04, 0x41)])

        # Voice 2: Bass (Sawtooth $21)
        if b_note == "-":
            writes.append((0x0B, 0x20))
        elif b_note is not None:
            fn = note_to_sid_freq(b_note)
            writes.extend([(0x0B, 0x20), (0x07, fn & 0xFF), (0x08, fn >> 8), (0x0B, 0x21)])

        # Voice 3: Snare/Hi-hat noise on beat 4 & 12 of 16, else Triangle Arpeggio ($11)
        if idx >= len(intro_bass) and idx < len(lead_seq) - 5 and (idx % 4 == 2):
            writes.extend([(0x12, 0x80), (0x0E, 0x00), (0x0F, 0x18), (0x12, 0x81)])
        elif a_note == "-":
            writes.append((0x12, 0x10))
        elif a_note is not None:
            fn = note_to_sid_freq(a_note)
            writes.extend([(0x12, 0x10), (0x0E, fn & 0xFF), (0x0F, fn >> 8), (0x12, 0x11)])

        frames.append(writes)

    # Silence all voices cleanly at the end
    frames.append([(0x04, 0x40), (0x0B, 0x20), (0x12, 0x10)])
    return step_s, frames


def build_crystallize_frames():
    """Return (step_seconds, frames) for Lindsey Stirling's 'Crystallize' (D minor, 140 BPM half-time).

    - Voice 1 ($00-$06): Pulse Lead (Crystal Violin Intro -> Dubstep Violin Drop)
    - Voice 2 ($07-$0D): Sawtooth Half-Time Dubstep Bassline (Dm - Bb - F - C)
    - Voice 3 ($0E-$14): Triangle Crystalline Arpeggio + LFSR Dubstep Snare
    """
    step_s = 0.107  # 140 BPM 16th-note grid

    # Intro: Crystalline Dm -> Bb -> F -> C violin & arpeggio (64 steps)
    intro_lead = (
        ["A5", None, None, None, "G5", None, "F5", None, "E5", None, "F5", None, "D5", None, "-", "-"]
        + ["Bb4", None, None, None, "D5", None, "F5", None, "E5", None, "D5", None, "C5", None, "-", "-"]
        + ["A5", None, None, None, "G5", None, "F5", None, "E5", None, "D5", None, "E5", None, "F5", None]
        + ["E5", None, "D5", None, "C5", None, "A4", None, "D5", None, "-", "-", "A4", "D5", "F5", "A5"]
    )
    intro_bass = ["-"] * 32 + ["D2", None, "-", "-", "Bb1", None, "-", "-", "F2", None, "-", "-", "C2", None, "-", "-"] * 2
    intro_arp = (
        ["D4", "A4", "D5", "F5"] * 4
        + ["Bb3", "F4", "Bb4", "D5"] * 4
        + ["F4", "C5", "F5", "A5"] * 4
        + ["C4", "G4", "C5", "E5"] * 4
    )

    # Dubstep Drop: Iconic D minor violin hook + half-time wobble bass (64 steps x 2)
    drop_lead = (
        ["D5", None, "F5", None, "A5", None, "G5", "F5", "E5", None, "F5", None, "D5", "A4", "D5", "F5"]
        + ["Bb4", None, "D5", None, "F5", None, "E5", "D5", "C5", None, "D5", None, "Bb4", "F4", "Bb4", "D5"]
        + ["F5", None, "G5", None, "A5", None, "G5", "F5", "E5", None, "F5", None, "G5", "A5", "G5", "F5"]
        + ["E5", None, "D5", None, "C5", None, "D5", "E5", "D5", None, "A5", None, "F5", None, "D5", None]
    )
    drop_bass = (
        ["D2", None, "D3", "D2", "D2", "D3", "D2", "-", "D2", None, "D3", "D2", "D2", "D3", "D2", "-"]
        + ["Bb1", None, "Bb2", "Bb1", "Bb1", "Bb2", "Bb1", "-", "Bb1", None, "Bb2", "Bb1", "Bb1", "Bb2", "Bb1", "-"]
        + ["F2", None, "F3", "F2", "F2", "F3", "F2", "-", "F2", None, "F3", "F2", "F2", "F3", "F2", "-"]
        + ["C2", None, "C3", "C2", "C2", "C3", "C2", "-", "A1", None, "A2", "A1", "A1", "C#2", "E2", "-"]
    )
    drop_arp = (
        ["D4", "F4", "A4", "D5"] * 4
        + ["Bb3", "D4", "F4", "Bb4"] * 4
        + ["F4", "A4", "C5", "F5"] * 4
        + ["C4", "E4", "G4", "C5"] * 2 + ["A3", "C#4", "E4", "A4"] * 2
    )

    lead_seq = intro_lead + drop_lead + drop_lead + ["D5", None, None, None, "-"]
    bass_seq = intro_bass + drop_bass + drop_bass + ["D2", None, None, None, "-"]
    arp_seq = intro_arp + drop_arp + drop_arp + ["A4", None, None, None, "-"]

    init_writes = [
        (0x18, 15),
        (0x02, 0x00), (0x03, 0x04),  # V1 Violin Pulse
        (0x05, 0x14), (0x06, 0x94),
        (0x0C, 0x04), (0x0D, 0xA2),
        (0x13, 0x02), (0x14, 0x52),
    ]

    frames = []
    for idx, (l_note, b_note, a_note) in enumerate(zip(lead_seq, bass_seq, arp_seq)):
        writes = list(init_writes) if idx == 0 else []

        if l_note == "-":
            writes.append((0x04, 0x40))
        elif l_note is not None:
            fn = note_to_sid_freq(l_note)
            writes.extend([(0x04, 0x40), (0x00, fn & 0xFF), (0x01, fn >> 8), (0x04, 0x41)])

        if b_note == "-":
            writes.append((0x0B, 0x20))
        elif b_note is not None:
            fn = note_to_sid_freq(b_note)
            writes.extend([(0x0B, 0x20), (0x07, fn & 0xFF), (0x08, fn >> 8), (0x0B, 0x21)])

        # Half-time dubstep snare on beat 3 (step 8 of 16) + crisp fills
        if idx >= len(intro_lead) and idx < len(lead_seq) - 5 and (idx % 16 == 8 or idx % 32 == 30):
            writes.extend([(0x12, 0x80), (0x0E, 0x00), (0x0F, 0x1A), (0x12, 0x81)])
        elif a_note == "-":
            writes.append((0x12, 0x10))
        elif a_note is not None:
            fn = note_to_sid_freq(a_note)
            writes.extend([(0x12, 0x10), (0x0E, fn & 0xFF), (0x0F, fn >> 8), (0x12, 0x11)])

        frames.append(writes)

    frames.append([(0x04, 0x40), (0x0B, 0x20), (0x12, 0x10)])
    return step_s, frames


def build_thriller_frames():
    """Return (step_seconds, frames) for Michael Jackson's 'Thriller' (C# minor, ~119 BPM).

    - Voice 1 ($00-$06): Pulse Lead (Brass stabs + Chorus vocal melody)
    - Voice 2 ($07-$0D): Sawtooth Funk Synth-Bassline (C#2-B1-C#2-E2-F#2-C#2)
    - Voice 3 ($0E-$14): Triangle Chord Arp + LFSR Noise Snare/Hi-hat groove
    """
    step_s = 0.126  # 119 BPM 16th-note grid

    # Iconic 1-bar (16-step) Thriller synth-bass vamp in C# minor
    vamp_bass = ["C#2", None, "-", "-", "B1", "C#2", "-", "E2", None, "F#2", "-", "C#2", None, "-", "-", "-"]
    trans_bass = ["A1", None, "-", "-", "F#1", None, "-", "-", "B1", None, "-", "-", "B1", "-", "G#1", "-"]

    # Intro (2 bars = 32 steps)
    intro_lead = ["-"] * 32
    intro_bass = vamp_bass * 2
    intro_arp = (["C#3", "E3", "G#3", "B3"] * 4) * 2

    # Synth-brass hook / verse motif (4 bars = 64 steps)
    verse_lead = (
        ["G#4", None, "-", "-", "F#4", None, "-", "-", "E4", None, "F#4", None, "G#4", None, "-", "-"]
        + ["C#4", None, "E4", None, "F#4", None, "G#4", None, "F#4", None, "E4", None, "C#4", None, "-", "-"]
    ) * 2
    verse_bass = vamp_bass * 3 + trans_bass
    verse_arp = (["C#4", "E4", "G#4", "B4"] * 4) * 3 + (["A3", "C#4", "E4", "G#4"] * 2 + ["B3", "D#4", "F#4", "A4"] * 2)

    # Chorus: "'Cause this is thriller, thriller night / And no one's gonna save you from the beast about to strike..."
    chorus_lead = (
        ["C#5", None, "E5", None, "F#5", None, "G#5", None, "G#5", None, "F#5", None, "E5", None, "C#5", None]
        + ["B4", None, "C#5", None, "E5", None, "F#5", None, "G#5", None, "F#5", None, "E5", None, "C#5", None]
        + ["C#5", None, "E5", None, "F#5", None, "G#5", None, "G#5", None, "F#5", None, "E5", None, "C#5", None]
        + ["A4", None, "G#4", None, "F#4", None, "G#4", None, "C#5", None, "-", "-", "-", "-", "-", "-"]
    )
    chorus_bass = vamp_bass + vamp_bass + vamp_bass + trans_bass
    chorus_arp = (
        ["C#4", "E4", "G#4", "E4"] * 4
        + ["C#4", "E4", "G#4", "E4"] * 4
        + ["C#4", "E4", "G#4", "E4"] * 4
        + ["A3", "C#4", "E4", "C#4"] * 2
        + ["B3", "D#4", "F#4", "D#4"] * 2
    )

    lead_seq = intro_lead + verse_lead + chorus_lead + chorus_lead + ["C#5", None, None, None, "-"]
    bass_seq = intro_bass + verse_bass + chorus_bass + chorus_bass + ["C#2", None, None, None, "-"]
    arp_seq = intro_arp + verse_arp + chorus_arp + chorus_arp + ["G#4", None, None, None, "-"]

    init_writes = [
        (0x18, 15),
        (0x02, 0x00), (0x03, 0x06),  # V1 Pulse Width ~38% (funky synth brass)
        (0x05, 0x15), (0x06, 0xA4),
        (0x0C, 0x04), (0x0D, 0x92),
        (0x13, 0x02), (0x14, 0x52),
    ]

    frames = []
    for idx, (l_note, b_note, a_note) in enumerate(zip(lead_seq, bass_seq, arp_seq)):
        writes = list(init_writes) if idx == 0 else []

        if l_note == "-":
            writes.append((0x04, 0x40))
        elif l_note is not None:
            fn = note_to_sid_freq(l_note)
            writes.extend([(0x04, 0x40), (0x00, fn & 0xFF), (0x01, fn >> 8), (0x04, 0x41)])

        if b_note == "-":
            writes.append((0x0B, 0x20))
        elif b_note is not None:
            fn = note_to_sid_freq(b_note)
            writes.extend([(0x0B, 0x20), (0x07, fn & 0xFF), (0x08, fn >> 8), (0x0B, 0x21)])

        # Disco-funk snare on beats 2 & 4 (step 4 & 12 of 16)
        if idx < len(lead_seq) - 5 and (idx % 8 == 4):
            writes.extend([(0x12, 0x80), (0x0E, 0x00), (0x0F, 0x1C), (0x12, 0x81)])
        elif a_note == "-":
            writes.append((0x12, 0x10))
        elif a_note is not None:
            fn = note_to_sid_freq(a_note)
            writes.extend([(0x12, 0x10), (0x0E, fn & 0xFF), (0x0F, fn >> 8), (0x12, 0x11)])

        frames.append(writes)

    frames.append([(0x04, 0x40), (0x0B, 0x20), (0x12, 0x10)])
    return step_s, frames


def build_crystallize_frames():
    """Return (step_seconds, frames) for Lindsey Stirling's 'Crystallize' (D minor, 140 BPM half-time).

    - Voice 1 ($00-$06): Pulse Lead (Crystal Violin Intro -> Dubstep Violin Drop)
    - Voice 2 ($07-$0D): Sawtooth Half-Time Dubstep Bassline (Dm - Bb - F - C)
    - Voice 3 ($0E-$14): Triangle Crystalline Arpeggio + LFSR Dubstep Snare
    """
    step_s = 0.107  # 140 BPM 16th-note grid

    # Intro: Crystalline Dm -> Bb -> F -> C violin & arpeggio (64 steps)
    intro_lead = (
        ["A5", None, None, None, "G5", None, "F5", None, "E5", None, "F5", None, "D5", None, "-", "-"]
        + ["Bb4", None, None, None, "D5", None, "F5", None, "E5", None, "D5", None, "C5", None, "-", "-"]
        + ["A5", None, None, None, "G5", None, "F5", None, "E5", None, "D5", None, "E5", None, "F5", None]
        + ["E5", None, "D5", None, "C5", None, "A4", None, "D5", None, "-", "-", "A4", "D5", "F5", "A5"]
    )
    intro_bass = ["-"] * 32 + ["D2", None, "-", "-", "Bb1", None, "-", "-", "F2", None, "-", "-", "C2", None, "-", "-"] * 2
    intro_arp = (
        ["D4", "A4", "D5", "F5"] * 4
        + ["Bb3", "F4", "Bb4", "D5"] * 4
        + ["F4", "C5", "F5", "A5"] * 4
        + ["C4", "G4", "C5", "E5"] * 4
    )

    # Dubstep Drop: Iconic D minor violin hook + half-time wobble bass (64 steps x 2)
    drop_lead = (
        ["D5", None, "F5", None, "A5", None, "G5", "F5", "E5", None, "F5", None, "D5", "A4", "D5", "F5"]
        + ["Bb4", None, "D5", None, "F5", None, "E5", "D5", "C5", None, "D5", None, "Bb4", "F4", "Bb4", "D5"]
        + ["F5", None, "G5", None, "A5", None, "G5", "F5", "E5", None, "F5", None, "G5", "A5", "G5", "F5"]
        + ["E5", None, "D5", None, "C5", None, "D5", "E5", "D5", None, "A5", None, "F5", None, "D5", None]
    )
    drop_bass = (
        ["D2", None, "D3", "D2", "D2", "D3", "D2", "-", "D2", None, "D3", "D2", "D2", "D3", "D2", "-"]
        + ["Bb1", None, "Bb2", "Bb1", "Bb1", "Bb2", "Bb1", "-", "Bb1", None, "Bb2", "Bb1", "Bb1", "Bb2", "Bb1", "-"]
        + ["F2", None, "F3", "F2", "F2", "F3", "F2", "-", "F2", None, "F3", "F2", "F2", "F3", "F2", "-"]
        + ["C2", None, "C3", "C2", "C2", "C3", "C2", "-", "A1", None, "A2", "A1", "A1", "C#2", "E2", "-"]
    )
    drop_arp = (
        ["D4", "F4", "A4", "D5"] * 4
        + ["Bb3", "D4", "F4", "Bb4"] * 4
        + ["F4", "A4", "C5", "F5"] * 4
        + ["C4", "E4", "G4", "C5"] * 2 + ["A3", "C#4", "E4", "A4"] * 2
    )

    lead_seq = intro_lead + drop_lead + drop_lead + ["D5", None, None, None, "-"]
    bass_seq = intro_bass + drop_bass + drop_bass + ["D2", None, None, None, "-"]
    arp_seq = intro_arp + drop_arp + drop_arp + ["A4", None, None, None, "-"]

    init_writes = [
        (0x18, 15),
        (0x02, 0x00), (0x03, 0x04),  # V1 Violin Pulse
        (0x05, 0x14), (0x06, 0x94),
        (0x0C, 0x04), (0x0D, 0xA2),
        (0x13, 0x02), (0x14, 0x52),
    ]

    frames = []
    for idx, (l_note, b_note, a_note) in enumerate(zip(lead_seq, bass_seq, arp_seq)):
        writes = list(init_writes) if idx == 0 else []

        if l_note == "-":
            writes.append((0x04, 0x40))
        elif l_note is not None:
            fn = note_to_sid_freq(l_note)
            writes.extend([(0x04, 0x40), (0x00, fn & 0xFF), (0x01, fn >> 8), (0x04, 0x41)])

        if b_note == "-":
            writes.append((0x0B, 0x20))
        elif b_note is not None:
            fn = note_to_sid_freq(b_note)
            writes.extend([(0x0B, 0x20), (0x07, fn & 0xFF), (0x08, fn >> 8), (0x0B, 0x21)])

        # Half-time dubstep snare on beat 3 (step 8 of 16) + crisp fills
        if idx >= len(intro_lead) and idx < len(lead_seq) - 5 and (idx % 16 == 8 or idx % 32 == 30):
            writes.extend([(0x12, 0x80), (0x0E, 0x00), (0x0F, 0x1A), (0x12, 0x81)])
        elif a_note == "-":
            writes.append((0x12, 0x10))
        elif a_note is not None:
            fn = note_to_sid_freq(a_note)
            writes.extend([(0x12, 0x10), (0x0E, fn & 0xFF), (0x0F, fn >> 8), (0x12, 0x11)])

        frames.append(writes)

    frames.append([(0x04, 0x40), (0x0B, 0x20), (0x12, 0x10)])
    return step_s, frames
