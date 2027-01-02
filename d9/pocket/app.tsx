// D9 typing screen for the TrimUI Brick: shows the aimed key and the text it types.
// The rules live in d9.ts; this file reads the buttons and draws.
import { createMemo, createSignal, For, Show } from "solid-js";
import { Text, View } from "@pocketjs/framework/components";
import { onFrame } from "@pocketjs/framework/lifecycle";
import { BTN } from "@pocketjs/framework/input";
import { virtualNow } from "@pocketjs/framework/clock";
import { B, D9, HASH, KEYS, STAR, view } from "./d9.ts";

// PocketJS names the face buttons by position: SQUARE is the left one, printed Y on the Brick.
const MAP: readonly (readonly [number, number])[] = [
  [BTN.UP, B.U], [BTN.DOWN, B.D], [BTN.LEFT, B.L], [BTN.RIGHT, B.R],
  [BTN.SQUARE, B.Y], [BTN.TRIANGLE, B.X], [BTN.CIRCLE, B.A], [BTN.CROSS, B.B],
  [BTN.LTRIGGER, B.L1], [BTN.RTRIGGER, B.R1], [BTN.ZL, B.L2], [BTN.ZR, B.R2], [BTN.SELECT, B.SEL], [BTN.START, B.ST],
];

// The build collects class names from whole string literals, so positions are written out. Same order as KEYS.
const KEY_AT = [
  "absolute left-[122] top-[290]",
  "absolute left-[16] top-[140]", "absolute left-[122] top-[140]", "absolute left-[228] top-[140]",
  "absolute left-[16] top-[190]", "absolute left-[122] top-[190]", "absolute left-[228] top-[190]",
  "absolute left-[16] top-[240]", "absolute left-[122] top-[240]", "absolute left-[228] top-[240]",
  "absolute left-[16] top-[290]", "absolute left-[228] top-[290]",
];
// In character order: left, top, right, bottom.
const FACE = [
  ["Y", "absolute left-[348] top-[190]"], ["X", "absolute left-[398] top-[140]"],
  ["A", "absolute left-[448] top-[190]"], ["B", "absolute left-[398] top-[240]"],
] as const;
const EDIT = ["←", "→", "type", "del"]; // multi-tap, same order
const ROWS = [
  "absolute left-[24] top-[44]", "absolute left-[24] top-[64]",
  "absolute left-[24] top-[84]", "absolute left-[24] top-[104]",
];

const glyph = (c: string, upper: boolean) => (c === " " ? "sp" : c === "\n" ? "↩" : upper ? c.toUpperCase() : c);

export default function App() {
  const d9 = new D9();
  const [multi, setMulti] = createSignal(d9.multi);
  const [key, setKey] = createSignal(d9.key);
  const [page, setPage] = createSignal(d9.page);
  const [shift, setShift] = createSignal(d9.shift);
  const [caps, setCaps] = createSignal(d9.caps);
  const [pending, setPending] = createSignal(d9.pending);
  const [pendingUpper, setPendingUpper] = createSignal(d9.pendingUpper);
  const [text, setText] = createSignal(d9.text);
  const [cursor, setCursor] = createSignal(d9.cursor);
  onFrame((buttons) => {
    let bits = 0;
    for (const [mask, bit] of MAP) if (buttons & mask) bits |= bit;
    d9.step(bits, virtualNow() * 1000);
    setMulti(d9.multi);
    setKey(d9.key);
    setPage(d9.page);
    setShift(d9.shift);
    setCaps(d9.caps);
    setPending(d9.pending);
    setPendingUpper(d9.pendingUpper);
    setText(d9.text);
    setCursor(d9.cursor);
  });

  const shownText = createMemo(() => view(text(), cursor(), 4));
  const label = (d: number) =>
    d === STAR || d === HASH ? `${d === STAR ? "*" : "#"} ${KEYS[d].slice(0, 4)}`
    : d ? `${d} ${glyph(KEYS[d].slice(0, -1), shift())}` : "0 sp ↩";
  // Where the characters on screen start in the key: a symbol key shows four at a time.
  const from = () => (key() < STAR ? 0 : pending() >= 0 ? pending() - (pending() % 4) : 4 * page());
  const shown = () => [...KEYS[key()]].slice(from(), key() < STAR ? undefined : from() + 4);
  const cycle = () => {
    const upper = pending() >= 0 ? pendingUpper() : shift();
    return shown().map((c, i) => (from() + i === pending() ? `[${glyph(c, upper)}]` : glyph(c, upper))).join(" ");
  };

  return (
    <View class="relative w-full h-full bg-[#0a0a0a]">
      <Text class="absolute left-[16] top-[10] text-base font-mono text-white">
        {`D9  ${multi() ? "multi-tap" : "chorded"}${caps() ? "  caps" : shift() ? "  shift" : ""}`}
      </Text>
      <Text class="absolute left-[300] top-[12] text-xs font-mono text-[#a3a3a3]">{"Select: mode  Menu: quit"}</Text>

      <View class="absolute left-[16] top-[36] w-[480] h-[92] bg-[#171717]" />
      <For each={ROWS}>
        {(at, i) => (
          <View class={at}>
            <Text class="text-base font-mono text-white">{shownText().lines[i()] ?? ""}</Text>
          </View>
        )}
      </For>
      {/* the cursor, between two characters; one is 10 wide */}
      <View class="absolute w-[1] h-[18] bg-white" style={{ insetL: 24 + 10 * shownText().col, insetT: 45 + 20 * shownText().row }} />

      <For each={KEY_AT}>
        {(at, d) => (
          <View class={at}>
            <View class={key() === d() ? "w-[100] h-[44] bg-[#737373] items-center justify-center" : "w-[100] h-[44] bg-[#262626] items-center justify-center"}>
              <Text class="text-base font-mono text-white">{label(d())}</Text>
            </View>
          </View>
        )}
      </For>

      <For each={FACE}>
        {([name, at], i) => (
          <View class={at}>
            <View class="w-[44] h-[44] pt-[3] bg-[#262626] flex-col items-center">
              <Text class="text-xs font-mono text-[#a3a3a3]">{name}</Text>
              <Text class="text-base font-mono text-white">
                {multi() ? EDIT[i()] : glyph(shown()[i()] ?? "", shift())}
              </Text>
            </View>
          </View>
        )}
      </For>

      <Show when={multi()}>
        <Text class="absolute left-[340] top-[300] text-base font-mono text-white">{cycle()}</Text>
      </Show>
      <Text class="absolute left-[16] top-[352] text-xs font-mono text-[#a3a3a3]">{`L1 delete  R1 ${key() < STAR ? "digit" : "more "}  L2 ${caps() ? "CAPS " : "shift"}  R2 space  Start+D-pad cursor`}</Text>
    </View>
  );
}
