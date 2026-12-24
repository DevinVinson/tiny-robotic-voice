#!/usr/bin/env python3
"""Compare the Flite front end with Kitten's own dictionary. python3 -I score.py <spike> <cmu_misaki_us.json> <text file>..."""
import collections, json, re, subprocess, sys

spike, lexicon, *texts = sys.argv[1:]
lex = {k: v for k, v in json.load(open(lexicon)).items() if isinstance(v, str)}
used = collections.Counter(w for t in texts for w in re.findall(r"[a-z]+(?:'[a-z]+)?", open(t).read().lower()))
# isalpha: other entries reach Flite's symbol and number rules rather than its lexicon.
groups = {"every dictionary word": {w: 1 for w in lex if w.isascii() and w.isalpha()},
          "words in the given texts": {w: n for w, n in used.items() if w in lex and w.isalpha()}}
plain = lambda s: re.sub("[ˈˌ]", "", s)
# Unstressed vowels the dictionary itself uses interchangeably ("exit", "device").
near = lambda s: re.sub("[ɪᵊᵻʌ]", "ə", plain(s)).replace("T", "t")
main = lambda s: s.replace("ˌ", "")
def distance(a, b):
    row = list(range(len(b) + 1))
    for i, x in enumerate(a, 1):
        prev, row[0] = row[0], i
        for j, y in enumerate(b, 1):
            prev, row[j] = row[j], min(row[j] + 1, row[j - 1] + 1, prev + (x != y))
    return row[-1]
for title, words in groups.items():
    names = list(words)
    out = subprocess.run([spike, "phones", "misaki"], input="".join(w + "\n" for w in names), text=True, capture_output=True, check=True).stdout.splitlines()
    assert len(out) == len(names)
    close = total = same = stress = errors = length = 0
    subs, bad = collections.Counter(), collections.Counter()
    for w, got in zip(names, out):
        got, want, n = got.rstrip("."), lex[w], words[w]
        total += n
        a, b = plain(got), plain(want)
        same += n * (a == b)
        close += n * (near(got) == near(want))
        stress += n * (main(got) == main(want))
        errors += n * distance(a, b); length += n * len(b)
        if near(got) != near(want):
            bad[f"{w} {got} / {want}"] += n
        if len(a) == len(b):
            for x, y in zip(a, b):
                if x != y: subs[f"{x}->{y}"] += n
    print(f"{title}: {total}  same sounds {same/total:.1%}  same but for reduced vowels {close/total:.1%}  same sounds and main stress {stress/total:.1%}  symbol error {errors/length:.2%}")
    print("  swaps", subs.most_common(12)); print("  words", [b for b, _ in bad.most_common(30)])
