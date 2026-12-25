# Building

Needs Ubuntu 24.04 (WSL is fine) with `gcc-m68k-linux-gnu` 13.3, `binutils-m68k-linux-gnu` 2.42, Python 3.12 and `python3-pyelftools`.

In WSL, from the main folder (the one with `README.md`):

```
python3 tools/build.py
python3 tools/adf2hfe.py output/DSKA0001_MENU.adf output/AUTOBOOT.HFE
```

The first command writes `output/DSKA0001_MENU.adf`. The expected hash is in [TEST_RESULTS.md](TEST_RESULTS.md); two builds give the same file.

To rebuild and run all tests, from Windows PowerShell (this also builds in WSL, and needs no other software):

```
powershell -ExecutionPolicy Bypass -File tests\run_tests.ps1
```

`tools/build.py --max-slots 1000` makes the comparison build in `build/slots1000/`.
