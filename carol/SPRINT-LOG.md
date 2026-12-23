# SPRINT-LOG.md

**Project:** scout  
**Repository:** /Users/jreng/Documents/Poems/dev/scout  
**Started:** 2026-10-28

**Purpose:** Long-term context memory across sessions. Tracks completed work, debts paid, and debts deferred to the inter-sprint ledger (`DEBT.md`). Written by PRIMARY agents only when ARCHITECT explicitly requests.

---

## 📖 Notation Reference

**[N]** = Sprint Number (e.g., `1`, `2`, `3`...)

**Sprint:** A discrete unit of work completed by one or more agents, ending with ARCHITECT approval ("done", "good", "commit")

---

## ⚠️ CRITICAL RULES

**AGENTS BUILD CODE FOR ARCHITECT TO TEST**
- Agents build/modify code ONLY when ARCHITECT explicitly requests
- ARCHITECT tests and provides feedback

**AGENTS NEVER RUN GIT COMMANDS WITHOUT ARCHITECT'S EXPLICIT INSTRUCTION**
- Write code changes without running git commands
- Agent runs git ONLY when user explicitly requests
- Never autonomous git operations
- One exception: `git log` for a history question that bears on the task (CAROL.md Git)
- **When committing:** Always stage ALL changes with `git add -A` before commit
  - ❌ DON'T selectively stage files (agents forget/miss files)
  - ✅ DO `git add -A` to capture every modified file

**SPRINT-LOG WRITTEN BY PRIMARY AGENTS ONLY**
- **COUNSELOR** writes to SPRINT-LOG
- Only when user explicitly says: `"log sprint"`
- No intermediate summary files
- No automatic logging after every task
- Latest sprint at top, keep last 5 entries

**NAMING RULE (CODE VOCABULARY)**
- All identifiers must obey project-specific naming conventions (see NAMES.md)
- Variable names: semantic + precise (not `temp`, `data`, `x`)
- Function names: verb-noun pattern (initRepository, detectCanonBranch)
- Struct fields: domain-specific terminology (not generic `value`, `item`, `entry`)
- Type names: PascalCase, clear intent (CanonBranchConfig, not BranchData)

**BEFORE CODING: ALWAYS SEARCH EXISTING PATTERNS**
- ❌ NEVER invent new states, enums, or utility functions without checking if they exist
- ✅ Always grep/search the codebase first for existing patterns
- ✅ Check types, constants, and error handling patterns before creating new ones
- **Methodology:** Read → Understand → Find SSOT → Use existing pattern

**TRUST THE LIBRARY, DON'T REINVENT**
- ❌ NEVER create custom helpers for things the library/framework already does
- ✅ Trust the library/framework - it's battle-tested

**FAIL-FAST RULE (CRITICAL)**
- ❌ NEVER silently ignore errors (no error suppression)
- ❌ NEVER use fallback values that mask failures
- ❌ NEVER return empty strings/zero values when operations fail
- ❌ NEVER use early returns
- ✅ ALWAYS check error returns explicitly
- ✅ ALWAYS return errors to caller or log + fail fast

**⚠️ NEVER REMOVE THESE RULES**
- Rules at top of SPRINT-LOG.md are immutable
- If rules need update: ADD new rules, don't erase old ones

---

## Quick Reference

### For Agents

**When user says:** `"log sprint"`

1. **Check:** Did I (PRIMARY agent) complete work this session?
2. **If YES:** Write sprint block to SPRINT-LOG.md (latest first)
3. **Include:** Files modified, changes made, alignment check, debts paid, debts deferred
4. **Hygiene:** After writing the SPRINT-LOG entry, drain paid debts from project-root `DEBT.md` via `carol debt clear <id>` for each ID under *Debts Paid*. Receipt first, then clean the books.

### For User

**Activate PRIMARY:**
```
"@CAROL.md COUNSELOR: Rock 'n Roll"
```

**Log completed work:**
```
"log sprint"
```

**Invoke subagent:**
```
"@oracle analyze this"
"@engineer scaffold that"
"@auditor verify this"
```

**Available Agents:**
- **PRIMARY:** COUNSELOR (domain specific strategic analysis)
- **Subagents:** Pathfinder, Oracle, Engineer, Auditor, Librarian

---

<!-- SPRINT HISTORY STARTS BELOW -->
<!-- Latest sprint at top, oldest at bottom -->
<!-- Keep last 5 sprints, rotate older to git history -->

