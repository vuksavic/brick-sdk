// D9 typing core: held buttons and the time go in, text comes out. No drawing, no PocketJS.
// The method is described in ../README.md and pinned by ../cases.txt.

export const B = { U: 1, D: 2, L: 4, R: 8, Y: 16, X: 32, A: 64, B: 128,
  L1: 256, R1: 512, L2: 1024, R2: 2048, SEL: 4096 } as const;
export const STAR = 10, HASH = 11; // the two symbol keys; keys 0-9 are the digits
// A digit key ends in its digit, a symbol key is pages of four.
export const KEYS: readonly string[] =
  [" 0", ".,?!1", "abc2", "def3", "ghi4", "jkl5", "mno6", "pqrs7", "tuv8", "wxyz9",
    "'-\":/;\\*~_`|", "(@)#+&=%<$>^[{]}"];
export const MAX = 512;
const TAP_MS = 250; // longest tap of DOWN, and longest gap after it, for the bottom row * 0 #
const MULTI_MS = 800; // a multi-tap letter is final after this long without a press
const HOLD_MS = 400; // hold delete or a cursor button this long and it repeats
const REPEAT_MS = 45; // then this often

export class D9 {
  multi = false;
  key = 5; // aimed key, index into KEYS; 5 at rest
  page = 0; // symbol keys: which four are on the buttons
  shift = false; // next letter is a capital
  pending = -1; // multi-tap: index into KEYS[key], -1 when none
  text = "";
  cursor = 0; // typing and deleting happen before text[cursor]

  private held = ~0; // buttons already down on the first step are not new presses
  private pad = 5; // D-pad as a keypad digit: 8 is exactly DOWN, 5 is rest
  private low = false; // D-pad is on the bottom row, until it is released
  private tap: "none" | "held" | "done" | "held2" | "done2" = "none"; // quick DOWN taps so far
  private tapMs = 0; // when `tap` last changed
  private pendingMs = 0; // last press of the pending letter
  pendingUpper = false; // the pending letter was typed with shift
  private repeat = 0; // the held button that repeats, 0 when none
  private repeatMs = 0; // when it last acted
  private repeatWait = 0; // ms until it acts again

  /** Call once per frame with the buttons held now. */
  step(buttons: number, nowMs: number): void {
    const pressed = buttons & ~this.held;
    this.held = buttons;
    this.aim(buttons, nowMs);
    if (this.pending >= 0 && nowMs - this.pendingMs >= MULTI_MS) this.pending = -1;
    if (!(buttons & this.repeat)) this.repeat = 0;
    else if (nowMs - this.repeatMs >= this.repeatWait) this.edit(this.repeat, nowMs, REPEAT_MS);
    for (let b: number = B.Y; b <= B.SEL; b <<= 1) if (pressed & b) this.press(b, nowMs);
  }

  private aim(b: number, now: number): void {
    const bit = (mask: number) => (b & mask ? 1 : 0);
    const x = bit(B.R) - bit(B.L), y = bit(B.D) - bit(B.U), pad = 5 + x + 3 * y;
    if (pad === this.pad) return;
    const quick = now - this.tapMs <= TAP_MS;
    let key = pad, tap: typeof this.tap = "none";
    if (pad === 5) {
      if (quick && this.tap === "held") tap = "done";
      if (quick && this.tap === "held2") tap = "done2";
      this.low = false;
    } else if (quick && this.tap === "done" && y >= 0) {
      if (y) this.low = true;
      tap = pad === 8 ? "held2" : y ? "none" : "done"; // LEFT or RIGHT may land before DOWN
    } else if (quick && this.tap === "done2" && x) {
      this.low = true;
    } else if (this.pad === 5 && pad === 8) {
      tap = "held";
    }
    if (tap !== this.tap) this.tapMs = now;
    this.tap = tap;
    this.pad = pad;
    if (this.low && y >= 0) key = x < 0 ? STAR : x ? HASH : 0;
    if (key !== this.key) {
      this.pending = -1;
      this.page = 0;
    }
    this.key = key;
  }

  private press(button: number, now: number): void {
    const k = KEYS[this.key];
    this.tap = "none";
    this.repeat = 0;
    if (button === B.A && this.multi) {
      if (this.pending >= 0) {
        this.pending = (this.pending + 1) % k.length;
        const c = k[this.pending];
        this.splice(1, this.pendingUpper ? c.toUpperCase() : c);
      } else if (this.add(k[4 * this.page])) {
        this.pending = 4 * this.page;
        this.pendingUpper = this.text[this.cursor - 1] !== k[this.pending];
      }
      this.pendingMs = now;
      return;
    }
    this.pending = -1;
    if (button & (this.multi ? B.Y | B.X | B.B | B.L1 : B.L1)) return this.edit(button, now, HOLD_MS);
    switch (button) {
      case B.Y: case B.X: case B.A: case B.B: {
        const c = k[4 * this.page + [B.Y, B.X, B.A, B.B].indexOf(button as 16 | 32 | 64 | 128)];
        if (c) this.add(c);
        break;
      }
      case B.R1:
        if (this.key >= STAR) this.page = (this.page + 1) % (k.length / 4);
        else this.add(k[k.length - 1]);
        break;
      case B.L2: this.shift = !this.shift; break;
      case B.R2: this.add(" "); break;
      case B.SEL: this.multi = !this.multi; break;
    }
  }

  /** Y and X move the cursor left and right, B and L1 delete. Repeats after `wait` if the button stays held. */
  private edit(button: number, now: number, wait: number): void {
    this.pending = -1;
    if (button === B.X) this.cursor = Math.min(this.cursor + 1, this.text.length);
    else if (button === B.Y) this.cursor = Math.max(this.cursor - 1, 0);
    else if (this.cursor) this.splice(1, "");
    this.repeat = button;
    this.repeatMs = now;
    this.repeatWait = wait;
  }

  /** Replaces the `n` characters before the cursor with `s`. */
  private splice(n: number, s: string): void {
    const before = this.text.slice(0, this.cursor - n) + s;
    this.text = before + this.text.slice(this.cursor);
    this.cursor = before.length;
  }

  /** Returns false when the text is full. */
  private add(c: string): boolean {
    if (this.text.length === MAX) return false;
    if (this.shift && c.toUpperCase() !== c) {
      c = c.toUpperCase();
      this.shift = false; // only a letter uses shift up
    }
    this.splice(0, c);
    return true;
  }
}

/** Splits the text every `cols` characters and returns up to `rows` lines: the last ones, or from the
 *  cursor's line when that is further up. `row` and `col` are where in them the cursor is. */
export function view(text: string, cursor: number, cols: number, rows: number) {
  const lines: string[] = [], at = Math.floor(cursor / cols);
  for (let from = 0; from <= text.length; from += cols) lines.push(text.slice(from, from + cols));
  const top = Math.min(at, Math.max(lines.length - rows, 0));
  return { lines: lines.slice(top, top + rows), row: at - top, col: cursor % cols };
}
