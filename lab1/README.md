# Lab 1 — AES modes with Crypto++

Lab 1 wraps Crypto++ AES primitives in the `aestool` CLI. It supports ECB, CBC,
OFB, CFB, CTR, XTS, CCM, and GCM, with NIST KATs, negative tests, and benchmark
support.

Use the [root README](../README.md) for the shared dependency paths, exact
Windows/Ubuntu build commands, test workflow, and result-reading guide.

## CLI quick start

Run commands from `lab1/`. Use the binary in the build directory (for example
`build_ubuntu_gcc/aestool` or
`build_windows_msvc\Release\aestool.exe`); `aestool` below stands for that
platform-specific path.

```text
aestool --help
aestool keygen --bits 256 --out work/key.bin
aestool encrypt --mode gcm --aead --key work/key.bin --in work/plain.bin --out work/cipher.bin
aestool decrypt --mode gcm --aead --key work/key.bin --in work/cipher.bin --out work/recovered.bin
aestool --kat kat/vectors.json
aestool bench --runs 30 --out work/benchmark.csv
```

Create `work/` first. File encryption writes metadata to `<cipher>.json` by
default; decryption reads it automatically. For other modes and options,
including AAD, IV/nonce, tag length, and encodings, see `aestool --help`.

The optional PyQt6 interface can be started after installing PyQt6:

```bash
python3 -m pip install PyQt6
python3 gui/aestool_gui.py
```

## Important security behavior

- GCM and CCM authenticate ciphertext; failed authentication does not write
  plaintext output.
- CTR, CBC, OFB, CFB, and XTS do not authenticate data. Use an authenticated
  mode when integrity is required.
- ECB leaks plaintext patterns and is restricted for larger inputs unless
  explicitly overridden.
- Never reuse a key/nonce pair in CTR, CCM, or GCM.

## Tests and evidence

```bash
ctest --test-dir build_ubuntu_gcc --output-on-failure
```

CTest includes the unit suite, NIST KAT, and CLI negative tests. The detailed
analysis is in the master report ([`docs/report.tex`](../docs/report.tex),
[`docs/NT219_Report.pdf`](../docs/NT219_Report.pdf)). Saved
logs and benchmark evidence are under the lowercase `output/windows/` and
`output/ubuntu/` directories; these are existing run artifacts, not rebuilt
automatically by the documented build workflow.
