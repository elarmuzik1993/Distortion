// What the `report` and `ping` Edge Functions accept, reject and send.
// Run: node --test "supabase/tests/*.test.mjs"
import { test } from "node:test";
import assert from "node:assert/strict";
import { fakeDb, load, WEBHOOK } from "./harness.mjs";

const report = {
  schema: 1,
  trigger: "user",
  installId: "install-1",
  pluginVersion: "v2.5.0",
  os: "Windows 11",
  hostWrapper: "VST3",
  hostName: "Reaper",
  sampleRate: 48000,
  blockSize: 512,
  nonFiniteBlocks: 0,
  totalBlocks: 100,
  message: "the secret words of a user",
  createdUtc: "2026-11-30T10:00:00Z",
};

const alert = (id, extra = {}) => ({
  alert_id: id,
  kind: "user",
  version: "v2.5.0",
  os_name: "Linux",
  host: "Reaper",
  bad_blocks: 0,
  all_blocks: 10,
  has_message: true,
  auto_last_hour: 0,
  ...extra,
});

test("report: stores a user report and alerts Discord without the message or install ID", async () => {
  const fn = await load("report", { db: fakeDb({ owed: [alert(1)] }) });
  const response = await fn.send({ body: report });

  assert.equal(response.status, 200);
  assert.deepEqual(await response.json(), { ok: true });
  assert.equal(fn.db.inserts.length, 1);
  assert.equal(fn.db.inserts[0].table, "reports");
  assert.equal(fn.db.inserts[0].row.install_id, "install-1");
  assert.equal(fn.db.inserts[0].row.message, report.message);

  assert.equal(fn.fetches.length, 1);
  assert.equal(fn.fetches[0].method, "POST");
  const sent = JSON.stringify(fn.fetches[0].body);
  assert.ok(!sent.includes("secret words"));
  assert.ok(!sent.includes("install-1"));
  assert.equal(fn.fetches[0].body.embeds[0].title, "User report");
  assert.deepEqual(fn.fetches[0].body.allowed_mentions, { parse: [] });
  assert.equal(fn.db.releases.length, 0);
});

test("report: truncates long fields", async () => {
  const fn = await load("report");
  await fn.send({ body: { ...report, message: "m".repeat(5000), os: "o".repeat(500) } });
  assert.equal(fn.db.inserts[0].row.message.length, 4000);
  assert.equal(fn.db.inserts[0].row.os.length, 128);
});

test("report: rejects what the plugin would never send, storing nothing", async () => {
  const fn = await load("report");
  const cases = [
    [{ method: "GET" }, 405],
    [{ method: "PUT", body: report }, 405],
    [{ body: "x".repeat(16_385) }, 413],
    [{ body: "{not json" }, 400],
    [{ body: "null" }, 400],
    [{ body: { ...report, schema: 2 } }, 400],
    [{ body: { ...report, trigger: "spam" } }, 400],
    [{ body: { ...report, trigger: undefined } }, 400],
  ];
  for (const [request, status] of cases) {
    assert.equal((await fn.send(request)).status, status, JSON.stringify(request).slice(0, 80));
  }
  assert.equal(fn.db.inserts.length, 0);
  assert.equal(fn.fetches.length, 0);
});

test("report: a rate-limited insert answers 429 and alerts nothing", async () => {
  const db = fakeDb({ insertError: { code: "PT429", message: "rate limit: hourly" } });
  const fn = await load("report", { db });
  assert.equal((await fn.send({ body: report })).status, 429);
  assert.equal(db.rpcs.length, 0);
  assert.equal(fn.fetches.length, 0);
});

test("report: a failed insert answers 500", async () => {
  const db = fakeDb({ insertError: { code: "XX000", message: "boom" } });
  const fn = await load("report", { db });
  assert.equal((await fn.send({ body: report })).status, 500);
  assert.equal(fn.fetches.length, 0);
});

