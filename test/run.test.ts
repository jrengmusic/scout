import { describe, expect, test } from "bun:test";
import { existsSync, readFileSync, symlinkSync } from "node:fs";
import { join } from "node:path";
import {
    cliCases,
    getReportCell,
    maskReport,
    maskText,
    missingReport,
    runBaselineManifest,
    runBaselineReport,
    successExitCode,
    type CliCase,
} from "./cases.ts";
import {
    applyToTempDirectory,
    baselineDir,
    recordBaseline,
    referenceBinary,
    runCli,
    scoutBinary,
    testTimeoutMs,
} from "./lanes.ts";

interface CaseOutcome
{
    code: number;
    stdout: string;
    stderr: string;
    report: string;
}

const zeroZoneKey = "zero";
const changeColumn = "change";
const errorPrefix = "scout: ";
const noReport = "";

function readReport(root: string, reportName: string): string
{
    const reportPath = join(root, reportName);

    return existsSync(reportPath) ? maskReport(readFileSync(reportPath, "utf8")) : missingReport;
}

async function runCase(cliCase: CliCase, binary: string): Promise<CaseOutcome>
{
    return applyToTempDirectory(async (root) =>
    {
        if (cliCase.symbolicLink !== undefined)
            symlinkSync(cliCase.symbolicLink.target, join(root, cliCase.symbolicLink.link));

        const result = await runCli(cliCase.args, root, binary);
        const isVersionMasked = cliCase.maskVersion === true;

        return {
            code: result.code,
            stdout: maskText(result.stdout, root, isVersionMasked),
            stderr: maskText(result.stderr, root, isVersionMasked),
            report: cliCase.report === undefined ? noReport : readReport(root, cliCase.report),
        };
    });
}

describe("CLI and report conformance", () =>
{
    for (const cliCase of cliCases)
    {
        test(cliCase.name, async () =>
        {
            const candidate = await runCase(cliCase, scoutBinary);

            expect(candidate.code).toBe(cliCase.expectedCode);

            if (cliCase.report !== undefined)
            {
                if (cliCase.expectedCode === successExitCode)
                    expect(candidate.report).not.toBe(missingReport);
                else
                    expect(candidate.report).toBe(missingReport);
            }

            if (cliCase.isReferenceExempt === true)
            {
                expect(candidate.stderr.startsWith(errorPrefix)).toBe(true);
            }
            else
            {
                const reference = await runCase(cliCase, referenceBinary);

                if (cliCase.baseline === undefined)
                {
                    expect(candidate).toEqual(reference);
                }
                else
                {
                    if (recordBaseline)
                    {
                        await Bun.write(join(baselineDir, cliCase.baseline), candidate.stdout);
                        expect(recordBaseline).toBe(false);
                    }

                    expect(candidate.stdout).toBe(readFileSync(join(baselineDir, cliCase.baseline), "utf8"));
                    expect(candidate.code).toEqual(reference.code);
                    expect(candidate.stderr).toEqual(reference.stderr);
                    expect(candidate.report).toEqual(reference.report);
                }
            }
        }, testTimeoutMs);
    }

    test("zero baseline median leaves the change cell empty", async () =>
    {
        await applyToTempDirectory(async (root) =>
        {
            const result = await runCli([runBaselineManifest], root, scoutBinary);
            const report = readFileSync(join(root, runBaselineReport), "utf8");

            expect(result.code).toBe(successExitCode);
            expect(getReportCell(report, zeroZoneKey, changeColumn)).toBe("");
        });
    }, testTimeoutMs);
});
