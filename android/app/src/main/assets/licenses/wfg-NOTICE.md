# WinNative WFG notice

XStreaming includes the MIT-licensed WFG subtree from WinNative commit
`72d145bccff348f71b1c8baf90a180ccaa474464`:

https://github.com/WinNative-Emu/WinNative/tree/72d145bccff348f71b1c8baf90a180ccaa474464/app/src/main/cpp/wfg

Copied verbatim: the upstream `LICENSE`, `include/`, and `src/` content only.
XStreaming supplies its own Android build integration, generated Vulkan dispatch
table, build-time HUD protection, and lifecycle adapter outside that upstream
subtree. No WinNative application, compositor, parent build files, or Vulkan
loader are included.

The full MIT text is distributed in `wfg-MIT.txt`. This attribution covers the
WFG subtree only and does not describe the license of LSFG or the complete APK.

Copyright (c) 2026 qwertypower (DEVAR Entertainment LLC)
