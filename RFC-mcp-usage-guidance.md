# RFC — MCP usage guidance for scout
Date: 2026-12-18
Status: Ready for CONDUCTOR handoff
Author: MACHINIST
Targets: `Source/tools.json`, `Source/ToolServer.h`, `Source/HELP.md`. Dependency: `jam::ModelContextServer`.

## Problem Statement

The scout MCP server declares one tool, `run`. It takes one manifest path.
The description states what a run does. It does not state the manifest format.
The manifest format is the real interface of scout. It is only in `Source/HELP.md`.
No declared text states what scout is or when to use it.

ARCHITECT's words that govern this RFC, verbatim:

> "write RFC to each jam project CLI with mcp. all mcp must be lazy loaded, BUT agents must need not read --help just to understand what, how, when to use it"

The requirement has two parts:

1. Each MCP server stays lazy loaded.
2. The agent knows what the server is, when to use it, and how to call it, with no `--help` call.

## Research Summary

### What scout declares today

- `Source/tools.json:4-19` declares one tool, `run`, with the title "Run a scout manifest".
- `Source/tools.json:6`, the description: "Runs one scout manifest: the toolchain rows, then the epochs and the report when a ## run table exists. A manifest with a ## sample table runs under sudo -n. Returns {exitCode, output}. A run that fails returns an error that holds the output."
- `Source/tools.json:10-13`, the one parameter: `manifest`, "Absolute path of the manifest."
- `Source/ToolServer.h:159` builds the server from `BinaryData::getString (files::scoutTools)`.

### The manifest format is only in the help text

- `Source/HELP.md` is 16,354 bytes and 266 lines.
- `## Manifest` (`:34-48`) gives the `run` table keys: `epochs`, `command`, `samples`, `output`, `baseline`.
- The other sections that an author of a manifest needs: `## Sampling` (`:50`), `## Toolchain` (`:77`), `## Epochs` (`:100`), `## Samples File` (`:112`), `## Report` (`:128`), `## Exit Codes` (`:213`), `## Example` (`:222`).
- `Source/HELP.md` is 30 bytes under the 16,384-character limit of a description. It also holds the command-line table (`:8-21`), which a caller of the tool does not need.

### Who calls scout, and who writes the manifest

- CAROL denies a direct scout MCP call from all roles. `~/.carol/claude/hooks/register.js:77`: "scout MCP is restricted to Instrumentalist (caroline --mcp profileManifest) only (CAROL.md Profiling). Write the manifest and invoke mcp__caroline__run with profileManifest."
- Thus, in a CAROL setup, the agent writes the manifest and caroline calls scout. The agent never loads the scout tool, so the scout description never reaches it.
- The `profileManifest` parameter of the caroline `run` tool says: "Optional path to a scout manifest .md file for deterministic build, profile, fixed-point ms parsing, and GBNF telemetry reporting." It does not give the manifest format.
- In a Claude Code session on 2026-12-18, the tool list held no `mcp__scout__*` name.
- CAROL registers scout directly in three harnesses: `~/.carol/agy/mcp_config.json`, `~/.carol/amp/mcp.json:5`, `~/.carol/opencode/opencode.jsonc:20`.

### MCP specification, revision 2026-07-28

Source: `https://raw.githubusercontent.com/modelcontextprotocol/modelcontextprotocol/main/schema/2026-07-28/schema.ts`, read as a local copy.

- The server-level text is `instructions` on the `server/discover` result. `schema.ts:689-697`: "Natural-language guidance describing the server and its features. This can be used by clients to improve an LLM's understanding of available tools (e.g., by including it in a system prompt). It should focus on information that helps the model use the server effectively and should not duplicate information already in tool descriptions." Declaration: `instructions?: string;`.
- `schema.ts:656-659`: "Servers **MUST** implement `server/discover`."
- The schema has no `initialize` method. A search of the file for `initialize` returned no match.
- The tool-level text is `description`. `schema.ts:1984-1989`: "A human-readable description of the tool. This can be used by clients to improve the LLM's understanding of available tools. It can be thought of like a "hint" to the model."
- The schema states no length limit for `instructions` or `description`.

