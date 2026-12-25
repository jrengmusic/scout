import { getRowCells, gridRowPrefix, lineSeparator } from "./fixture/manifest.ts";

export type JsonObject = Record<string, unknown>;

export interface CliCase
{
    name: string;
    args: string[];
    expectedCode: number;
    maskVersion?: boolean;
    symbolicLink?: { link: string; target: string };
    report?: string;
    baseline?: string;
    isReferenceExempt?: true;
}

interface ReportTable
{
    header: string[];
    rows: string[][];
    lines: string[];
}

type ReportBlock = { type: "line"; line: string } | { type: "table"; table: ReportTable };

export const successExitCode = 0;
const failureExitCode = 1;
const rootMask = "<root>";
export const missingReport = "<missing>";

const maskedCell = "<masked>";
const commitMask = "<commit>";
const versionPattern = /(?<=scout 0\.0\.1 \()[^)]+(?=\))/g;
const categoryPattern = /"([^"]*)"/g;
const numericPattern = /^[\d.e+,\- ]+$/;
const timingKeys = new Set(["epoch", "user", "system"]);
const keptColumns = new Set(["key", "type", "calls", "unit"]);
const datePrefix = "date: ";
const datePattern = /^date: \d{2}-\d{2}-\d{4} \d{2}:\d{2}$/;
const maskedDateLine = `${datePrefix}${maskedCell}`;
const axisPrefix = "x-axis ";
const barPrefix = "bar [";
const barItemSeparator = ", ";
const gridBorderPrefix = "+";
const continuationKeyCell = "";
const cellJoiner = " | ";
const continuationJoiner = " ";
export const runBaselineManifest = "run-baseline.md";
export const runBaselineReport = "run-base-report.md";

export const cliCases: CliCase[] = [
    { name: "no argument", args: [], expectedCode: successExitCode, baseline: "help.txt" },
    { name: "--help", args: ["--help"], expectedCode: successExitCode, baseline: "help.txt" },
    { name: "manifest --help", args: ["echo.md", "--help"], expectedCode: successExitCode, baseline: "help.txt" },
    { name: "--version", args: ["--version"], expectedCode: successExitCode, maskVersion: true },
    { name: "manifest --version", args: ["echo.md", "--version"], expectedCode: successExitCode, maskVersion: true },
    { name: "missing manifest", args: ["missing.md"], expectedCode: failureExitCode, baseline: "help.txt" },
    { name: "unknown second argument", args: ["echo.md", "extra"], expectedCode: failureExitCode },
    { name: "toolchain echo", args: ["echo.md"], expectedCode: successExitCode },
    { name: "toolchain fail", args: ["fail.md"], expectedCode: failureExitCode },
    { name: "toolchain command cannot start", args: ["absent-command.md"], expectedCode: failureExitCode },
    { name: "quoted span", args: ["quoted.md"], expectedCode: successExitCode },
    { name: "symbolic link", args: ["link.md"], expectedCode: successExitCode, symbolicLink: { link: "link.md", target: "echo.md" } },
    { name: "toolchain without flag column", args: ["no-flag.md"], expectedCode: failureExitCode },
    { name: "blank toolchain command", args: ["blank-command.md"], expectedCode: failureExitCode, isReferenceExempt: true },
    { name: "sample out of range", args: ["sample-range.md"], expectedCode: failureExitCode },
    { name: "command exits 3", args: ["exit3.md"], expectedCode: failureExitCode, report: "exit3-report.md" },
    { name: "command writes no samples", args: ["silent.md"], expectedCode: failureExitCode, report: "silent-report.md" },
    { name: "missing baseline", args: ["missing-baseline.md"], expectedCode: failureExitCode, report: "missing-report.md" },
    { name: "malformed samples", args: ["malformed-samples.md"], expectedCode: failureExitCode, report: "malformed-report.md", isReferenceExempt: true },
    { name: "epochs out of range", args: ["epochs-range.md"], expectedCode: failureExitCode, report: "epochs-range-report.md", isReferenceExempt: true },
    { name: "report without baseline", args: ["run.md"], expectedCode: successExitCode, report: "run-report.md" },
    { name: "report with baseline", args: [runBaselineManifest], expectedCode: successExitCode, report: runBaselineReport },
    { name: "report from empty samples", args: ["empty.md"], expectedCode: successExitCode, report: "empty-report.md" },
    { name: "report in a new folder", args: ["new-folder.md"], expectedCode: successExitCode, report: "new-folder/report.md" },
    { name: "report cannot be written", args: ["blocked-output.md"], expectedCode: failureExitCode, report: "echo.md/report.md" },
    { name: "long samples cell", args: ["long-samples.md"], expectedCode: successExitCode, report: "long-report.md" },
];

