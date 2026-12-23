#!/usr/bin/env bun
import { writeFileSync } from "node:fs";
import { dirname, join } from "node:path";

const samplesName = "malformed-epoch.md";
const malformedText = "## fixture\n\n| key | type | value |\n| --- | --- | --- |\n| alpha | banana | text |\n";

writeFileSync(join(dirname(process.argv[2]), samplesName), malformedText);
