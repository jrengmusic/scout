import { expect, test } from "bun:test";
import { existsSync, readFileSync } from "node:fs";
import { join } from "node:path";
import { maskReport, maskText, successExitCode, type JsonObject } from "./cases.ts";
import { lineSeparator } from "./fixture/manifest.ts";
import {
    applyToTempDirectory,
    baselineDir,
    getMcpMeta,
    normalizeJson,
    McpSession,
    recordBaseline,
    referenceBinary,
    runCli,
    scoutBinary,
    testTimeoutMs,
} from "./lanes.ts";

interface ToolContent
{
    type: string;
    text: string;
}

interface RunStructured
{
    exitCode: number;
    output: string;
}

interface SessionBody
{
    discover: JsonObject;
    tools: JsonObject;
    responses: Record<string, JsonObject>;
    reportText: string;
    transcript: string[];
}

interface SessionRecord extends SessionBody
{
    closeCode: number;
    stderr: string;
}

const methodDiscover = "server/discover";
const methodToolsList = "tools/list";
const toolRun = "run";
const unknownToolName = "unknown-tool";
const echoManifest = "echo.md";
const failManifest = "fail.md";
const longManifest = "long.md";
const missingManifest = "missing.md";
const reportManifest = "run.md";
const reportFile = "run-report.md";
const echoOutput = "probe\n";
const failPhrase = "toolchain command failed";
const relativeMessage = "manifest is not an absolute path";
const missingMessage = "not found: missing.md";
const transcriptFile = "mcp.txt";
const discoverFile = "discover.json";
const toolsFile = "tools.json";
const jsonIndent = 2;
const exitLinePrefix = "exit ";

function getResult(response: JsonObject): JsonObject
{
    return response.result as JsonObject;
}

function getStructured(response: JsonObject): RunStructured
{
    return getResult(response).structuredContent as RunStructured;
}

function getToolText(response: JsonObject): string
{
    return (getResult(response).content as ToolContent[])[0].text;
}

function getTranscriptLines(): string[]
{
    return readFileSync(join(baselineDir, transcriptFile), "utf8").trimEnd().split(lineSeparator);
}

function getBaselineJson(fileName: string): JsonObject
{
    return JSON.parse(readFileSync(join(baselineDir, fileName), "utf8")) as JsonObject;
}

function getRunDescription(): string
{
    const runTool = (getBaselineJson(toolsFile).tools as JsonObject[]).find((tool) => tool.name === toolRun) as JsonObject;

    return runTool.description as string;
}

async function exerciseSession(session: McpSession, root: string): Promise<SessionBody>
{
    const discover = normalizeJson(getResult(await session.sendRequest(methodDiscover, { _meta: getMcpMeta() })), root);
    const tools = normalizeJson(getResult(await session.sendRequest(methodToolsList, { _meta: getMcpMeta() })), root);
    const echo = normalizeJson(await session.callTool(toolRun, { manifest: join(root, echoManifest) }), root);
    const fail = normalizeJson(await session.callTool(toolRun, { manifest: join(root, failManifest) }), root);
    const relative = normalizeJson(await session.callTool(toolRun, { manifest: echoManifest }), root);
    const missing = normalizeJson(await session.callTool(toolRun, { manifest: join(root, missingManifest) }), root);
    const firstId = await session.startToolCall(toolRun, { manifest: join(root, echoManifest) });
    const secondId = await session.startToolCall(toolRun, { manifest: join(root, failManifest) });
    const second = normalizeJson(await session.awaitResponse(secondId), root);
    const first = normalizeJson(await session.awaitResponse(firstId), root);
    const long = normalizeJson(await session.callTool(toolRun, { manifest: join(root, longManifest) }), root);
    const report = normalizeJson(await session.callTool(toolRun, { manifest: join(root, reportManifest) }), root);
    const unknown = normalizeJson(await session.callTool(unknownToolName, {}), root);
    const noManifest = normalizeJson(await session.callTool(toolRun, {}), root);
    const reportText = maskReport(readFileSync(join(root, reportFile), "utf8"));
    const echoStructured = getStructured(echo);

    return {
        discover,
        tools,
        responses: { echo, fail, relative, missing, first, second, long, report, unknown, noManifest },
        reportText,
        transcript: [
            `server/discover result supportedVersions=${JSON.stringify(discover.supportedVersions)}`,
            `tools/list result count=${(tools.tools as unknown[]).length}`,
            `tools/call run echo ok exitCode=${echoStructured.exitCode} output=${echoStructured.output.trimEnd()}`,
            `tools/call run fail isError=${String(getResult(fail).isError)} ${failPhrase}`,
            `tools/call run relative isError=${String(getResult(relative).isError)} ${getToolText(relative)}`,
            `tools/call run missing isError=${String(getResult(missing).isError)} ${getToolText(missing)}`,
        ],
    };
}

