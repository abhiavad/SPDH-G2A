# Who made what in WP3

**In short:** the WP3 code and its documents were written with AI (Claude), for Abhi. Files from Jos, Lucho and Simon are used unchanged. Abhi made the decisions and ran the tests of the reference on the real Uno.

| Folder | Work package and owner | Who changes it | Origin |
| --- | --- | --- | --- |
| `src/wp3_abhi/`, `tests/wp3_abhi/`, `tests/run_tests.py`, the documents | WP3, Abhi | Abhi | Written with AI (Claude). Each code file says so in the line that starts with "Origin" |
| `src/wp2_jos/` | WP2, Jos | Jos, in `stm32-mbed/src` | Unchanged copy: Hamming and CRC-16 |
| `src/wp4_lucho/`, `tests/wp4_lucho/` | WP4, Lucho | Lucho, in `WP4-draft` on his branch | Unchanged copy: safe storage, duplicates, recovery, and his tests |
| `../gs/` | WP1, Simon | Simon | Not copied. The computer tests read it to know the right answers |

- **The rebuild:** the layers come from the reference, tag `wp3-reference-v1.5`, which was also written with AI. Its own `ORIGIN.md` says why WP3 writes some parts itself.
- **Why copies:** the Arduino IDE builds only files inside the sketch folder and installed libraries.
- `SOURCE.txt` in each copied folder names its commit. It also names `tools/take_updates.py`, which replaces the copies. That script is in the reference, and comes back here in step 15.
- How a teammate made their own files is not recorded here.
