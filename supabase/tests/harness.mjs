// Loads an Edge Function's real entrypoint under Node: the jsr: imports are stubbed,
// and Deno, EdgeRuntime, fetch and the database are fakes the test controls.
import { registerHooks } from "node:module";

const stubs = {
  "jsr:@supabase/functions-js/edge-runtime.d.ts": "",
  "jsr:@supabase/supabase-js@2":
    "export const createClient = (...args) => globalThis.__createClient(...args);",
};

registerHooks({
  resolve(specifier, context, nextResolve) {
    if (specifier in stubs) {
      return {
        url: "data:text/javascript," + encodeURIComponent(stubs[specifier]),
        shortCircuit: true,
      };
    }
    return nextResolve(specifier, context);
  },
});

export const WEBHOOK = "https://discord.example/api/webhooks/1/not-a-real-token";

export function fakeDb({ insertError = null, owed = [], backlog = 0, rpcError = null } = {}) {
  const db = { inserts: [], releases: [], rpcs: [] };
  db.client = {
    from: (table) => ({
      insert: async (row) => {
        db.inserts.push({ table, row });
        return { error: insertError };
      },
      update: (patch) => ({
        in: async (column, ids) => {
          db.releases.push({ table, patch, column, ids });
          return { error: null };
        },
      }),
    }),
    rpc: async (name) => {
      db.rpcs.push(name);
      const data = name === "claim_report_alerts" ? owed : backlog;
      return rpcError ? { data: null, error: rpcError } : { data, error: null };
    },
  };
  return db;
}

let loads = 0;

// `discord` answers each outgoing fetch: a status number, or an Error to throw.
export async function load(name, { db = fakeDb(), webhook = WEBHOOK, discord = () => 204 } = {}) {
  const fn = { db, fetches: [], logs: [], pending: [] };
  const env = {
    SUPABASE_URL: "https://project.example",
    SUPABASE_SERVICE_ROLE_KEY: "test-key",
    DISCORD_WEBHOOK_URL: webhook,
  };

  let handler;
  globalThis.__createClient = () => db.client;
  globalThis.Deno = { env: { get: (key) => env[key] }, serve: (h) => { handler = h; } };
  globalThis.EdgeRuntime = { waitUntil: (promise) => fn.pending.push(promise) };
  globalThis.fetch = async (url, init = {}) => {
    fn.fetches.push({
      url,
      method: init.method ?? "GET",
      body: init.body ? JSON.parse(init.body) : null,
    });
    const answer = discord(fn.fetches.length - 1);
    if (answer instanceof Error) throw answer;
    return new Response(null, { status: answer });
  };
  for (const level of ["log", "warn", "error"]) {
    console[level] = (...args) => fn.logs.push(args.join(" "));
  }

  // The query string gives every load fresh module state.
  await import(`../functions/${name}/index.ts?load=${++loads}`);

  const url = `https://project.example/functions/v1/${name}`;
  fn.send = async ({ method = "POST", body, query = "" } = {}) => {
    const raw = body === undefined || typeof body === "string" ? body : JSON.stringify(body);
    const response = await handler(new Request(url + query, { method, body: raw }));
    await Promise.all(fn.pending);
    return response;
  };
  return fn;
}