function maskVersion(text: string): string
{
    return text.replace(versionPattern, commitMask);
}

export function maskText(text: string, root: string, isVersionMasked: boolean): string
{
    const rooted = text.replaceAll(root, rootMask);

    return isVersionMasked ? maskVersion(rooted) : rooted;
}

function isGridLine(line: string): boolean
{
    return line.startsWith(gridRowPrefix) || line.startsWith(gridBorderPrefix);
}

function mergeContinuation(previous: string[], continuation: string[]): string[]
{
    return previous.map((cell, index) => [cell, continuation[index]]
        .filter((part) => part !== undefined && part.length > 0)
        .join(continuationJoiner));
}

function getMergedRows(gridRows: string[][]): string[][]
{
    const merged: string[][] = [];

    for (const cells of gridRows)
    {
        const previous = merged.at(-1);

        if (previous !== undefined && cells[0] === continuationKeyCell)
            merged[merged.length - 1] = mergeContinuation(previous, cells);
        else
            merged.push(cells);
    }

    return merged;
}

function getGridBlocks(gridLines: string[]): ReportBlock[]
{
    const merged = getMergedRows(gridLines.filter((line) => line.startsWith(gridRowPrefix)).map((line) => getRowCells(line)));
    const header = merged[0];

    return header === undefined ? [] : [{ type: "table", table: { header, rows: merged.slice(1), lines: gridLines } }];
}

function getReportBlocks(text: string): ReportBlock[]
{
    const blocks: ReportBlock[] = [];
    let gridLines: string[] = [];

    for (const line of text.split(lineSeparator))
    {
        if (isGridLine(line))
        {
            gridLines.push(line);
        }
        else
        {
            blocks.push(...getGridBlocks(gridLines), { type: "line", line });
            gridLines = [];
        }
    }

    blocks.push(...getGridBlocks(gridLines));

    return blocks;
}

function isMaskedCell(column: string, cell: string): boolean
{
    return !keptColumns.has(column) && numericPattern.test(cell);
}

function maskRow(header: string[], cells: string[]): string[]
{
    return timingKeys.has(cells[0])
        ? cells.map((cell, index) => (isMaskedCell(header[index], cell) ? maskedCell : cell))
        : cells;
}

function hasTimingRow(table: ReportTable): boolean
{
    return table.rows.some((cells) => timingKeys.has(cells[0]));
}

function formatTable(table: ReportTable): string[]
{
    return hasTimingRow(table)
        ? [table.header, ...table.rows.map((cells) => maskRow(table.header, cells))]
            .map((cells) => cells.map((cell) => (numericPattern.test(cell) ? cell.replaceAll(continuationJoiner, "") : cell)))
            .map((cells) => `| ${cells.join(cellJoiner)} |`)
        : table.lines;
}

function getCategories(axisLine: string): string[]
{
    return [...axisLine.matchAll(categoryPattern)].map((match) => match[1]);
}

function maskBarItems(items: string, categories: string[]): string
{
    return items
        .split(barItemSeparator)
        .map((item, index) => (timingKeys.has(categories[index]) && numericPattern.test(item) ? maskedCell : item))
        .join(barItemSeparator);
}

function maskLine(line: string, categories: string[]): string
{
    if (datePattern.test(line))
        return maskedDateLine;

    if (line.startsWith(barPrefix))
        return `${barPrefix}${maskBarItems(line.slice(barPrefix.length, -1), categories)}]`;

    return line;
}

export function maskReport(text: string): string
{
    const outputLines: string[] = [];
    let categories: string[] = [];

    for (const block of getReportBlocks(text))
    {
        if (block.type === "table")
        {
            outputLines.push(...formatTable(block.table));
        }
        else
        {
            if (block.line.startsWith(axisPrefix))
                categories = getCategories(block.line);

            outputLines.push(maskLine(block.line, categories));
        }
    }

    return outputLines.join(lineSeparator);
}

export function getReportCell(text: string, key: string, column: string): string | undefined
{
    const tables = getReportBlocks(text).flatMap((block) => (block.type === "table" ? [block.table] : []));

    return tables
        .filter((table) => table.header.includes(column))
        .flatMap((table) => table.rows
            .filter((cells) => cells[0] === key)
            .map((cells) => cells[table.header.indexOf(column)]))
        .at(0);
}