async function runMcpSession(binary: string): Promise<SessionRecord>
{
    return applyToTempDirectory(async (root) =>
    {
        const session = new McpSession(binary);

        try
        {
            const body = await exerciseSession(session, root);
            const closed = await session.close();

            return {
                ...body,
                transcript: [...body.transcript, `${exitLinePrefix}${closed.code}`],
                closeCode: closed.code,
                stderr: maskText(closed.stderr, root, false),
            };
        }
        finally
        {
            await session.close();
        }
    });
}

test("MCP session matches the reference and the baselines", async () =>
{
    const candidate = await runMcpSession(scoutBinary);
    const reference = await runMcpSession(referenceBinary);

    if (recordBaseline)
    {
        await Bun.write(join(baselineDir, discoverFile), `${JSON.stringify(candidate.discover, null, jsonIndent)}\n`);
        await Bun.write(join(baselineDir, toolsFile), `${JSON.stringify(candidate.tools, null, jsonIndent)}\n`);
        expect(recordBaseline).toBe(false);
    }

    expect(candidate.transcript).toEqual(getTranscriptLines());
    expect(candidate.discover).toEqual(getBaselineJson(discoverFile));
    expect(candidate.tools).toEqual(getBaselineJson(toolsFile));
    expect(getStructured(candidate.responses.echo).exitCode).toBe(successExitCode);
    expect(getStructured(candidate.responses.echo).output).toBe(echoOutput);
    expect(getResult(candidate.responses.fail).isError).toBe(true);
    expect(getToolText(candidate.responses.fail)).toContain(failPhrase);
    expect(getToolText(candidate.responses.relative)).toBe(relativeMessage);
    expect(getToolText(candidate.responses.missing)).toBe(missingMessage);
    expect(getStructured(candidate.responses.first).exitCode).toBe(successExitCode);
    expect(getResult(candidate.responses.second).isError).toBe(true);
    expect(candidate.closeCode).toBe(successExitCode);
    expect({ ...candidate, discover: reference.discover, tools: reference.tools }).toEqual(reference);
}, testTimeoutMs);

test("description fits the limit", () =>
{
    const maxDescriptionLength = 16384;
    const descriptionHeadLength = 4096;
    const descriptionWords = ["measure", "time", "baseline", "function", "manifest"];
    const description = getRunDescription();
    const head = description.slice(0, descriptionHeadLength);

    expect(description.length).toBeLessThanOrEqual(maxDescriptionLength);

    for (const word of descriptionWords)
        expect(head).toContain(word);
});

test("description names each key", () =>
{
    const keys = ["epochs", "command", "samples", "output", "baseline", "intervalMs", "stackDepth"];
    const columns = ["command", "flag"];
    const lines = getRunDescription().split(lineSeparator);

    for (const key of keys)
        expect(lines.some((line) => new RegExp(`^${key} +\\(`).test(line))).toBe(true);

    for (const column of columns)
        expect(lines.some((line) => line.startsWith(`${column}: `))).toBe(true);
});

test("scout accepts the example of the description", async () =>
{
    const exampleManifest = "example.md";
    const exampleReport = "report.md";

    await applyToTempDirectory(async (root) =>
    {
        const lines = getRunDescription().split(lineSeparator);
        const example = lines.slice(lines.indexOf("Example:") + 1, lines.indexOf("## sample")).join(lineSeparator);

        await Bun.write(join(root, exampleManifest), example);

        const result = await runCli([exampleManifest], root, scoutBinary);

        expect(result.code).toBe(successExitCode);
        expect(existsSync(join(root, exampleReport))).toBe(true);
    });
}, testTimeoutMs);
