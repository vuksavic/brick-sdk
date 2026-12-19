// D9 typing core: held buttons and the time go in, text comes out. No drawing, no PocketJS.
// The method is described in ../README.md and pinned by ../cases.txt.

export const B = { U: 1, D: 2, L: 4, R: 8, Y: 16, X: 32, A: 64, B: 128,
  L1: 256, R1: 512, L2: 1024, R2: 2048, SEL: 4096 } as const;
// index = digit
export const KEYS: readonly string[] =
  [" 0", ".,?!1", "abc2", "def3", "ghi4", "jkl5", "mno6", "pqrs7", "tuv8", "wxyz9"];
export const MAX = 512;
const ZERO_MS = 250; // longest first tap of DOWN, and longest gap after it, for key 0
const MULTI_MS = 800; // a multi-tap letter is final after this long without a press

export class D9 {
  multi = false;
  key = 5; // aimed key, 0-9; 5 at rest
  shift = false; // next letter is a capital
  pending = -1; // multi-tap: index into KEYS[key], -1 when none
  text = "";

  private held = ~0; // buttons already down on the first step are not new presses
  private pad = 5; // D-pad as a keypad digit: 8 is exactly DOWN, 5 is rest
  private tap: "none" | "held" | "done" = "none"; // progress of the first DOWN tap for key 0
  private tapMs = 0; // when `tap` last changed
  private pendingMs = 0; // last press of the pending letter
  pendingUpper = false; // the pending letter was typed with shift

  /** Call on every input change and once per frame. */
  step(buttons: number, nowMs: number): void {
    const pressed = buttons & ~this.held;
    this.held = buttons;
    this.aim(buttons, nowMs);
    if (this.pending >= 0 && nowMs - this.pendingMs >= MULTI_MS) this.pending = -1;
    for (let b: number = B.Y; b <= B.SEL; b <<= 1) if (pressed & b) this.press(b, nowMs);
  }

  private aim(b: number, now: number): void {
    const bit = (mask: number) => (b & mask ? 1 : 0);
    const pad = 5 + bit(B.R) - bit(B.L) + 3 * (bit(B.D) - bit(B.U));
    if (pad === this.pad) return;
    const quick = now - this.tapMs <= ZERO_MS;
    let key = pad;
    if (this.pad === 5 && pad === 8 && this.tap === "done" && quick) {
      key = 0;
      this.tap = "none";
    } else if (this.pad === 5 && pad === 8) {
      this.tap = "held";
    } else if (this.pad === 8 && pad === 5 && this.tap === "held" && quick) {
      this.tap = "done";
    } else {
      this.tap = "none";
    }
    this.tapMs = now;
    this.pad = pad;
    if (key !== this.key) this.pending = -1;
    this.key = key;
  }

  private press(button: number, now: number): void {
    const k = KEYS[this.key];
    this.tap = "none";
    if (button === B.A && this.multi) {
      if (this.pending >= 0) {
        this.pending = (this.pending + 1) % k.length;
        const c = k[this.pending];
        this.text = this.text.slice(0, -1) + (this.pendingUpper ? c.toUpperCase() : c);
      } else if (this.add(k[0])) {
        this.pending = 0;
        this.pendingUpper = !this.text.endsWith(k[0]);
      }
      this.pendingMs = now;
      return;
    }
    this.pending = -1;
    switch (button) {
      case B.Y: case B.X: case B.A: case B.B: {
        const c = k[[B.Y, B.X, B.A, B.B].indexOf(button as 16 | 32 | 64 | 128)];
        if (!this.multi && c) this.add(c);
        break;
      }
      case B.L1: this.text = this.text.slice(0, -1); break;
      case B.R1: this.add(k[k.length - 1]); break;
      case B.L2: this.shift = !this.shift; break;
      case B.R2: this.add(" "); break;
      case B.SEL: this.multi = !this.multi; break;
    }
  }

  /** Returns false when the text is full. */
  private add(c: string): boolean {
    if (this.text.length === MAX) return false;
    if (this.shift && c.toUpperCase() !== c) {
      c = c.toUpperCase();
      this.shift = false; // only a letter uses shift up
    }
    this.text += c;
    return true;
  }
}

/** Splits text + "_" every `cols` characters and returns the last `rows` lines. */
export function tail(text: string, cols: number, rows: number): string[] {
  const all = text + "_", lines: string[] = [];
  for (let at = 0; at < all.length; at += cols) lines.push(all.slice(at, at + cols));
  return lines.slice(-rows);
}
