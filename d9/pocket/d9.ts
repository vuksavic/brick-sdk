// D9 typing core: held buttons and the time go in, text comes out. No drawing, no PocketJS.
// The method is described in ../README.md and pinned by ../cases.txt.

export const B = { U: 1, D: 2, L: 4, R: 8, Y: 16, X: 32, A: 64, B: 128,
  L1: 256, R1: 512, L2: 1024, R2: 2048, SEL: 4096, ST: 8192 } as const;
export const STAR = 10, HASH = 11; // the two symbol keys; keys 0-9 are the digits
// A digit key ends in its digit, a symbol key is pages of four.
export const KEYS: readonly string[] =
  [" \n0", ".,?!1", "abc2", "def3", "ghi4", "jkl5", "mno6", "pqrs7", "tuv8", "wxyz9",
    "'-\":/;\\*~_`|", "(@)#+&=%<$>^[{]}"];
export const MAX = 512; // longest text
export const COLS = 46; // longest line on screen
const TAP_MS = 250; // longest tap of DOWN, and longest gap after it, for the bottom row * 0 #
const MULTI_MS = 800; // a multi-tap letter is final after this long without a press
const CAPS_MS = 400; // two presses of L2 within this long lock the capitals
const HOLD_MS = 400; // hold delete or a cursor button this long and it repeats
const REPEAT_MS = 45; // then this often

export class D9 {
  multi = false;
  key = 5; // aimed key, index into KEYS; 5 at rest
  page = 0; // symbol keys: which four are on the buttons
  shift = false; // next letter is a capital
  caps = false; // shift stays on until the next L2
  private shiftMs = 0; // last press of L2
  private hold: "up" | "down" | "spent" = "up"; // L2: all letters are capitals while it is down. When it is spent, shift ends with it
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
    if (this.hold !== "up" && !(buttons & B.L2)) {
      if (this.hold === "spent") this.shift = false;
      this.hold = "up";
    }
    const keys = !!(buttons & B.ST); // Start turns the D-pad into cursor keys
    this.aim(keys ? 0 : buttons, nowMs);
    if (this.pending >= 0 && nowMs - this.pendingMs >= MULTI_MS) this.pending = -1;
    if (!(buttons & this.repeat) || (!keys && this.repeat < B.Y)) this.repeat = 0;
    else if (nowMs - this.repeatMs >= this.repeatWait) this.edit(this.repeat, nowMs, REPEAT_MS);
    for (let b: number = B.U; b <= B.SEL; b <<= 1) {
      if (!(pressed & b)) continue;
      if (b >= B.Y) this.press(b, nowMs);
      else if (keys) this.edit(b, nowMs, HOLD_MS);
    }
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
      case B.L2:
        this.caps = this.shift && !this.caps && now - this.shiftMs <= CAPS_MS;
        this.hold = this.caps ? "up" : this.shift ? "spent" : "down"; // a slow second tap takes shift back
        this.shift = true;
        this.shiftMs = now;
        break;
      case B.R2: this.add(" "); break;
      case B.SEL: this.multi = !this.multi; break;
    }
  }

  /** Moves the cursor one line up or down, or to the start or end of the text when there is none. */
  private line(down: boolean): void {
    let prev = -1, from = 0, next: number;
    while ((next = nextLine(this.text, from)) >= 0 && next <= this.cursor) [prev, from] = [from, next];
    const to = down ? next : prev;
    if (to < 0) {
      this.cursor = down ? this.text.length : 0;
      return;
    }
    const after = nextLine(this.text, to);
    this.cursor = Math.min(to + this.cursor - from, after < 0 ? this.text.length : after - 1);
  }

  /** Moves the cursor or deletes. Repeats after `wait` if the button stays held. */
  private edit(button: number, now: number, wait: number): void {
    this.pending = -1;
    switch (button) {
      case B.Y: case B.L: this.cursor = Math.max(this.cursor - 1, 0); break;
      case B.X: case B.R: this.cursor = Math.min(this.cursor + 1, this.text.length); break;
      case B.U: case B.D: this.line(button === B.D); break;
      default: if (this.cursor) this.splice(1, ""); // B and L1
    }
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
      if (this.hold === "up" && !this.caps) this.shift = false; // only a letter uses shift up
    }
    if (this.hold !== "up") this.hold = "spent";
    this.splice(0, c);
    return true;
  }
}

/** Where the line after the one starting at `from` starts, or -1 after the last.
 *  A line ends at a new line, after the last space that fits, or where it is full. */
function nextLine(text: string, from: number): number {
  let cut = from + COLS;
  for (let i = from; i < text.length; i++) {
    if (text[i] === "\n") return i + 1;
    if (i === from + COLS) return cut;
    if (text[i] === " ") cut = i + 1;
  }
  return -1;
}

/** Up to `rows` lines with the cursor near the middle, and where in them the cursor is. */
export function view(text: string, cursor: number, rows: number) {
  const lines: string[] = [];
  let at = 0, col = 0;
  for (let from = 0; from >= 0;) {
    if (from <= cursor) [at, col] = [lines.length, cursor - from];
    const next = nextLine(text, from);
    lines.push(text.slice(from, next < 0 ? undefined : next).replace("\n", ""));
    from = next;
  }
  const top = Math.max(Math.min(at - Math.floor(rows / 2), lines.length - rows), 0);
  return { lines: lines.slice(top, top + rows), row: at - top, col };
}