## SPRINT HISTORY

<!-- The entry format is in /log (commands/log.md). It is the only source. -->
<!-- Sprint entries go here, written by PRIMARY agents -->

## Sprint 8: scout Free from JUCE, and Declared MCP Guidance ✅

**Date:** 2026-12-23
**Duration:** not recorded

This sprint ran `PLAN-scout-juce-free.md` to its end: Part A (Steps 37.0 to 38) and Part B (Step 38.1). The plan and `RFC-mcp-usage-guidance.md` are deleted. This is Stage 7 of `jam/PLAN-jam-clean-room-juce.md`.

### Agents Participated
- Primary: CONDUCTOR — planned each step, validated each Engineer return, filtered the audit, wrote the doxygen of all headers and of `Main.cpp` (ARCHITECT: *"YOU write the documentation (not housekeeper)"*), ran the conformance test, and wrote this log.
- Engineer (haiku) — the suite, the sources, the tables, the audit fixes, and the file deletions.
- Auditor (opus) — six slices after the code was complete.
- Instrumentalist (`caroline --mcp`) — Debug, unsigned Release and signed Release builds, and the kernel sample profiles.

### Files Modified (125 total, 37 of them new, 3 deleted; `docs/` holds 47 of them)
- `Source/Main.cpp` — the command line on `jam::Strings`. The Windows path reads the wide command line. A plain run starts no message loop.
- `Source/ToolServer.{h,cpp}` — `jam::ApplicationBase` server. A run stores its reads and its exit in atomic slots (`jam::Parameters`). The model row holds no output text. A closed run is destroyed from the message loop.
- `Source/Sampler.{h,cpp}`, `Source/Symbolizer.{h,cpp}` — `jam` types on macOS, Linux and Windows. The Windows sampler stops its trace when a later start step fails.
- `Source/{Benchmark,Processor,ProfileReport,Statistics,Toolchain,Validator}.{h,cpp}` — `jam::Properties`, `jam::PropertyValue` and `jam::Result` in place of `ValueTree`, `var` and `juce::Result`.
- `Source/HELP.md`, `cast/tools.cast` (new), `Source/tools.json` (generated) — the manifest format in the description of the tool `run`. `HELP.md` is the one source of both texts.
- `help/HelpFrames.cpp` — the help program with no JUCE.
- `cast/{spell.md,cmake.cast,source.cast,identifiers.md,text.md}`, `project-info.md`, `CMakeLists.txt`, `Source/generated/*` — the zero-JUCE tables and templates, with `saw` as the model.
- `test/{lanes,cases}.ts`, `test/{run,mcp}.test.ts`, `test/baseline/*`, `test/fixture/*` (new) — the Bun suite. It runs each case on the candidate and on the JUCE binary, and compares them. `test/mcp.lua` is deleted.
- `benchmark/mcp.ts` (new), `benchmark/mcp.md` — the MCP benchmark. `benchmark/mcp.sh` is deleted.
- `docs/` — generated again.
- `CLAUDE.md` — layout, sprint and document rows.
- `.project` — modified before this sprint. This sprint did not touch it.
- **`jam` repository** — `jam_markdown/document/jam_ConfigDocument.cpp:104-111` (a wrapped number list is read as one list), `jam_profiler/profiler/jam_Profiler.h:46-47` (the `bins` column width is a fraction of the line width), `jam_tui/page/style.css:152`, and the number list of `jam::MermaidDiagram`.

### Alignment Check
- [x] BLESSED principles followed
- [x] NAMES.md adhered
- [x] MANIFESTO.md principles applied
- [x] Doxygen: 0 warnings, and 0 warnings in a coverage run (`EXTRACT_ALL = NO`, `WARN_IF_UNDOCUMENTED`, `WARN_NO_PARAMDOC`) with the macOS, Linux and Windows blocks parsed. `scout` has no `doxygen` ninja target. The run used `~/.config/nvim/doxygen/Doxyfile.project`.
- [x] Audit: each finding was read and named against a clause. The accepted findings are resolved. Rejected:
  - Slice 2 finding 4 (a signal during the toolchain stage leaves the child running). A separate process group stops a row that reads the terminal.
  - Slice 3 finding 4 (the byte cap can cut a UTF-8 character). The proposed `getPrefix` can lose a full chunk.
  - Slice 5 finding 5 (the `releaseConfig` row). The plan orders the row.
  - Slice 6 finding 2, main part (`JAM_DISABLE_VERSION_PRINTING`). It changes the locked test method.