test("report: client fields cannot carry mentions, markdown or links into Discord", async () => {
  const hostile = alert(1, {
    version: "@everyone [click](https://evil.example)",
    os_name: "http:////evil.example",
    host: "**bold** <@123>",
  });
  const fn = await load("report", { db: fakeDb({ owed: [hostile] }) });
  await fn.send({ body: report });
  for (const { value } of fn.fetches[0].body.embeds[0].fields) {
    assert.doesNotMatch(value, /[@\[\]<>*]|:\//);
  }
});

test("report: an auto report shows the block counts and how many arrived", async () => {
  const owed = [alert(1, { kind: "auto", bad_blocks: 3, all_blocks: 40, auto_last_hour: 9 })];
  const fn = await load("report", { db: fakeDb({ owed }) });
  await fn.send({ body: { ...report, trigger: "auto" } });
  const [embed] = fn.fetches[0].body.embeds;
  assert.equal(embed.title, "Auto report (9 auto in the last hour)");
  assert.ok(embed.fields.some((f) => f.value === "3 / 40"));
});

test("report: a missing webhook secret is logged and claims nothing", async () => {
  const db = fakeDb({ owed: [alert(1)] });
  const fn = await load("report", { db, webhook: null });
  assert.equal((await fn.send({ body: report })).status, 200);
  assert.equal(db.rpcs.length, 0);
  assert.ok(fn.logs.some((l) => l.includes("DISCORD_WEBHOOK_URL is not set")));
});

for (const answer of [401, 404, 429, 500, new TypeError(`could not reach ${WEBHOOK}`)]) {
  const label = answer instanceof Error ? "a network error" : `status ${answer}`;
  test(`report: ${label} hands back the unsent alerts and logs no webhook URL`, async () => {
    const db = fakeDb({ owed: [alert(1), alert(2), alert(3)] });
    const fn = await load("report", { db, discord: (i) => (i === 0 ? 204 : answer) });
    assert.equal((await fn.send({ body: report })).status, 200);
    assert.equal(fn.fetches.length, 2);
    assert.deepEqual(db.releases, [
      { table: "reports", patch: { notified_at: null }, column: "id", ids: [2, 3] },
    ]);
    assert.ok(fn.logs.some((l) => l.includes("report 2")));
    assert.ok(!fn.logs.join("\n").includes("not-a-real-token"));
  });
}

test("report: an alert Discord calls invalid does not block the ones behind it", async () => {
  const db = fakeDb({ owed: [alert(1), alert(2)] });
  const fn = await load("report", { db, discord: (i) => (i === 0 ? 400 : 204) });
  await fn.send({ body: report });
  assert.equal(fn.fetches.length, 2);
  assert.equal(db.releases.length, 0);
});

test("health: ok when the webhook exists and nothing is owed, without posting", async () => {
  const fn = await load("report", { discord: () => 200 });
  const response = await fn.send({ method: "GET", query: "?health" });
  assert.equal(response.status, 200);
  assert.deepEqual(await response.json(), {
    ok: true, discord: "ok", database: "ok", alerts: "ok",
  });
  assert.deepEqual(fn.fetches.map((f) => f.method), ["GET"]);
});

const unhealthy = [
  ["a missing secret", { webhook: null }, { discord: "unset" }],
  ["a deleted webhook", { discord: () => 404 }, { discord: "rejected" }],
  ["Discord down", { discord: () => new TypeError("offline") }, { discord: "unreachable" }],
  ["owed alerts", { db: fakeDb({ backlog: 2 }), discord: () => 200 }, { alerts: "backlog" }],
  [
    "a missing migration",
    { db: fakeDb({ rpcError: { message: "no function" } }), discord: () => 200 },
    { database: "error", alerts: "unknown" },
  ],
];
for (const [label, options, expected] of unhealthy) {
  test(`health: 503 on ${label}`, async () => {
    const fn = await load("report", options);
    const response = await fn.send({ method: "GET", query: "?health" });
    const result = await response.json();
    assert.equal(response.status, 503);
    assert.equal(result.ok, false);
    assert.partialDeepStrictEqual(result, expected);
    assert.ok(!JSON.stringify(result).includes("not-a-real-token"));
  });
}

test("health: repeated checks reuse one answer", async () => {
  const fn = await load("report", { discord: () => 200 });
  await fn.send({ method: "GET", query: "?health" });
  await fn.send({ method: "GET", query: "?health" });
  assert.equal(fn.fetches.length, 1);
  assert.equal(fn.db.rpcs.length, 1);
});

test("ping: stores a ping with truncated fields", async () => {
  const fn = await load("ping");
  const response = await fn.send({ body: { ...report, os: "o".repeat(500) } });
  assert.equal(response.status, 200);
  assert.equal(fn.db.inserts[0].table, "pings");
  assert.equal(fn.db.inserts[0].row.os.length, 128);
  assert.ok(!("message" in fn.db.inserts[0].row));
});

test("ping: rejects bad requests, storing nothing", async () => {
  const fn = await load("ping");
  const cases = [
    [{ method: "GET" }, 405],
    [{ body: "x".repeat(4097) }, 413],
    [{ body: "{not json" }, 400],
    [{ body: { schema: 2 } }, 400],
  ];
  for (const [request, status] of cases) {
    assert.equal((await fn.send(request)).status, status);
  }
  assert.equal(fn.db.inserts.length, 0);
});

test("ping: a failed insert answers 500", async () => {
  const fn = await load("ping", { db: fakeDb({ insertError: { message: "boom" } }) });
  assert.equal((await fn.send({ body: report })).status, 500);
});
