import { cpSync, mkdtempSync, realpathSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { delimiter, dirname, join, resolve } from "node:path";
import type { Subprocess } from "bun";
import { expect } from "bun:test";
import { maskText, type JsonObject } from "./cases.ts";
import { lineSeparator } from "./fixture/manifest.ts";

interface ProcessResult
{
    code: number;
    stdout: string;
    stderr: string;
}

type PipedProcess = Subprocess<"pipe", "pipe", "pipe">;

const testDir = import.meta.dir;
const projectDir = join(testDir, "..");
const fixtureDir = join(testDir, "fixture");
const defaultScoutBinary = join(projectDir, "Builds", "Release", "scout");
const defaultReferenceBinary = join(projectDir, "..", "jam", "cli-backup", "scout");
const temporaryPrefix = "scout-suite-";
const pathVariableName = "PATH";
const mcpFlag = "--mcp";
const mcpProtocolVersion = "2026-07-28";
const mcpProtocolVersionMember = "io.modelcontextprotocol/protocolVersion";
const mcpClientCapabilitiesMember = "io.modelcontextprotocol/clientCapabilities";
const jsonRpcVersion = "2.0";
const firstRequestId = 1;
const jsonObjectStartByte = "{";
const carriageReturnPattern = /\r$/;
const ansiBannerPattern = /\x1b\[[0-9;]*m[\s\S]*? v0\.0\.1\r?\n/g;
const requestTimeoutMs = 60000;
const closeTimeoutMs = 10000;
const exitTimeoutCode = -1;

export const testTimeoutMs = 90000;
export const scoutBinary = resolve(process.env.SCOUT_BINARY ?? defaultScoutBinary);
export const referenceBinary = resolve(process.env.SCOUT_REFERENCE_BINARY ?? defaultReferenceBinary);
export const recordBaseline = process.env.SCOUT_RECORD_BASELINE === "1";
const stripDebugBannerEnabled = process.env.SCOUT_STRIP_DEBUG_BANNER === "1";
export const baselineDir = join(testDir, "baseline");

function stripDebugBanner(text: string): string
{
    return stripDebugBannerEnabled ? text.replace(ansiBannerPattern, "") : text;
}

export function normalizeJson(value: JsonObject, root: string): JsonObject
{
    const parsed = JSON.parse(maskText(JSON.stringify(value), root, false)) as JsonObject;

    return stripDebugBannerEnabled ? (stripJsonValue(parsed) as JsonObject) : parsed;
}

function stripJsonValue(value: unknown): unknown
{
    if (typeof value === "string")
        return stripJsonText(value);

    if (Array.isArray(value))
        return value.map((entry) => stripJsonValue(entry));

    if (typeof value === "object" && value !== null)
        return Object.fromEntries(Object.entries(value).map(([key, entry]) => [key, stripJsonValue(entry)]));

    return value;
}

function stripJsonText(text: string): string
{
    return text.startsWith(jsonObjectStartByte) ? JSON.stringify(stripJsonValue(JSON.parse(text))) : stripDebugBanner(text);
}

function makeTempDirectory(): string
{
    return realpathSync(mkdtempSync(join(tmpdir(), temporaryPrefix)));
}

function copyFixture(root: string): void
{
    cpSync(fixtureDir, root, { recursive: true });
}

function removeTempDirectory(root: string): void
{
    rmSync(root, { recursive: true, force: true });
}

export async function applyToTempDirectory<Result>(apply: (root: string) => Promise<Result>): Promise<Result>
{
    const root = makeTempDirectory();

    try
    {
        copyFixture(root);

        return await apply(root);
    }
    finally
    {
        removeTempDirectory(root);
    }
}

function getChildEnvironment(binary: string): Record<string, string>
{
    const environment: Record<string, string> = {};

    for (const [name, value] of Object.entries(process.env))
    {
        if (value !== undefined)
            environment[name] = value;
    }

    environment[pathVariableName] = `${dirname(binary)}${delimiter}${environment[pathVariableName] ?? ""}`;

    return environment;
}

export function getMcpMeta(): JsonObject
{
    return {
        [mcpProtocolVersionMember]: mcpProtocolVersion,
        [mcpClientCapabilitiesMember]: {},
    };
}

async function waitForExit(proc: PipedProcess, timeoutMs: number): Promise<number>
{
    let timer: ReturnType<typeof setTimeout> | undefined;
    let isTimedOut = false;
    const timeoutPromise = new Promise<number>((resolvePromise) =>
    {
        timer = setTimeout(() =>
        {
            isTimedOut = true;
            proc.kill();
            resolvePromise(exitTimeoutCode);
        }, timeoutMs);
    });

    let code: number;

    try
    {
        code = await Promise.race([proc.exited, timeoutPromise]);
    }
    finally
    {
        if (timer !== undefined)
            clearTimeout(timer);
    }

    if (isTimedOut)
        await proc.exited;

    return code;
}

export async function runCli(args: string[], cwd: string, binary: string): Promise<ProcessResult>
{
    const proc = Bun.spawn([binary, ...args], {
        cwd,
        env: getChildEnvironment(binary),
        stdin: "ignore",
        stdout: "pipe",
        stderr: "pipe",
    });

    const [stdoutText, stderrText, code] = await Promise.all([
        new Response(proc.stdout).text(),
        new Response(proc.stderr).text(),
        waitForExit(proc, requestTimeoutMs),
    ]);

    if (code === exitTimeoutCode)
        throw new Error(`CLI timeout after ${requestTimeoutMs}ms: ${binary} ${args.join(" ")}`);

    return { code, stdout: stripDebugBanner(stdoutText), stderr: stripDebugBanner(stderrText) };
}

export class McpSession
{
    private readonly proc: PipedProcess;
    private readonly stdoutReader: ReadableStreamDefaultReader<Uint8Array>;
    private readonly stderrText: Promise<string>;
    private readonly decoder = new TextDecoder("utf-8");
    private readonly responses = new Map<number, JsonObject>();
    private buffer = "";
    private nextId = firstRequestId;
    private isFirstLine = true;
    private isClosed = false;

    public constructor(binary: string)
    {
        this.proc = Bun.spawn([binary, mcpFlag], {
            env: getChildEnvironment(binary),
            stdin: "pipe",
            stdout: "pipe",
            stderr: "pipe",
        });

        this.stdoutReader = this.proc.stdout.getReader();
        this.stderrText = new Response(this.proc.stderr).text();
    }

    private async readChunk(): Promise<Uint8Array>
    {
        let timer: ReturnType<typeof setTimeout> | undefined;
        const timeoutPromise = new Promise<never>((_, reject) =>
        {
            timer = setTimeout(() =>
            {
                this.proc.kill();
                reject(new Error(`MCP response timeout after ${requestTimeoutMs}ms`));
            }, requestTimeoutMs);
        });

        try
        {
            const chunk = await Promise.race([this.stdoutReader.read(), timeoutPromise]);

            if (chunk.done)
                throw new Error("MCP stdout closed before response");

            return chunk.value;
        }
        finally
        {
            if (timer !== undefined)
                clearTimeout(timer);
        }
    }

    private async readLine(): Promise<string>
    {
        while (true)
        {
            const newlineIndex = this.buffer.indexOf(lineSeparator);

            if (newlineIndex >= 0)
            {
                const line = this.buffer.slice(0, newlineIndex).replace(carriageReturnPattern, "");
                this.buffer = this.buffer.slice(newlineIndex + lineSeparator.length);

                if (this.isFirstLine)
                {
                    expect(line.charAt(0)).toBe(jsonObjectStartByte);
                    this.isFirstLine = false;
                }

                return line;
            }

            this.buffer += this.decoder.decode(await this.readChunk(), { stream: true });
        }
    }

    public async awaitResponse(id: number): Promise<JsonObject>
    {
        const buffered = this.responses.get(id);

        if (buffered !== undefined)
        {
            this.responses.delete(id);
            return buffered;
        }

        while (true)
        {
            const line = await this.readLine();
            const message = JSON.parse(line) as JsonObject;

            if (typeof message.id !== "number")
                throw new Error(`MCP message has no numeric id: ${line}`);

            if (message.id === id)
                return message;

            this.responses.set(message.id, message);
        }
    }

    public async startRequest(method: string, params: JsonObject): Promise<number>
    {
        const id = this.nextId;
        this.nextId += 1;

        this.proc.stdin.write(`${JSON.stringify({ jsonrpc: jsonRpcVersion, id, method, params })}${lineSeparator}`);
        await this.proc.stdin.flush();

        return id;
    }

    public async sendRequest(method: string, params: JsonObject): Promise<JsonObject>
    {
        return this.awaitResponse(await this.startRequest(method, params));
    }

    public async callTool(name: string, toolArguments: JsonObject): Promise<JsonObject>
    {
        return this.awaitResponse(await this.startToolCall(name, toolArguments));
    }

    public async startToolCall(name: string, toolArguments: JsonObject): Promise<number>
    {
        return this.startRequest("tools/call", { _meta: getMcpMeta(), name, arguments: toolArguments });
    }

    public async close(): Promise<{ code: number; stderr: string }>
    {
        if (!this.isClosed)
        {
            this.isClosed = true;
            this.proc.stdin.end();
        }

        const code = await waitForExit(this.proc, closeTimeoutMs);
        let chunk = await this.stdoutReader.read();

        while (!chunk.done)
        {
            this.buffer += this.decoder.decode(chunk.value, { stream: true });
            chunk = await this.stdoutReader.read();
        }

        this.buffer += this.decoder.decode();
        expect(this.buffer).toBe("");
        expect(this.responses.size).toBe(0);

        return { code, stderr: stripDebugBanner(await this.stderrText) };
    }
}