### Problems Solved
- **JUCE is gone from `scout`.** No `juce::`, `JUCE_` or `JuceHeader.h` remains in `Source/`, `help/`, `cast/`, `project-info.md` and `CMakeLists.txt`.
- **No regression against the JUCE binary.** The suite gives 31 pass, 0 fail on the unsigned Release and on the installed signed binary. The raw reports have the same tables, values and columns. Only measured times differ.
- **An agent had to call `--help` to learn the manifest.** The description of `run` now declares the keys, the epoch sequence and one example.
- **The kernel profile is equal.** `test/fixture/sample.md`: the top functions are the same, 0 records are dropped, and the median is 11,053 ms. The JUCE binary gave 10,778 ms, with a range from 10,750 to 11,184 ms.
- **The macOS `Sampler` destructor could read without an end.** The thread reads until the buffer is empty. The session now stops before the thread. This changes the reason that the plan gave for the other order.
- **A manifest that names itself as its samples file is destroyed**, because `scout` deletes the samples file before each epoch. Two fixtures had this defect. They now name separate files.
- **The printed guide wrapped a key** (`baselin` / `e`). The table in `HELP.md` is narrower.

### State for Continuation
- Installed: signed and notarized `scout 0.0.1 (3c61f89)`. The hash is the commit before this sprint, because the build ran before the commit. The rollback binary is `jam/cli-backup/scout`.
- Restart each MCP client, `caroline` included, to load the new `scout --mcp`. A running client keeps the old server process.
- Version: `project-info.md:69` has `buildVersion` 0.1.0 and `versionString` is 0.0.1. `RELEASE.md` says v0.1.0, and the GitHub release is `v0.0.1`. ARCHITECT rules on it.
- Debug suite: 28 pass, 3 fail with `SCOUT_STRIP_DEBUG_BANNER=1`. The three come from the Debug build: the banner uses part of the capped MCP output, `jam_ChildProcess_posix.cpp:120` asserts for a command that does not exist, and one debug log line comes before a message.
- The Linux and Windows blocks are corrected by a read only. No build of this sprint compiled them. The Linux MCP lane needs a Linux form of `jam::StdioClient`.
- An MCP cancel kills the direct child only (`jam_terminal/tty/native/jam_StdioClient_mac.cpp:126-142`). The measured command can continue. The owner is `jam`.
- The longest wait of the macOS `Sampler` destructor (`stopTimeoutMilliseconds`, 60 s) was not measured.
- The `jam` changes of this sprint in `jam_ConfigDocument.cpp` and `jam_Profiler.h` are not committed. A `scout` build needs them.
- Never run a manifest in `test/fixture/` directly. `scout` deletes and writes files beside it. Use a copy.
- `PLAN-sampling-gaps.md` is not started. Its citations name the JUCE form of the sources.

### Debts Paid
- None

### Debts Deferred
- None
## Sprint 7: MCP Server Mode (`scout --mcp`) ✅

**Date:** 2026-11-22
**Duration:** 01:03 (`jam/carol/SPRINT-LOG.md` Sprint 188 is the primary record.)

### Agents Participated
- COUNSELOR: Part 8 (`PLAN-model-context-protocol-8-scout.md`) delegation, Design by Contract Filter validation, Close 1 audit resolution, Close 2 doxygen validation, this log.
- Engineer (inherit): linked `jam_model_context_protocol`, wrote `Source/tools.json`, `ToolServer.h/.cpp`, `Main.cpp`, `HELP.md`, and `test/` + `benchmark/mcp.md`/`mcp.sh`; resolved Auditor findings 3, 5, and 6.
- Pathfinder (flash): discovery reads, Close 2 doxygen pass on `Source/ToolServer.h`, Close 3 `scout` run (`benchmark/mcp.md`).
- Auditor (inherit): Close 1 audit — 3 `scout` findings reported, all 3 resolved.

