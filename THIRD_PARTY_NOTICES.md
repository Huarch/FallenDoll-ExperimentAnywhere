# Third-party notices

## UE4SS

The bundled Playtest runtime uses the official experimental UE4SS package
`zDEV-UE4SS_v3.0.1-1093-gba2efd55.zip` with the Playtest compatibility build from
[Huarch/RE-UE4SS commit 063a61c](https://github.com/Huarch/RE-UE4SS/commit/063a61c2f7131f5412cb87f652c788b05de52cc4).

UE4SS is licensed under MIT. The license is included in
`fd_experiment_anywhere/LICENSE-UE4SS.txt` and `ue4ss-runtime/ue4ss/LICENSE`.
The runtime manifest records the exact shipped hashes. Only the loader,
runtime, default configuration, shared Lua helpers and required FName signature
are bundled. Other Mods, logs, dumps, symbols, saves and game assets are excluded.

## MinHook

The native helper uses MinHook under its BSD-style license. The original license
and notices are retained in `vendor/minhook` and
`fd_experiment_anywhere/LICENSE-MINHOOK.txt`.
