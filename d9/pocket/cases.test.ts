// Runs the shared cases and the checks they cannot express: bun test d9/pocket
import { expect, test } from "bun:test";
import { readFileSync } from "node:fs";
import { B, D9, MAX, tail } from "./d9.ts";

function play(multi: boolean, input: string): string {
  const d9 = new D9();
  d9.multi = multi;
  let held = 0, now = 0;
  d9.step(held, now);
  for (const word of input.split(/ +/)) {
    if (/^\d+$/.test(word)) {
      d9.step(held, (now += Number(word)));
      continue;
    }
    const bit = B[word.replace(/^[+-]/, "") as keyof typeof B];
    if (!bit) throw new Error(`unknown word ${word}`);
    if (word[0] !== "-") d9.step((held |= bit), (now += 16));
    if (word[0] !== "+") d9.step((held &= ~bit), (now += 16));
  }
  return d9.text;
}

let cases = 0;
readFileSync(`${import.meta.dir}/../cases.txt`, "utf8").split("\n").forEach((line, i) => {
  if (!line || line.startsWith("#")) return;
  const m = /^(chord|multi) \| (.*?) +\| "(.*)"$/.exec(line);
  if (!m) throw new Error(`line ${i + 1}: cannot parse: ${line}`);
  cases++;
  test(`line ${i + 1}: ${m[1]} ${m[2]}`, () => expect(play(m[1] === "multi", m[2])).toBe(m[3]));
});
test("all cases were read", () => expect(cases).toBe(50));

test("held A on the first step does not type", () => {
  const d9 = new D9();
  d9.step(B.A, 0);
  expect(d9.text).toBe("");
  d9.step(0, 16);
  d9.step(B.A, 32);
  expect(d9.text).toBe("l");
});

test("same-step aim and press uses the new aim", () => {
  const d9 = new D9();
  d9.step(0, 0);
  d9.step(B.U | B.Y, 16);
  expect(d9.text).toBe("a");
});

test("text stops at 512 and backspace still works", () => {
  const d9 = new D9();
  d9.step(0, 0);
  for (let i = 0; i < 600; i++) {
    d9.step(B.Y, 32 * i + 16);
    d9.step(0, 32 * i + 32);
  }
  expect(d9.text.length).toBe(MAX);
  d9.multi = true; // a letter that did not fit must not become pending, or cycling would replace the last one
  d9.step(B.U, 29000);
  d9.step(B.U | B.A, 29016);
  d9.step(B.U, 29032);
  d9.step(B.U | B.A, 29048);
  expect(d9.text).toBe("j".repeat(MAX));
  d9.step(B.L1, 30000);
  expect(d9.text.length).toBe(511);
});

test("tail keeps the newest lines and the caret", () => {
  const lines = tail("j".repeat(511), 46, 4); // 511 + caret = 11 * 46 + 6
  expect(lines.length).toBe(4);
  expect(lines[0].length).toBe(46);
  expect(lines[3]).toBe("jjjjj_");
  expect(tail("", 46, 4)).toEqual(["_"]);
});