### Files Modified (14 total)
- `project-info.md:137,186` — added `jam_model_context_protocol` to `## user module` and `tools` (`Source/tools.json`) to `## binary`.
- `cast/files.md:19` — added `scoutTools` (`tools.json`).
- `cast/identifiers.md:52,54` — added `mcp`, `exitCode`.
- `Source/tools.json` (new) — MCP `run` tool schema.
- `Source/ToolServer.h`, `Source/ToolServer.cpp` (new) — `JUCEApplicationBase` MCP stdio server running each manifest in a child `scout` (or `sudo -n scout` when `## sample` exists) via `jam::StdioClient`, with `jam::Subprocess::byteCap` output capture and `ProjectInfo::projectName`.
- `Source/Main.cpp:9-10,61-65,95-111,262-263` — added `getMcpFlag`, `isMcp`, `runToolServer`, and `--mcp` dispatch before manifest handling.
- `Source/HELP.md:15` — added `scout --mcp` row to the Command Line table.
- `test/fixture/echo.md`, `test/fixture/fail.md`, `test/mcp.lua`, `test/baseline/mcp.txt`, `benchmark/mcp.md`, `benchmark/mcp.sh` (new) — 7-scenario MCP test suite and scout manifest.

### Alignment Check
- [x] BLESSED principles followed
- [x] NAMES.md adhered
- [x] MANIFESTO.md principles applied

### Problems Solved
- Exposed `scout` manifest execution as an MCP `run` tool over stdio without altering the CLI or `Benchmark` process-group semantics (ruling R12).
- Resolved Auditor findings: removed dead `exitCodeAttachment` and used `exitCode.store (code)` before `isOpen.setValue (0)` (MANIFESTO **L** / **S**); used `jam::JsonWriter::appendKey (Buffer&, const juce::Identifier&)` (CODING.md); replaced hardcoded `"scout"` literals with `ProjectInfo::projectName` (MANIFESTO **S**).
- Verified `scout scout/benchmark/mcp.md` exits `0` (`scout: Fine.`) on macOS.

### State for Continuation
- ARCHITECT runs `scout/benchmark/mcp.md` on Windows (ruling R4).
- Pre-existing linker warning observed during build: `ld: warning: duplicate symbol 'Id::change'` between `Generated.cpp.o` and `jam_gui.mm.o`.

### Debts Paid
- None

### Debts Deferred
- None

## Sprint 6: Build Against the jam Document Contract ✅

**Date:** 2026-11-14
**Duration:** part of one session. `jam/carol/SPRINT-LOG.md` Sprint 187 is the primary record.
**Scope:** ARCHITECT: *"scout failed"*; *"pointer used for checking null. usage still as reference."*

### Agents Participated
- COUNSELOR: cause read, delegation, the read of each edit, this log.
- Engineer (sonnet): the edits and the release build (`cast cast/spell.md`).

### Files Modified
- `Source/Help.cpp:19` — `setDocument (std::move (*jam::MarkdownDocument::parse (helpText, files::scoutHelp)))`, the cast form (`cast/Source/Help.cpp:19`).
- `Source/Processor.h:112` — `const std::unique_ptr<jam::ConfigDocument> manifest`.
- `Source/Processor.cpp:19` — `manifest != nullptr ? Validator {}.isValid (*manifest) : jam::ConfigDocument::isValid (…)`, the ling form (`ling/Source/Manifest.cpp:28-29`). `:26`, `:38`, `:39`, `:48`, `:49` — `manifest->`.
- `Source/Processor.cpp:6`, `Source/Benchmark.cpp:216` — `ConfigDocument::parse (…)->getValueTree`, the END form (`end/Source/config/ConfigTheme.cpp:30`).
- `project-info.md`, `CMakeLists.txt` — modified; no read this session traces them.

### Alignment Check
- [x] BLESSED principles followed
- [x] NAMES.md adhered
- [x] MANIFESTO.md principles applied

### Problems Solved
- `jam_TextEditor.h:200`: `setDocument` got a `std::unique_ptr<MarkdownDocument>`.

### State for Continuation
- The release build signed and notarised (Engineer report). The sign chain runs only when the binary changes (`CMakeLists.txt:419-420`).
- The default `## toolchain` group ends with `cmake -P gh.cmake` (`project-info.md:205`), which uploads to release `v0.1.0` with `--clobber` (`gh.cmake:42-47`). No read confirms whether this run uploaded.

### Debts Paid
- None

### Debts Deferred
- None

## Sprint 5: scout Builds with cast's Templates on Windows — No archetype, Clean Warnings ✅

