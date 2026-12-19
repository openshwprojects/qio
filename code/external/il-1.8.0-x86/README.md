# DevIL 1.8.0 — Windows x86 ANSI

QIO uses the unmodified core header and import library from the official
DevIL 1.8.0 Windows SDK. The matching Release DLL is installed at
`game/DevIL.dll` and `game/sdk/DevIL.dll`. ILU and ILUT are not used by QIO.

Upstream release and source:

- https://openil.sourceforge.net/download.php
- https://github.com/DentonW/DevIL/tree/v1.8.0
- https://sourceforge.net/projects/openil/files/DevIL%20Windows%20SDK/1.8.0/DevIL-Windows-SDK-1.8.0.zip/download

SDK archive SHA-256:
`343ea17b75975eb1659a018838af8270b0896bdcfb11ec4da8915814805f0a14`

License: LGPL 2.1; see `COPYING`, copied from the upstream source release.

The official DLL uses the Visual C++ 2015 x86 runtime (`MSVCP140.dll`,
`VCRUNTIME140.dll`, and the Universal CRT). That runtime must be available on
the target machine. QIO itself can still be built with Visual Studio 2008:
the core C API and x86 import library are compatible with that toolchain.

Update the header, import library, and both runtime DLL copies together.
`scripts/tests/test-devil-decoders.ps1` compares candidate DLLs against a
baseline on extracted image fixtures, including full output-byte equality.
