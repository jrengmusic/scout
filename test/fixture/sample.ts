#!/usr/bin/env bun
import { setEmptySamples } from "./manifest.ts";

const modulus = 1000000007;
const alphaSteps = 400000000;
const alphaMultiplier = 31;
const betaSteps = 200000000;
const betaMultiplier = 37;
const gammaSteps = 100000000;
const gammaMultiplier = 41;

function accumulateSteps(steps: number, multiplier: number): number
{
    let accumulator = 0;

    for (let step = 0; step < steps; step += 1)
        accumulator = (accumulator * multiplier + step) % modulus;

    return accumulator;
}

function spinAlpha(): number
{
    return accumulateSteps(alphaSteps, alphaMultiplier);
}

function spinBeta(): number
{
    return accumulateSteps(betaSteps, betaMultiplier);
}

function spinGamma(): number
{
    return accumulateSteps(gammaSteps, gammaMultiplier);
}

const checksum = spinAlpha() + spinBeta() + spinGamma();

process.stdout.write(`${checksum}\n`);
setEmptySamples(process.argv[2]);