**Date:** 2026-11-12
**Duration:** not measured (one session)
**Scope:** ARCHITECT: *"there's no fucking archetype here. scout is wrong, there should not be any project use archetype as deps. cast works, why dont just make it like cast?"*; *"hygiene we dont want any warnings, if it was genuine fix it. if it was noise suppress, be careful on mac this was clean"*.

### Agents Participated
- COUNSELOR: diagnosis of each failure, wiring and identifier edits, validation of each return by read, this log.
- Engineer (sonnet): template and artwork copies, manifest and table conformance, `## library` table and wiring.

### Files Modified (9 total)
- `cast/cmake.cast`, `cast/installer.cast`, `cast/installer/resources/*` — byte copies of cast's (with the ccache block and the `## library` lane).
- `cast/spell.md:9-10` — `@cmake` → `cmake.cast`, `@installer` → `installer.cast` (was `../../archetype/cli/cast/…`, a directory that does not exist).
- `cast/spell.md` CMakeLists row — no `[description]` binding, no `architecture` list row, `define` → `macro`, three more flag rows (`release` mac, `release:stage=linker` win, `debug` mac) so the clang-cl block gets cast's lists, new `library` → `value` row; CMakeLists.txt row removed from `## headers`.
- `project-info.md` — `description` → `projectDescription`; `architecture` key; `installerResourceDirectory` → `${CMAKE_SOURCE_DIR}/cast/installer/resources`; `## architecture` deleted; `## define` → `## macro`; `## library` header-only.
- `cast/identifiers.md` — `command` row removed. jam_terminal owns `Id::command` = `"command"` (`jam/generated/jam_Terminal.h:39`, `jam_Terminal.cpp:31`); the second definition was an `lld-link` duplicate symbol.

### Alignment Check
- [x] BLESSED principles followed (SSOT: one `Id::command`)
- [x] NAMES.md adhered
- [x] MANIFESTO.md principles applied
- [ ] Engineer used Python writers without dry-run/backup (Destructive-Edit Discipline); every edited region validated by read.

