# Debugging: Shell, scripts, git and the workstation

Part of [the debugging guide](../debugging.md): shell quoting, PowerShell, line endings, scripted edits, git, the retired WSL matrix, profiling and timing noise.

## Line endings silently changed by edit scripts
- **Symptom:** a 72-line change to a litestl test showed as a 238-line diff.
- **Cause:** several litestl files use CRLF line endings. Python's text-mode
  read/write converted them to LF.
- **Fix / technique:** restore with a binary rewrite, and check
  `git diff --ignore-cr-at-eol --stat` against the original. When scripting edits to
  litestl files, open them in binary mode or preserve `newline=''`.

## Building the configuration matrix on the Windows workstation
- **Retired 2026-11-21:** the matrix now runs in GitHub Actions, and the local
  check builds natively on Windows (`docs/building.md`). This entry and the WSL
  entries below are kept as history.
- **Symptom:** the matrix needs Linux gcc and clang with ASan, UBSan and TSan, but the Windows host has only MSVC and clang-cl.
- **Fix / technique:**
  - Use WSL Debian, with `clang gcc g++ cmake ninja-build git` installed from apt.
  - Point the sources at `/mnt/c/dev/UberTopo` and put the build directories under the WSL home (`~/b/<proj>-<cfg>`); that is much faster than building on `/mnt/c`.
  - Working copies on Windows are CRLF (`core.autocrlf=true`), so scripts that patch files must preserve each file's line endings.

## TSan: "FATAL: ThreadSanitizer: unexpected memory mapping" under WSL
- **Symptom:** in the gcc TSan configuration every test failed within 0.01 s with `FATAL: ThreadSanitizer: unexpected memory mapping 0x...`. The other configurations passed.
- **Cause:** the WSL2 kernel (6.18) randomises mmap addresses with more bits than gcc 14's TSan runtime expects. Fixing that through `vm.mmap_rnd_bits` needs root.
- **Fix / technique:** run the TSan tests with ASLR disabled for the process, which needs no root: `setarch $(uname -m) -R ctest ...`, or the same prefix on a single test binary.

## Bash heredocs with apostrophes fail in this environment
- **Symptom:** `python - <<'EOF' ... EOF` in the Bash tool failed with `unexpected EOF while looking for matching '` whenever the script contained an apostrophe (for example in a comment like "doesn't"), even though the heredoc delimiter was quoted.
- **Fix / technique:** write multi-line scripts to a file in the scratchpad with the Write tool and run them with `python <file>`. Keep heredocs for scripts without apostrophes.
- **Related: backslash escapes don't survive either.** A `\\n` written inside a heredoc'd Python string reached the C++ file as a real line break, splitting a string literal (`missing terminating '"' character`). Generated C++ that contains escape sequences must come from a script file written with the Write tool, or be fixed afterwards with the Edit tool.

## Windows PowerShell's `Set-Content -Encoding utf8` writes a BOM
- **Symptom:** a header rewritten with
  `(Get-Content f -Raw) -replace ... | Set-Content -Encoding utf8 f` starts with
  `EF BB BF`.
- **Cause:** in PowerShell 5.1, `utf8` means UTF-8 with a BOM.
- **Fix / technique:** edit source files with the editor tools or a Python patch script,
  not PowerShell. Check with `head -c 3 f | od -c`.

