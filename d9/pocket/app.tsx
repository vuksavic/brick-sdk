// D9 typing screen for the TrimUI Brick: shows the aimed key and the text it types.
// The rules live in d9.ts; this file reads the buttons and draws.
import { createMemo, createSignal, For, Show } from "solid-js";
import { Text, View } from "@pocketjs/framework/components";
import { onFrame } from "@pocketjs/framework/lifecycle";
import { BTN } from "@pocketjs/framework/input";
import { virtualNow } from "@pocketjs/framework/clock";
import { B, D9, KEYS, tail } from "./d9.ts";

// PocketJS names the face buttons by position: SQUARE is the left one, printed Y on the Brick.
const MAP: readonly (readonly [number, number])[] = [
  [BTN.UP, B.U], [BTN.DOWN, B.D], [BTN.LEFT, B.L], [BTN.RIGHT, B.R],
  [BTN.SQUARE, B.Y], [BTN.TRIANGLE, B.X], [BTN.CIRCLE, B.A], [BTN.CROSS, B.B],
  [BTN.LTRIGGER, B.L1], [BTN.RTRIGGER, B.R1], [BTN.ZL, B.L2], [BTN.ZR, B.R2], [BTN.SELECT, B.SEL],
];

// The build collects class names from whole string literals, so positions are written out. Index = digit.
const KEY_AT = [
  "absolute left-[122] top-[290]",
  "absolute left-[16] top-[140]", "absolute left-[122] top-[140]", "absolute left-[228] top-[140]",
  "absolute left-[16] top-[190]", "absolute left-[122] top-[190]", "absolute left-[228] top-[190]",
  "absolute left-[16] top-[240]", "absolute left-[122] top-[240]", "absolute left-[228] top-[240]",
];
// In character order: left, top, right, bottom.
const FACE = [
  ["Y", "absolute left-[348] top-[190]"], ["X", "absolute left-[398] top-[140]"],
  ["A", "absolute left-[448] top-[190]"], ["B", "absolute left-[398] top-[240]"],
] as const;
const ROWS = [
  "absolute left-[24] top-[44]", "absolute left-[24] top-[64]",
  "absolute left-[24] top-[84]", "absolute left-[24] top-[104]",
];

const glyph = (c: string, upper: boolean) => (c === " " ? "sp" : upper ? c.toUpperCase() : c);

export default function App() {
  const d9 = new D9();
  const [multi, setMulti] = createSignal(d9.multi);
  const [key, setKey] = createSignal(d9.key);
  const [shift, setShift] = createSignal(d9.shift);
  const [pending, setPending] = createSignal(d9.pending);
  const [pendingUpper, setPendingUpper] = createSignal(d9.pendingUpper);
  const [text, setText] = createSignal(d9.text);
  onFrame((buttons) => {
    let bits = 0;
    for (const [mask, bit] of MAP) if (buttons & mask) bits |= bit;
    d9.step(bits, virtualNow() * 1000);
    setMulti(d9.multi);
    setKey(d9.key);
    setShift(d9.shift);
    setPending(d9.pending);
    setPendingUpper(d9.pendingUpper);
    setText(d9.text);
  });

  const lines = createMemo(() => tail(text(), 46, 4));
  const label = (d: number) => (d ? `${d} ${glyph(KEYS[d].slice(0, -1), shift())}` : "0 space");
  const cycle = () => {
    const upper = pending() >= 0 ? pendingUpper() : shift();
    return [...KEYS[key()]].map((c, i) => (i === pending() ? `[${glyph(c, upper)}]` : glyph(c, upper))).join(" ");
  };

  return (
    <View class="relative w-full h-full bg-slate-950">
      <Text class="absolute left-[16] top-[10] text-base font-mono text-white">
        {`D9  ${multi() ? "multi-tap" : "chorded"}${shift() ? "  SHIFT" : ""}`}
      </Text>
      <Text class="absolute left-[300] top-[12] text-xs font-mono text-slate-400">{"Select: mode  Menu: quit"}</Text>

      <View class="absolute left-[16] top-[36] w-[480] h-[92] bg-slate-900" />
      <For each={ROWS}>
        {(at, i) => (
          <View class={at}>
            <Text class="text-base font-mono text-white">{lines()[i()] ?? ""}</Text>
          </View>
        )}
      </For>

      <For each={KEY_AT}>
        {(at, d) => (
          <View class={at}>
            <View class={key() === d() ? "w-[100] h-[44] bg-blue-600 items-center justify-center" : "w-[100] h-[44] bg-slate-800 items-center justify-center"}>
              <Text class="text-base font-mono text-white">{label(d())}</Text>
            </View>
          </View>
        )}
      </For>

      <For each={FACE}>
        {([name, at], i) => (
          <View class={at}>
            <View class="w-[44] h-[44] pt-[3] bg-slate-800 flex-col items-center">
              <Text class="text-xs font-mono text-slate-400">{name}</Text>
              <Text class="text-base font-mono text-white">
                {multi() ? "" : glyph(KEYS[key()][i()] ?? "", shift())}
              </Text>
            </View>
          </View>
        )}
      </For>

      <Show when={multi()}>
        <Text class="absolute left-[340] top-[300] text-base font-mono text-white">{cycle()}</Text>
      </Show>
      <Text class="absolute left-[16] top-[352] text-xs font-mono text-slate-400">{"L1 delete  R1 digit  L2 shift  R2 space"}</Text>
    </View>
  );
}
