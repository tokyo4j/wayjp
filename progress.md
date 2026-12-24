# Progress

Planned features, in order. See `refs/mozc` for how mozc implements them.

- [ ] **1. Uppercase Latin input and number conversion**
  - Typing an uppercase letter switches to temporary alphanumeric input.
    Currently `Google` becomes `Ｇ大ｇぇ`.
  - Convert numbers as a whole: `nijuusan` should offer `二十三` and `23`.
    Currently it becomes `に十三`.
  - Take the number into account when converting counters: `123en` should
    become `１２３円`. Currently it becomes `１２３園`.
- [ ] **2. Password field handling**
  - Use the purpose and hint given to `handle_content_type()`, which is empty
    now.
  - Must be done before history, or passwords could be recorded.
- [ ] **3. History**
  - Save `reading → surface` choices in a simple file, and move previous picks
    to the top of the candidates.
- [ ] **4. User dictionary**
  - A plain TSV file whose words are added to the lattice in `viterbi()`.
- [ ] **5. Symbols, emoji and single kanji**
  - Compile mozc's tables into the dictionary with `mkdict`, so that e.g.
    `yajirusi` offers `→`.
- [ ] **6. Suggestions**
  - Show candidates while typing, using prefix search over the dictionary and
    history.

## Not planned

- Calculator
- Postcodes
- Word usage notes
- Settings GUI
- input-method-unstable-v2
