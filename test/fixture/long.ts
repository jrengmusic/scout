#!/usr/bin/env bun

const lineCount = 2000;
const lineWidth = 100;
const lineText = "x".repeat(lineWidth);

for (let line = 0; line < lineCount; line += 1)
    process.stdout.write(`${lineText}\n`);
