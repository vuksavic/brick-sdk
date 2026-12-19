import { defineHostConfig } from "@pocketjs/framework/host-config";

export default defineHostConfig({
  host: "../../../pocketjs/programs/trimui-brick/pocket.host.json",
  app: {
    id: "dev.trimui-brick.d9",
    title: "D9",
    version: "0.1.0",
    entry: "main.tsx",
    output: "d9",
    framework: "solid",
    viewport: { logical: [512, 384], presentation: "native" },
    features: ["input.buttons", "text.glyphs.baked"],
  },
});
