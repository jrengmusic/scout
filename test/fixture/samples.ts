#!/usr/bin/env bun
import { existsSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { getManifestValue } from "./manifest.ts";

interface EpochSet
{
    alpha: string;
    beta: string;
}

const epochCounterName = "samples-epoch.txt";
const firstEpochNumber = 0;
const secondEpochNumber = 1;
const epochStep = 1;
const epochSets: EpochSet[] = [
    { alpha: "120", beta: "1.06417583e8" },
    { alpha: "150", beta: "1.12e8" },
    { alpha: "90", beta: "9.8e7" },
    { alpha: "130", beta: "1.03e8" },
    { alpha: "100", beta: "1.21e8" },
    { alpha: "140", beta: "9.1e7" },
];
const singleCallCount = "1";
const zeroValue = "0";
const droppedValue = "0";
const deltaValue = "2.5e7";
const gammaValue = "6.0790999e7";
const binsPerOctave = 64;
const octaveCount = 40;
const binCount = binsPerOctave * octaveCount;
const binSeparator = ", ";
const gammaBinCounts = new Map<number, number>([
    [645, 3],
    [1287, 4],
    [1921, 2],
]);
const gridPadding = 2;
const zoneHeader = ["key", "type", "value", "calls", "unit", "bins"];
const runHeader = ["key", "type", "value"];
const runRows = [["build type", "string", "Release"]];

function makeGridTable(header: string[], rows: string[][]): string[]
{
    const widths = header.map((cell, index) => Math.max(cell.length, ...rows.map((row) => row[index].length)));
    const border = `+${widths.map((width) => "-".repeat(width + gridPadding)).join("+")}+`;
    const headerBorder = border.replaceAll("-", "=");
    const formatRow = (cells: string[]): string => `|${cells.map((cell, index) => ` ${cell.padEnd(widths[index])} `).join("|")}|`;

    return [border, formatRow(header), headerBorder, ...rows.flatMap((row) => [formatRow(row), border])];
}

function makeBinsText(): string
{
    const bins = Array.from({ length: binCount }, (_, index) => gammaBinCounts.get(index) ?? 0);

    return bins.join(binSeparator);
}

function makeSamplesText(epochSet: EpochSet, isSecondEpoch: boolean): string
{
    const gammaCallCount = [...gammaBinCounts.values()].reduce((sum, count) => sum + count, 0);
    const zoneRows = [
        ["alpha", "int", epochSet.alpha, singleCallCount, "ns", ""],
        ["beta", "float", epochSet.beta, singleCallCount, "ns", ""],
        ["zero", "int", zeroValue, singleCallCount, "ns", ""],
        ["gamma", "float", gammaValue, String(gammaCallCount), "ns", makeBinsText()],
        ["dropped", "int", droppedValue, singleCallCount, "count", ""],
        ...(isSecondEpoch ? [["delta", "float", deltaValue, singleCallCount, "ns", ""]] : []),
    ];

    return [
        "## fixture",
        "",
        ...makeGridTable(zoneHeader, zoneRows),
        "",
        "## run",
        "",
        ...makeGridTable(runHeader, runRows),
        "",
    ].join("\n");
}

const manifestPath = process.argv[2];
const manifestFolder = dirname(manifestPath);
const samplesPath = join(manifestFolder, getManifestValue(readFileSync(manifestPath, "utf8"), "run", "samples"));
const counterPath = join(manifestFolder, epochCounterName);
const epochNumber = existsSync(counterPath) ? Number(readFileSync(counterPath, "utf8")) : firstEpochNumber;

writeFileSync(samplesPath, makeSamplesText(epochSets[epochNumber % epochSets.length], epochNumber === secondEpochNumber));
writeFileSync(counterPath, `${epochNumber + epochStep}\n`);
