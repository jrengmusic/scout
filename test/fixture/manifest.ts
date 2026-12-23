import { readFileSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";

const sectionHeadingPrefix = "## ";
export const gridRowPrefix = "|";
const gridCellSeparator = "|";
const emptySamplesText = "";
export const lineSeparator = "\n";

export function getRowCells(line: string): string[]
{
    return line.split(gridCellSeparator).slice(1, -1).map((cell) => cell.trim());
}

export function getManifestValue(manifestText: string, sectionTitle: string, key: string): string
{
    const lines = manifestText.split(lineSeparator);
    const headingIndex = lines.indexOf(`${sectionHeadingPrefix}${sectionTitle}`);

    if (headingIndex < 0)
        throw new Error(`manifest has no section: ${sectionTitle}`);

    const sectionLines = lines.slice(headingIndex + 1);
    const nextHeadingIndex = sectionLines.findIndex((line) => line.startsWith(sectionHeadingPrefix));
    const bodyLines = nextHeadingIndex < 0 ? sectionLines : sectionLines.slice(0, nextHeadingIndex);
    const row = bodyLines
        .filter((line) => line.startsWith(gridRowPrefix))
        .map(getRowCells)
        .find((cells) => cells[0] === key);

    if (row === undefined)
        throw new Error(`manifest has no key: ${sectionTitle} ${key}`);

    return row[row.length - 1];
}

export function setEmptySamples(manifestPath: string): void
{
    const samplesName = getManifestValue(readFileSync(manifestPath, "utf8"), "run", "samples");
    writeFileSync(join(dirname(manifestPath), samplesName), emptySamplesText);
}