### Problems Solved
- `template not found: ../../archetype/cli/cast/cmake.cast` — local templates like cast.
- Stale macOS CMake cache in `Builds/Release` (`CMAKE_MAKE_PROGRAM=/opt/homebrew/bin/ninja`).
- `duplicate symbol: Id::command` — SSOT to jam_terminal.
- clang-cl `/GL` unused and JUCE `-Wunused-parameter` — the clang-cl flag block was fed the wrong lists (6 wiring rows instead of cast's 9). ARCHITECT: *"scout built clean."*

### State for Continuation
- ARCHITECT's clean build ran before the `## library` lane and ccache; rebuild to confirm the header-only `## library` table.
- macOS: the `APPLE` flag block still takes the first three rows, unchanged; Mac build not run this session.

### Debts Paid
- None

### Debts Deferred
- None

## Sprint 4: Kernel Sampling — kernel and user stacks in the scout engine, one backend for each OS ✅

**Date:** 2026-10-29
**Duration:** not recorded

### Agents Participated
- COUNSELOR — consumed `RFC-kernel-sampling.md` and settled its open questions from reads (trace and profile skills, XNU, Learn, tracy). Took the rulings R1-R9 and the audit ruling "Split by job" from ARCHITECT. Wrote and locked `PLAN-kernel-sampling.md` with Amendments A-C. Wrote each Engineer brief, validated each return with a Read, filtered the audit, and wrote this log.
- Pathfinder — inventories of the scout engine, JAM `Subprocess`/`Profiler`, tracy ETW and perf code, the trace and profile skills, and the git state.
- Librarian — XNU kperf/kdebug (thread info, kdebug trigger, lost events, fork and exec events, user-stack AST), Windows job objects, ETW, TDH, DbgHelp and UAC, Linux `perf_event_open`, tracefs and capabilities.
- Engineer — Step 0 hygiene, the identifiers, the Benchmark per-table storage, `Sampler` (macOS, Linux and Windows designs and code), `Symbolizer`, the Validator rule, HELP.md, the audit fixes, the doxygen pass, and `~/.config/setup-scout.sh`.
- Auditor — one sweep over Steps 0-10. It gave 55 findings. COUNSELOR accepted 46 and rejected 9, each against a read. ARCHITECT ruled on finding 36.

### Files Modified (scout, 26 + generated)
- **Step 0 hygiene (R1)**
  - Deleted `RFC-live-measurement.md`, `RFC-profiling.md`, `PLAN-profiling.md`, `RFC-report-date.md`, `PLAN-report-date.md`.
  - `CLAUDE.md:15`, `:21`, `:23` — current sprint, `Source/` list (with `Sampler` and `Symbolizer`), `cast/` list. The `RFC-live-measurement.md` row is deleted.
  - `project-info.md` release-notes row and `RELEASE.md:7` — "runs a command once for each epoch", not `juce::UnitTest`.
  - `RFC-kernel-sampling.md` — the citations into deleted files point to their live sources. Handoff item 4 records that Step 0 fixed it.
- `PLAN-kernel-sampling.md` and `RFC-kernel-sampling.md` — the locked plan (rulings R1-R9, Amendments A-C) and its RFC. Both were deleted at the end of the sprint, on ARCHITECT's order "PLAN and RFC hygiene". Neither was in git. Session backups exist only in the session scratchpad. The stray root `tagfile.xml` from the doxygen run is deleted too.
  - Rulings, verbatim answers:
    - R1 Step 0: "Also CLAUDE/RELEASE".
    - R2: "All three, one plan".
    - R3: "scout/Source".
    - R4: "sudo whole scout", then "no password".
    - R5: "`## sample` table".
    - R6, R7: "In this plan".
    - Audit 36: "Split by job".
- `cast/identifiers.md` — `sample`, `cswitch`, `intervalMs`, `stackDepth`. `cast/text.md` — `failSampleRange`. Cast regenerated `Source/generated/Identifiers.h`, `Generated.cpp`, `Text.h`.
- `Source/Benchmark.h`, `Source/Benchmark.cpp` — storage is per table type (nested `jam::HashMap`s). `runEpoch` does the whole epoch, with no `#if`: child usage before and after, an optional `Sampler`, `drain`, `addEpoch` (samples file, sampler tables, `epoch` row), `addChildTime`, `addMissingSamples`. `getChildUsage`/`addChildTime` for each OS. On Windows, a job object owns the child accounting. `getProfiles` emits one table for each type.
- `Source/Processor.h`, `Source/Processor.cpp` — `generate` builds the manifest tree once and passes the `## sample` table to `runEpochs`.
- `Source/Sampler.h`, `Source/Sampler.cpp` (new) — the sampling session for each OS, the read thread, record parsing, the descendant filter, counting into `SAMPLE`/`CSWITCH`, and lost records into `dropped`.
  - macOS: kperf and kdebug through raw `sysctl`. Action 1 is the timer, and action 2 is the kdebug trigger on `MACH_SCHED`. The user frames are weighted by the user-stack pends of each thread.
  - Linux: per-CPU `perf_event_open`, with `inherit` on scout's thread.
  - Windows: the NT kernel logger with SampledProfile and CSwitch stack walks, Process Start descendants, and TDH payload reads.
- `Source/Symbolizer.h`, `Source/Symbolizer.cpp` (new, ruling "Split by job") — frame keys from Mach-O `LC_SYMTAB`, ELF, `/proc/kallsyms` and DbgHelp. The kernel symbols, text address and image name are built once for each process. Shared-cache and non-image files are not loaded.
- `Source/Validator.h`, `Source/Validator.cpp:27-46` — the `sample` rule checks `intervalMs` and `stackDepth` against the `Sampler` bounds.
- `Source/HELP.md` — the `## Sampling` section, the `## SAMPLE`/`## CSWITCH` tables, the rights for each OS, the macOS 100 ms look limit, `dropped`, the Windows `user`/`system` rows and the exit codes.
- `docs/xml`, `docs/tagfile.xml` — regenerated, 0 doxygen warnings.
- **Outside scout:** `~/.config/setup-scout.sh` (new). It installs `/opt/scout/scout` root-owned and adds a `NOPASSWD` sudoers rule for that binary only (macOS), or `setcap cap_perfmon,cap_dac_read_search` (Linux). `~/.config/bootstrap-macos.sh` calls it, and `bootstrap-windows.sh` notes that Windows needs nothing. `~/.config/.gitignore` whitelists `!setup-scout.sh`, because the repo ignores everything (`*`) except whitelisted root files.

### Alignment Check
- [x] BLESSED principles followed
  - B: the OS sessions are acquired in the constructor and released in the destructor. A failed Windows start stops only a session it started.
  - S: one row intake (`addRows`), one counting helper (`addCounts`), one symbol lookup.
  - D: the Windows `EventsLost` count is added after the thread joins.
- [x] NAMES.md adhered: names come from the `get`/`add`/`set`/`is`/`getOrCreate` families and the framework `start`/`stop`/`read`/`open` verbs (Amendment C.10). `Symbolizer` follows the ruling "Split by job".
- [x] MANIFESTO.md principles applied
- [x] Audit: each finding was read and named against a clause. Accepted findings are resolved. The rejections cite the refuting read:
  - 11 (D5), 12 (Sampler.cpp start order), 13 (no source), 23 (JAM private, out of scope).
  - 29 (B: release is destruction), 41 (S: one intake), 45 (offset keys), 47 (no fake carrier), 51 (no clause).
- [x] Doxygen: 0 warnings for Sampler.h, Symbolizer.h, Benchmark.h, Processor.h and Validator.h (through `~/.config/nvim/doxygen/Doxyfile.project`, with `JUCE_WINDOWS` parsed in a coverage run).
- [ ] Steps 6, 8 and 9 are not run. They are the macOS, Windows and Linux runtime checks (R9).

### Problems Solved
- **No tool showed where the kernel time inside `write` goes, cross-platform.** scout now samples kernel and user stacks of its command's process tree. It writes them through the same report path on macOS, Linux and Windows.
- **One table type for each Benchmark.** The storage is now per table, so the sampler tables sit next to the target's table.
- **`user`/`system` got a false 0 in every epoch after the first** (audit 1). The padding now runs after the child time.
- **No password at run time** (ARCHITECT: "no password"). `setup-scout.sh` configures this once for each machine. Root never reaches a manifest command on Linux. On macOS, the rule names only the root-owned binary.

### State for Continuation
- `~/.config/setup-scout.sh` is NOT applied on this Mac. `sudo` rejected the password given in chat. ARCHITECT runs `bash ~/.config/setup-scout.sh` once. Then check `sudo -n /opt/scout/scout --version` (no prompt), and check that `sudo -n true` still asks for a password.
- Step 6 (macOS) is not run. The manifest is in the session scratchpad: `kernel.md` (EVE Profile build, `seq 1 10000000`, `intervalMs` 1, `stackDepth` 64, no toolchain rows). Rewrite it if the scratchpad is gone: the EVE live manifest without `## toolchain`, `epochs` 1, and a `## sample` table. Check:
  - `PERF_CS_*` records appear, and a kernel frame resolves.
  - `seq` is kept as a descendant.
  - `proc_pidinfo` works on `/usr/bin/seq`, and the user bracket carries `PERF_TI_DATA`.
  - The kdebug trigger samples the thread that switches out.
  - No ktrace session remains after an error.
  - A derived XNU finding needs a check: the user-stack depth may fall to `MAX_UCALLSTACK_FRAMES` (osfmk_kern_thread.h:865-870).
- The macOS build of ARCHITECT's machine is clean ("scout built clean"). The Windows (Step 8) and Linux (Step 9) blocks of `Sampler.cpp`, `Symbolizer.cpp` and `Benchmark.cpp` were written on macOS and never compiled. Windows run checks: delivery lag, `SymInitializeW` with a pid key, stack walk on the same CPU, kernel stacks with `DisablePagingExecutive`, `CSwitch` stack owner, and Process Start order across CPU buffers (audit 13).
- The Step 2 check (an existing report unchanged in tables, rows and columns) is not run on `eve/benchmark/replay.md`.
- A Windows run that crashed leaves the "NT Kernel Logger" running. The next run then fails with `StartTrace: …` until `logman stop "NT Kernel Logger" -ets` (design D5).
- `git status` lists every `Builds/Debug/` file as deleted (` D`). No step of this sprint deleted them, and this log does not attribute the deletion.
- `~/.carol/skills/profile/SKILL.md` and `trace/SKILL.md` do not mention the `## sample` table or the `SAMPLE`/`CSWITCH` tables. They are outside this sprint's file set.

### Debts Paid
- None

### Debts Deferred
- None


---

**End of SPRINT-LOG.md Template**

Copy this template to your project root as `SPRINT-LOG.md` and customize:
- Project name
- Repository URL/path
- Starting date
- Add project-specific rules to CRITICAL RULES section

Rock 'n Roll!  
**JRENG!**