### JAM owns the server, and it cannot send instructions

- `jam_model_context_protocol/server/jam_ModelContextServer.h:20`: `ModelContextServer (String&& newTools, std::string_view newName, std::string_view newVersion);`. No parameter carries instructions.
- `jam_ModelContextServer.cpp:441-479`: `discover` writes `supportedVersions`, `capabilities`, `ttlMs` and `cacheScope`. It writes no `instructions`.
- `jam/cast/model_context_protocol.md:174` declares the member `description`. A search of that file for `instructions` returned no match.

### How each harness loads an MCP server

| Harness | Lazy loading | Text in context before a tool loads | Server instructions | Length limit |
|---|---|---|---|---|
| Claude Code | On. `~/.claude/settings.json:8` sets `ENABLE_TOOL_SEARCH` to `true`. | "Only tool names and server instructions load at session start" | Reach the model (same quote). | "Server instructions, and the description of a tool that loads upfront: 4,096 characters". "The description of a tool that Claude loads through tool search: 16,384 characters". |
| Antigravity | "By default, all enabled MCP tools are lazy-loaded" | The system prompt "lists each server's tool names, grouped under `Eager` and `Lazy`, instead of full declarations." The agent reads `<app-data-dir>/mcp/<serverName>/<toolName>.json` for the parameters. | The docs do not say. They name a cache file `instructions.md`. | None stated. |
| OpenCode | Code Mode is the default (`codemode`). The docs do not define what it hides. | "OpenCode adds a line that says where the agent can find the server's tools." | "When a server returns instructions during initialization, OpenCode adds them to the system prompt" | None found. |
| Amp | `tool_search` and `code_exec` are stated for saved remote MCP tools. A server in a skill stays hidden until the skill loads. | Not stated. | Not stated. | None stated. |

Sources: `https://code.claude.com/docs/en/mcp` (section "Scale with MCP tool search"), `https://www.antigravity.google/docs/mcp`, `https://opencode.ai/docs/mcp-servers/`, `https://ampcode.com/docs/customize/mcp`.

- The Claude Code page also says: "When tool search matches Claude's query against a tool's description, it reads only the part within the shorter limit, so put the words Claude would search for near the start too."
- The Claude Code quotes come from a saved copy of the page. The quotes of the other three harnesses come through a summarising fetch.

## Principles and Rationale

- **Explicit.** MANIFESTO: "All parameters visible in the function signature". The one parameter is a path. The contract is the content of the file at that path. No declared text states that content.
- **SSOT.** scout owns the manifest format. `Source/HELP.md` holds it. The server declares it once to its caller. No CAROL document writes it again.
- **Encapsulation.** MANIFESTO: "Tell, don't ask". The author of a manifest must not ask `--help` for the table keys.
- **Lean.** The description limit is 16,384 characters. The manifest sections of `Source/HELP.md` fit only without the command-line table and the long report section.

The content contract follows from the loading facts:

| Question | Field | Reason |
|---|---|---|
| What is this server? | `instructions` | It stays in context while the tool is deferred. |
| When does the agent use it, and in place of what? | `instructions`, and the first 4,096 characters of the `run` description | Tool search reads only that part of the description. |
| How does the agent call it? | The `run` description: the manifest tables and keys | The manifest is the interface. |

Considered and rejected:

1. **The manifest format stays only in `Source/HELP.md`.** ARCHITECT's words reject it: "agents must need not read --help".
2. **The manifest format in a CAROL skill.** That makes a second copy of what scout owns (SSOT).
3. **Eager load of the tool.** ARCHITECT's words reject it: "all mcp must be lazy loaded".

## Scaffold

Current `Source/tools.json:4-13`:

```json
"name": "run",
"title": "Run a scout manifest",
"description": "Runs one scout manifest: the toolchain rows, then the epochs and the report when a ## run table exists. A manifest with a ## sample table runs under sudo -n. Returns {exitCode, output}. A run that fails returns an error that holds the output.",
"inputSchema": { "type": "object", "properties": { "manifest": { "type": "string", "description": "Absolute path of the manifest." } } }
```

