#!/usr/bin/env bun
import { join } from "node:path";
import { setEmptySamples } from "../test/fixture/manifest.ts";

const mcpTestPath = join(import.meta.dir, "..", "test", "mcp.test.ts");
const manifestPath = process.argv[2];

const child = Bun.spawn([process.execPath, "test", mcpTestPath], {
    stdout: "inherit",
    stderr: "inherit",
});

const exitCode = await child.exited;

setEmptySamples(manifestPath);
process.exit(exitCode);
