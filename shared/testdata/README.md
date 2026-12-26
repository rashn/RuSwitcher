# Test vectors — cross-platform conversion contract

Every platform implementation must pass the same vectors. Seeded with Greek in pair
mode ([#42](https://github.com/rashn/RuSwitcher/issues/42)).

## Format

Plain text, **one case per line**, columns separated by ` | ` (space, pipe, space):

```
name | keys | route | typed | converted | verdict | dict
```

- Lines starting with `#` are comments (a case's context goes in the comment right above it);
  blank lines are ignored. `-` means an empty field.
- **`keys`** — physical key sequence as the US-QWERTY base character of each key, lowercase
  (uppercase = Shift held). Not a typed string: with dead keys the typed string differs
  between OSes, the key sequence does not.
- **`route`** — `source>target`: the layout the user actually typed in and the candidate
  layout the word is converted into (`en`, `ru`, `el`, …).
- **`typed`** / **`converted`** — expected rendering of `keys` in the source / target layout,
  after the dead-key composition rule below + NFC.
- **`verdict`** — expected `LayoutDetector.decide` result: `switch` / `keep` / `undecided`;
  `-` when the case only tests key → text conversion.
- **`dict`** — dictionary stub for verdict cases: `lang:word,word` groups separated by spaces;
  the stub accepts only these words, `-` = accepts nothing. The bundled ShortWords
  frequency lists are always in force.

Example:

```
# Final sigma ς lives on the W key.
tonos-composes-logos-final-sigma | l;ogow | en>el | l;ogow | λόγος | switch | el:λόγος
```

## Dead-key composition rule (shared)

A spacing accent produced by a dead key attaches as a combining mark to the
next base character, then the string is NFC-normalized:

- U+0384 GREEK TONOS → U+0301 COMBINING ACUTE
- U+00A8 DIAERESIS → U+0308 COMBINING DIAERESIS
- U+0385 GREEK DIALYTIKA TONOS → U+0308 + U+0301

A trailing accent with no following base character stays as the spacing char.
This is portable and needs no OS dead-key state.

## Platform runners

- **Windows**: `SharedVectorsTests` reads every `*.txt` here and checks each verdict case against
  `AutoConverter.ShouldConvertPure` (`switch` → converts; `keep`/`undecided` → does not). Key → text
  rendering needs the OS layouts, so it is covered by the platform's own tests (`DeadKeysTests`).
  Known platform gaps are listed by case name in the runner, with the reason.