Target structure. The keys are fixed by the MCP schema. The text values are drafts (Open Question 3).

```json
"name": "run",
"title": "Run a scout manifest",
"description": "<what, when, in place of what: first 4,096 characters>\n<current description>\n<the run table keys of HELP.md:36-48>\n<the toolchain table of HELP.md:77-99>\n<the sample table of HELP.md:50-76>\n<the example of HELP.md:222-266>"
```

Draft `instructions` text. Each sentence comes from `Source/HELP.md:23-48`, `Source/tools.json:6`, and CAROL.md (Profiling):

```text
scout measures a program and samples its stacks. One markdown manifest names the build steps, the command, the epochs, the report file and the baseline.
Use scout in place of a hand-written benchmark harness and in place of a debugger script that measures time.
One tool, run. It takes the absolute path of the manifest.
scout runs each row of each toolchain table, then the epochs of the run table, then it writes the report.
A manifest with a sample table runs under sudo -n.
```

The `instructions` text reaches the client only after the JAM change of Open Question 1.

## BLESSED Compliance Checklist
- [x] Bounds — the server owns its guidance text; the text ships in the binary.
- [x] Lean — the 16,384-character limit bounds the description.
- [x] Explicit — the manifest contract is declared to the caller.
- [ ] SSOT — open until Open Questions 2 and 4 name the one source and the one path to the agent.
- [x] Stateless — the text is constant data.
- [x] Encapsulation — the author reads the declared contract; the author does not ask `--help`.
- [x] Deterministic — the same binary sends the same text.

## Open Questions

1. **Closed (ruling 27 of `jam/PLAN-jam-clean-room-juce.md`).** The server instructions are the member `instructions` of the tools document, beside `tools`. `instructions` joins the family of `description`, so it lives in the document. The constructor of `jam::ModelContextServer` keeps its three arguments. JAM Step 13.1 makes the server send the member.
2. **Which file is the one source of the manifest format?** Options: (a) `Source/tools.json` holds it, and `Source/HELP.md` keeps the command line and the report format; (b) `Source/HELP.md` holds it, and the build takes the MCP text from it. ARCHITECT settles it.
3. **The final wording of `instructions` and of the `run` description.** The drafts above are a start. ARCHITECT settles the text.
4. **How does the manifest format reach an agent that calls scout only through caroline?** In a CAROL setup the agent never loads the scout tool. Options: (a) the caroline `profileManifest` parameter description holds the format; (b) caroline reads the scout `run` description from its upstream server and gives it to the agent; (c) the agent loads the scout tool definition for reading, and the deny rule for the call stays. Option (a) is a second copy of what scout owns (SSOT); it is listed because it is the current place of the parameter text. ARCHITECT settles it.
5. **Which sections of `Source/HELP.md` go in the description?** The file is 16,354 bytes; the limit is 16,384 characters. Options: (a) Manifest, Sampling, Toolchain, Epochs and Example; (b) those, and Samples File and Exit Codes. CONDUCTOR proposes, ARCHITECT settles.
6. **Do Antigravity and Amp give server instructions to the model?** Their docs do not say. A run after the JAM change shows it. MACHINIST runs it.

## Handoff Notes

- The same RFC, with the same file name, is at the root of saw, ling, whatdbg and caroline. The JAM dependency of Open Question 1 is common to all five.
- JAM has no RFC for the `instructions` change. ARCHITECT decides whether it gets one.
- Open Question 4 joins this RFC to the caroline RFC. Settle the two together.
- The CAROL deny rule for direct calls stays (`~/.carol/claude/hooks/register.js:77`). This RFC does not change it.
- Put the words that an agent searches for in the first 4,096 characters of the description. Tool search reads only that part.
- The quotes of Antigravity, OpenCode and Amp came through a summarising fetch. Read the raw pages again before a decision that rests on their exact words.