## Code with `\n` written through a shell heredoc arrives broken
- **Symptom:** a patch applied through `python - <<'EOF' ... EOF` from Git Bash turns
  a C++ string literal's `\n` into a real line break (`missing terminating '"'
  character`), or a generated Python file gets an unterminated string. Inline
  `wsl -- bash -lc '...'` from Git Bash also lost `$variables`.
- **Cause:** the text passes through more than one layer of quoting and escape
  processing (Git Bash, the heredoc, the Python literal, WSL's command line), and one
  of them interprets the escape.
- **Fix / technique:**
  - Write patch scripts and shell scripts to files with the editor tools, then run
    them by path (`python script.py <root>`, `wsl -d Debian -- bash /mnt/c/.../x.sh`).
  - Never pass code containing backslash escapes through a heredoc or an inline
    command.

## Staging a whole directory picks up other people's files
- **Symptom:** `git add docs` or `git add source/...` staged research documents and
  scratch output (`Testing/`) that belonged to someone else's work in the same
  checkout.
- **Fix / technique:**
  - Stage explicit paths only.
  - When a file holds both your change and someone else's unstaged edit, stage a blob
    built from `HEAD` plus your change:
    `git hash-object -w --no-filters <file>`, then
    `git update-index --cacheinfo 100644,<sha>,<path>`.
    This leaves the other edit in the working tree, unstaged.

## WSL builds crawl when the sources live on /mnt/c
- **Retired 2026-11-21** with the WSL matrix (`docs/building.md`).
- **Symptom:** the full matrix took far longer than its CPU work suggested. Windows
  showed WSL at ~6.5 % CPU. Inside WSL, every compiler process sat in state `D`
  (waiting on I/O) at ~1.5 % CPU, with a load average of ~2.6 on 16 cores, although
  `nproc` was 16 and `ninja -j 16` was running.
- **Cause:** the build trees compiled straight from `/mnt/c/dev/UberTopo`. WSL reaches
  the Windows drive through a slow file-sharing bridge, and every translation unit
  opens hundreds of headers (Eigen, litestl), once per configuration.
- **Fix:** mirror the checkout into the Linux filesystem with
  `rsync -a --delete --exclude=.git /mnt/c/dev/UberTopo/ ~/src/UberTopo/` before
  each build, and configure the build trees against the mirror. Touch every file
  rsync rewrites (next entry). With the mirror,
  the compilers run at 75–97 % CPU each, and the full 13-configuration matrix runs in
  about 25 minutes from clean build trees.
- **Notes:**
  - Edits are made in the Windows checkout. A build only sees them after a sync, so
    every build script syncs first.
  - A mutation runner should edit the mirror, not the checkout.
  - Adding cores through `.wslconfig` doesn't help an I/O-bound build.

## Builds from the WSL mirror link stale objects
- **Retired 2026-11-21** with the WSL matrix (`docs/building.md`).
- **Symptom:** after a sync, gcc-ubsan and gcc-tsan failed to link with undefined
  references to new editor functions, although the mirror's headers declared and
  defined them. In clang-rel, a test failed exactly as it had under a mutant that
  had since been reverted. `ninja -n -d explain` reported no work to do.
- **Cause:** `rsync -a` copies the Windows modification times into the mirror. When
  an object has been built from different content (a mutant written straight into
  the mirror, or a build run without syncing first), the next sync can write the
  correct content with a time older than that object. ninja compares times only, so
  it keeps the stale object.
- **Fix:** after rsync, touch every file it wrote (`--out-format='%i %n'`, lines
  starting `>f`), so a changed file is always newer than any earlier object. Then
  touch the whole mirror once to clear objects that are already stale. A mutation
  runner that restores a file should also push its time forward and rebuild.

## PowerShell 5.1 edits garble UTF-8 files and add a BOM
- **Symptom:** after a `(Get-Content f -Raw).Replace(...) | Set-Content -Encoding
  utf8 f` edit, `§` read as `Â§` and the file started with a byte-order mark.
- **Cause:** Windows PowerShell 5.1's `Get-Content` reads a BOM-less file in the
  ANSI code page, and `-Encoding utf8` writes a BOM.
- **Fix / technique:** edit with the editor tools or Python (`open(p, 'rb')`),
  not PowerShell string replacement. To repair a file, strip the BOM and
  reverse the mis-decoding: `s.encode('cp1252').decode('utf-8')`.

## A failed scripted edit empties the file it was editing
- **Symptom:** `docs/index.md` was suddenly 0 bytes after a Python edit script
  stopped with an `AssertionError`. Uncommitted lines in the file were lost from
  the working copy.
- **Cause:** `open(p, 'w').write(edit(text))` opens, and so truncates, the file
  before `edit()` runs. When `edit()` raises, nothing is written.
- **Fix / technique:**
  - Compute the new text first, then open the file: `out = edit(text);
    open(p, 'w').write(out)`.
  - Copy a file holding someone else's uncommitted work aside before
    scripting edits to it.
  - Recovery: HEAD plus the lost lines. The session transcript (the `.jsonl`
    under `~/.claude/projects/`) holds earlier diffs and reads that show their
    exact text and position.

## A restored source file isn't rebuilt (copy keeps the old timestamp)
- **Symptom:** "old" and "new" benchmark binaries, built after swapping a source
  file out and back, were byte-identical. Both held the swapped-in old code, and so
  did the build tree.
- **Cause:** PowerShell's `Copy-Item` (like `cp -p`) keeps the source file's
  modification time. The restored file was older than the object built from the
  temporary version, so ninja saw nothing to rebuild.
- **Fix / technique:**
  - After restoring a file by copying, touch it:
    `(Get-Item f).LastWriteTime = Get-Date`, or `touch f`.
  - Compare the binaries' hashes before trusting an A/B timing.

## `node configureEnv.mjs cmd /c ...` hangs under Git Bash

- **Symptom:** the script hangs after `cmd` prints its Windows banner.
- **Cause:** MSYS rewrites the argument `/c` as a path (`C:/`), so `cmd` starts an
  interactive shell.
- **Fix:** set `MSYS_NO_PATHCONV=1` for the command, and redirect stdin from `/dev/null`
  so that a mistake can't wait for input. PowerShell has no such rewriting.

## A scratch program segfaults before its first printf

- **Symptom:** a one-off test program, linked by hand against the libraries in an existing
  build tree (`build/dcc-clang-cl-rel`), crashed before printing anything.
- **Cause:** that tree was older than the checkout. Its libraries were built from older
  headers than the ones the program compiled against, so struct layouts didn't match.
  Nothing rebuilds a tree that a hand link reads from.
- **Fix / technique:** build the tree at the current commit first, or configure a fresh one,
  before linking anything against it. A crash before the first line of output, in code that
  hasn't run yet, points to a layout mismatch rather than a logic bug.

## A Python edit run through the Bash tool writes a newline into a C string

- **Symptom:** after a scripted edit, the compiler reports "expected expression" on a
  `printf` whose format string now ends at a line break.
- **Cause:** the Bash tool collapses a doubled backslash (`\\`) to one (`\`) in the
  command it runs, even inside a quoted heredoc. Python then sees `"\n"` and writes a real newline into the C source.
- **Fix / technique:** for edits whose text contains backslashes, write the Python
  script to a file with the Write tool and run the file, or use the Edit tool.

## A rebased branch quietly reverts the litestl gitlink

- **Symptom:** after rebasing a worktree branch onto a master that bumped litestl, the
  build fails on a header the new litestl added (`'litestl/solve/gmres.h' file not
  found`), and `git ls-tree HEAD source/litestl` names the old commit. One of the
  branch's commits shows a `source/litestl` change it never made.
- **Cause:** the worktree's submodule checkout was still at the old commit, and
  resolving the rebase's conflicts with `git add -A source` staged that checkout as a
  gitlink change. A worktree has its own submodule clone, so it may not even have the
  new commit.
- **Fix / technique:** while resolving conflicts, `git add` only the conflicted files,
  never a directory that holds the submodule. Before building, run
  `git submodule update` (fetch in the submodule first if it lacks the commit), and
  check `git diff-tree -r <commit> -- source/litestl` on every rebased commit. To
  repair it, check out the right commit in the submodule, `git commit --fixup` the
  commit that changed it, then `GIT_SEQUENCE_EDITOR=true git rebase -i --autosquash`.

## A per-function CPU profile from the command line, without admin rights

- **Symptom:** WPR and xperf can't start a kernel sampling session, because the shell
  isn't elevated. A per-function breakdown is still needed.
- **Cause:** kernel ETW sessions need administrator rights. Visual Studio's collector
  service doesn't: it runs elevated on the caller's behalf.
- **Fix / technique:**
  - Build Release with symbols in a separate build directory: configure with
    `-DCMAKE_CXX_FLAGS_RELEASE=/O2 /Ob2 /DNDEBUG /Z7` and
    `-DCMAKE_EXE_LINKER_FLAGS_RELEASE=/DEBUG /OPT:REF /OPT:ICF`. Run that configure
    from PowerShell, because Git Bash rewrites `/O2` inside a `-D` value into
    `C:/Program Files/Git/O2`. `/Z7` doesn't change the generated code.
  - Collect:
    `VSDiagnostics.exe start <id> /launch:<exe> "/launchArgs:<args>" "/loadConfig:<VS>\Team Tools\DiagnosticsHub\Collector\AgentConfigs\CpuUsageHigh.json"`.
    When the target exits, run `VSDiagnostics.exe stop <id> /output:<file>.diagsession`.
  - Decode: the `.diagsession` is a zip. Extract it, set `_NT_SYMBOL_PATH` to the
    directory that holds the PDB, and run
    `xperf -i <dir>\sc.user_aux.etl -symbols -a profile -detail -o profile.txt`.
    Then `grep` the process's lines and sort them by weight. xperf ships with the
    Windows Performance Toolkit, and decoding needs no elevation.
  - If a start fails ("Failed to enable provider ..."), the target is left suspended
    with no CPU time. Kill it and start again with a new session id.
  - The trace grows with the run's length. A 25 s run gave 60 MB. A 3-minute run at
    10⁶ triangles filled the last 3 GB of C:, and `stop` then failed with 0x80070070.
    Check the free space first, profile a size that runs in under a minute, and time
    the large size with timers instead.

## Single-threaded timings vary by 1.5× between runs

- **Symptom:** the same factorization, single-threaded, took 0.36–0.57 s from run to
  run on the development machine.
- **Cause:** the Core Ultra 9 386H mixes cores of different speeds. Pinned runs measured logical processors
  0–3 fastest (P-cores), 4–9 about 20 % slower and 10–15 about 35 % slower. An
  unpinned single-threaded run lands on any of them, and can move.
- **Fix / technique:** pin single-threaded benchmarks to a P-core and take the best of
  several runs. From PowerShell: start the process with `Start-Process -PassThru`,
  then set `$p.ProcessorAffinity = [IntPtr]8` (logical processor 3). Multithreaded runs
  stay unpinned.

## LeakSanitizer reports "failed to parse suppressions" under WSL
- **Symptom:** litestl tests that consult `tests/lsan.supp` fail under WSL with a suppression parse
  error. Other tests pass.
- **Cause:** a Windows checkout writes `lsan.supp` with CRLF line endings. LSan reads the carriage
  returns as part of the names.
- **Fix / technique:** litestl's `.gitattributes` has `tests/lsan.supp eol=lf`. Existing working copies
  keep CRLF until the file is re-checked out (or `git add --renormalize`). When a suppression file
  fails only under WSL, check its line endings first.

## cmd reports an unknown command for `ctest -R "a|b"` through devshell.cmd

- **Symptom:** `devshell.cmd ctest --preset ... -R "test_a|test_b"`, started from Git Bash or a script, fails with "'test_b' is not
  recognized as an internal or external command".
- **Cause:** the regex passes through `cmd /c` and a batch file's `%*`. The quotes are lost on the way, and `cmd` reads `|` as a pipe.
- **Fix / technique:** write the whole command, with the regex in quotes, into a small `.cmd` file and run that. Or give `-R` a prefix without `|`.

## A graph or values text that a program printed is refused on Windows

- **Symptom:** a text written with `program.exe --print > file` isn't read again, although the same text from memory is fine.
- **Cause:** standard output is in text mode on Windows, so every newline becomes a carriage return and a newline. The [format](../design/procedural-ir-text.md) allows only newlines, and the hash of the text differs too.
- **Fix / technique:** write the file in binary mode (`fopen(path, "wb")`), or set the output to binary first with `_setmode(_fileno(stdout), _O_BINARY)`.
