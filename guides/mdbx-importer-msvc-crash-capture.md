# MDBX importer: capture an MSVC Release fast-fail

Status: **diagnostic procedure; capture not run**. Scope:
`agent_memory_mdbx_resource_importer_test` on Windows x64, MSVC Release.
Owner: MDBX importer test maintenance.

[#691](https://github.com/LimiNode/agent-memory-cpp/issues/691) records an
intermittent `0xc0000409` process exit. The exit code alone is not proof of a
stack-buffer overwrite or of any other root cause. The
[#719](https://github.com/LimiNode/agent-memory-cpp/pull/719) test breadcrumbs
can locate the last observed stage, but do not capture native exception state.
Treat the cause as unknown until supported by crash evidence, independent of
the issue's GitHub state.

## Prepare one diagnostic run

1. Use the MSVC Release configuration from [CI](../.github/workflows/ci.yml)
   or the exact retained build for the recurrence. Record the CI run/job,
   actual checkout SHA/tree and dependency pins, VS toolset/SDK, test command,
   working directory, and any change from the original suite order or host.
   Use `ctest --test-dir <build> -C Release -N -V -R '^agent_memory_mdbx_resource_importer_test$'`
   to locate the test executable without running it.
2. Before launching, retain the exact test EXE and its linker PDB, with SHA-256
   for each. Keep Release optimization, architecture, and CRT settings. If the
   original build has no PDB, configure a new Release diagnostic build with full
   linker symbols (`/DEBUG:FULL`, with compiler debug information); verify and
   record any effective compile/link flag changes. It is a new build, not a
   replacement for the missing original EXE/PDB. Preserve relevant dependency
   binaries/symbols if the stack crosses into them.
3. Use a private, disposable test workspace with synthetic test data and isolated
   `TEMP`/`TMP`. Launch only this exact test under the Windows debugger; never
   attach to unrelated processes, change machine-wide dump settings, or collect
   ambient environment variables. Bound the run to the test's time budget plus
   time for capture. Stop after one capture or one non-recurrence; do not loop
   ordinary test runs. A debugger or different test order may change timing.

## Capture and inspect

Start the test from its recorded working directory with `cdb.exe` (Debugging
Tools for Windows, matching target architecture) and the exact EXE path.
At the initial debugger stop, enter `sxe 0xc0000409` and `g`. At a matching
exception stop, confirm the event with `.lastevent`, then write a minidump with
`.dump /m "<absolute path in the private workspace>"`. Retain the test output
and debugger transcript, and record the dump's SHA-256. If the test exits
without that stop, record the outcome; do not call it a fix or use a dump
from another process.

Open the dump offline with `cdb.exe -z <dump>`. Set `.exepath` and `.sympath` to
the retained local binary and symbol directories, then use
`.reload /f agent_memory_mdbx_resource_importer_test.exe`.
Verify exact symbol loading with `lmvm agent_memory_mdbx_resource_importer_test`:
the dump module must match the retained EXE, the EXE's CodeView RSDS GUID **and
age** must match the PDB, and the debugger must report loaded PDB symbols.
Keep the symbol-load evidence; if in doubt,
inspect the EXE and PDB identities directly (e.g. `llvm-readobj --coff-debug-directory`
and `llvm-pdbutil dump -summary`). Do not force a mismatched PDB or use a rebuilt
PDB to symbolize an old dump.

Run `.exr -1`, then `.ecxr` and `kv`. Record the exception code and address,
the first exception parameter (`FAST_FAIL_*` subcode) **if present**, the faulting
thread's resolved stack, and the last flushed test breadcrumb. Keep unresolved
frames or an unavailable exception context explicit. The report is incomplete
without the exact artifact identity, the native exception record and subcode,
and a traceable stack. Even a complete report may stop short of root cause.

Dumps, symbols and transcripts can disclose memory or machine paths. Keep raw
artifacts access-controlled and out of Git and public CI uploads. Share only a
sanitized summary with hashes, identity, subcode and relevant stack frames.
Do not change production importer logic without a confirmed cause.
