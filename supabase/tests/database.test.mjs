// Runs the migrations in an in-process Postgres and checks the limits, the alert
// claiming and who may call what. Needs `npm ci` in this folder.
// One connection only, so the advisory locks' behaviour under parallel calls is not
// covered here.
import { test } from "node:test";
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";

let PGlite = null;
try {
  ({ PGlite } = await import("@electric-sql/pglite"));
} catch (e) {
  // CI sets this so a broken install cannot pass as a skip.
  if (process.env.BACKEND_DB_TESTS === "required") throw e;
}
const skip = PGlite ? false : "run `npm ci` in supabase/tests for the database tests";

const folder = new URL("../migrations/", import.meta.url);
const migrations = readdirSync(folder).sort();
const sql = (file) => readFileSync(new URL(file, folder), "utf8");
const limits = migrations.find((file) => file.endsWith("report_limits_and_alerts.sql"));

// The roles and default grants a Supabase project starts with.
const SUPABASE_ROLES = `
  create role anon;
  create role authenticated;
  create role service_role bypassrls;
  grant usage on schema public to anon, authenticated, service_role;
  alter default privileges in schema public grant all on tables to anon, authenticated, service_role;
  alter default privileges in schema public grant execute on functions to anon, authenticated, service_role;
`;

async function database({ before = async () => {} } = {}) {
  const db = new PGlite();
  await db.exec(SUPABASE_ROLES);
  for (const file of migrations) {
    if (file === limits) await before(db);
    await db.exec(sql(file));
  }
  return db;
}

// Inserts `count` reports. `age` backdates them.
async function add(db, count, { trigger = "user", install = null, age = "0 seconds", message = null } = {}) {
  for (let i = 0; i < count; i++) {
    await db.query(
      `insert into public.reports (trigger, install_id, message, received_at)
       values ($1, $2, $3, now() - $4::interval)`,
      [trigger, install, message, age],
    );
  }
}
const claim = async (db) => (await db.query("select * from public.claim_report_alerts()")).rows;
const backlog = async (db) =>
  Number((await db.query("select public.report_alert_backlog() as n")).rows[0].n);
const refused = (promise, reason) =>
  assert.rejects(promise, (e) => e.code === "PT429" && e.message.includes(reason));

test("migrations: apply over existing tables and never re-alert old reports", { skip }, async () => {
  const db = await database({
    before: (d) => d.query("insert into public.reports (trigger) values ('user')"),
  });
  assert.deepEqual(await claim(db), []);
  // The pings migration meets a table that already exists in production.
  await db.exec(sql(migrations.find((file) => file.endsWith("create_pings_table.sql"))));
});

test("limits: 20 reports an hour from one install", { skip }, async () => {
  const db = await database();
  await add(db, 20, { install: "a" });
  await refused(add(db, 1, { install: "a" }), "install");
  await add(db, 1, { install: "b" });
  await add(db, 1);
});

test("limits: 60 reports an hour in all", { skip }, async () => {
  const db = await database();
  await add(db, 60);
  await refused(add(db, 1), "hourly");
});

test("limits: 500 reports a day in all", { skip }, async () => {
  const db = await database();
  await add(db, 500, { age: "2 hours" });
  await refused(add(db, 1), "daily");
});

test("alerts: five at a time, user reports first, capped each hour", { skip }, async () => {
  const db = await database();
  await add(db, 8, { trigger: "auto" });
  await add(db, 12, { message: "hello" });

  const batches = [];
  for (let i = 0; i < 4; i++) batches.push((await claim(db)).map((a) => a.kind));
  assert.deepEqual(batches[0], Array(5).fill("user"));
  assert.deepEqual(batches[1], Array(5).fill("user"));
  assert.deepEqual(batches[2], Array(5).fill("auto"));
  assert.deepEqual(batches[3], []);
});

test("alerts: carry whether there is a message, not the message", { skip }, async () => {
  const db = await database();
  await add(db, 1, { message: "private" });
  await add(db, 1, { message: "" });
  await add(db, 1, { trigger: "auto" });
  const alerts = await claim(db);
  assert.deepEqual(alerts.map((a) => a.has_message), [true, false, false]);
  assert.ok(!JSON.stringify(alerts, (_, v) => (typeof v === "bigint" ? Number(v) : v)).includes("private"));
  assert.equal(Number(alerts[0].auto_last_hour), 1);
});

test("alerts: a released alert is claimed again", { skip }, async () => {
  const db = await database();
  await add(db, 1);
  const [first] = await claim(db);
  assert.deepEqual(await claim(db), []);
  await db.query("update public.reports set notified_at = null where id = $1", [first.alert_id]);
  assert.equal((await claim(db))[0].alert_id, first.alert_id);
});

test("alerts: reports over seven days old are dropped", { skip }, async () => {
  const db = await database();
  await add(db, 1, { age: "8 days" });
  assert.deepEqual(await claim(db), []);
  assert.equal(await backlog(db), 0);
});

test("backlog: counts alerts owed for over 15 minutes", { skip }, async () => {
  const db = await database();
  await add(db, 1);
  await add(db, 2, { age: "1 hour" });
  assert.equal(await backlog(db), 2);
  await claim(db);
  assert.equal(await backlog(db), 0);
});

test("access: only the server role can use any of it", { skip }, async () => {
  const db = await database();
  for (const role of ["anon", "authenticated"]) {
    await db.exec(`set role ${role}`);
    for (const call of ["claim_report_alerts()", "report_alert_backlog()"]) {
      await assert.rejects(db.query(`select * from public.${call}`), /permission denied/);
    }
    await assert.rejects(add(db, 1), /row-level security/);
    await db.exec("reset role");
  }
  await db.exec("set role service_role");
  await add(db, 1);
  assert.equal((await claim(db)).length, 1);
  assert.equal(await backlog(db), 0);
});
