import { one, two, rpc } from "./fixture.mjs";
import { serve } from "./service.mjs";
import { start, titles, project } from "./engine.mjs";
import { createInterface } from "node:readline";
console.log(
  JSON.stringify({
    ids: [one, two],
    views: Object.keys(titles).map((g) => project(start(g), 0)),
  }),
);
for await (const line of createInterface({ input: process.stdin })) {
  const { actor, body } = JSON.parse(line);
  try {
    console.log(JSON.stringify(await serve(actor, body, rpc)));
  } catch {
    console.log("null");
  }
}
