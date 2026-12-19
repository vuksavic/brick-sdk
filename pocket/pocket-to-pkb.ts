// Writes one variant of a .pocket package as a PocketJS bundle (.pkb), the
// file pocket-trimui-brick loads. Usage:
//   bun pocket-to-pkb.ts <pocket-shell checkout> <in.pocket> <target id> <out.pkb>
import { readFileSync, writeFileSync } from "node:fs";
import { resolve } from "node:path";

const [shell, input, target, output] = process.argv.slice(2);
if (!shell || !input || !target || !output) throw new Error("usage: pocket-to-pkb.ts <pocket-shell> <in.pocket> <target> <out.pkb>");
const { decodePocketPackage } = await import(resolve(shell, "runtime/spec/pocket-package.ts"));
const { bundleOfVariant } = await import(resolve(shell, "runtime/package/bundle.ts"));
const pkg = decodePocketPackage(new Uint8Array(readFileSync(input)));
const variant = pkg.variants.find((v: { target: string }) => v.target === target);
if (!variant) throw new Error(`${input}: no ${target} variant (has ${pkg.variants.map((v: { target: string }) => v.target).join(", ")})`);
writeFileSync(output, bundleOfVariant(variant));
