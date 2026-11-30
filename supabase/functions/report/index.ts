import "jsr:@supabase/functions-js/edge-runtime.d.ts";
import { createClient } from "jsr:@supabase/supabase-js@2";

// Public webhook (verify_jwt=false): the Monolit Distortion plugin POSTs anonymous
// bug reports with no Authorization header. This function defends itself (POST-only,
// size cap, schema and trigger check, field truncation) and inserts via the
// service-role key, which bypasses RLS on the locked-down `reports` table.
// The database limits how many reports and alerts get through (see the migrations).
const MAX_BYTES = 16_384;

const DASHBOARD_URL =
  "https://supabase.com/dashboard/project/nqddxcvorztfgubnwsbg/editor";
const DISCORD_TIMEOUT_MS = 4_000;
// The health check is public too: reuse an answer instead of calling Discord each time.
const HEALTH_CACHE_MS = 60_000;

type Supabase = ReturnType<typeof createClient>;

interface Alert {
  alert_id: number;
  kind: string;
  version: string | null;
  os_name: string | null;
  host: string | null;
  bad_blocks: number | null;
  all_blocks: number | null;
  has_message: boolean;
  auto_last_hour: number;
}

function str(v: unknown, max: number): string | null {
  return typeof v === "string" ? v.slice(0, max) : null;
}
function num(v: unknown): number | null {
  return typeof v === "number" && isFinite(v) ? v : null;
}

// Report fields are client-supplied: keep them to one short plain line so they cannot
// carry Discord markdown, mentions or links.
function plain(v: string | null, max = 64): string {
  if (!v) return "unknown";
  const s = v.replace(/[^\w .,:()+\-/]/g, "")
    // After the filter, so removing characters cannot join up a new "://".
    .replace(/:\/+/g, ":")
    .trim()
    .slice(0, max);
  return s || "unknown";
}

function json(body: unknown, status = 200): Response {
  return new Response(JSON.stringify(body), {
    status,
    headers: { "Content-Type": "application/json" },
  });
}

function connect(): Supabase {
  return createClient(
    Deno.env.get("SUPABASE_URL")!,
    Deno.env.get("SUPABASE_SERVICE_ROLE_KEY")!,
  );
}

// The report's free-text message is deliberately NOT sent to Discord (it is the one
// PII vector).
function discordPayload(a: Alert) {
  const isAuto = a.kind === "auto";
  const fields = [
    { name: "Version", value: plain(a.version), inline: true },
    { name: "OS", value: plain(a.os_name), inline: true },
    { name: "Host", value: plain(a.host), inline: true },
  ];
  if (isAuto && a.bad_blocks !== null && a.all_blocks !== null) {
    fields.push({
      name: "Non-finite blocks",
      value: `${a.bad_blocks} / ${a.all_blocks}`,
      inline: true,
    });
  }
  if (!isAuto) {
    fields.push({
      name: "Message",
      value: a.has_message ? "yes (see table)" : "none",
      inline: true,
    });
  }
  const title = isAuto
    ? `Auto report (${a.auto_last_hour} auto in the last hour)`
    : "User report";
  return {
    username: "Sledge Reports",
    allowed_mentions: { parse: [] },
    embeds: [{
      title,
      url: DASHBOARD_URL,
      color: isAuto ? 0xe67e22 : 0xc0392b,
      fields,
    }],
  };
}

// Returns Discord's HTTP status, or 0 if it could not be reached. Logs the status or
// the error name only: the webhook URL is a secret and must never reach the logs.
async function postToDiscord(url: string, a: Alert): Promise<number> {
  try {
    const res = await fetch(url, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(discordPayload(a)),
      signal: AbortSignal.timeout(DISCORD_TIMEOUT_MS),
    });
    if (res.ok) console.log("discord webhook status:", res.status);
    else console.error("discord rejected report", a.alert_id, "status", res.status);
    return res.status;
  } catch (e) {
    console.error(
      "discord notify failed for report",
      a.alert_id,
      e instanceof Error ? e.name : "unknown error",
    );
    return 0;
  }
}

// Sends the alerts that are owed: this report's, and earlier ones that did not get
// through. Best-effort: never throws, never changes what the plugin receives.
async function sendAlerts(supabase: Supabase): Promise<void> {
  try {
    const url = Deno.env.get("DISCORD_WEBHOOK_URL");
    // Nothing is claimed, so these go out once the secret is set.
    if (!url) {
      console.error("discord notify skipped: DISCORD_WEBHOOK_URL is not set");
      return;
    }

    const { data, error } = await supabase.rpc("claim_report_alerts");
    if (error) {
      console.error("claiming alerts failed:", error.message);
      return;
    }

    const alerts = (data ?? []) as Alert[];
    for (let i = 0; i < alerts.length; i++) {
      const status = await postToDiscord(url, alerts[i]);
      // 400 means this alert itself is unacceptable: retrying it would only hold up
      // the ones behind it, so it stays marked as handled.
      if ((status >= 200 && status < 300) || status === 400) continue;

      // Discord is unreachable, busy or refusing the webhook: hand back the rest.
      const { error: releaseError } = await supabase
        .from("reports")
        .update({ notified_at: null })
        .in("id", alerts.slice(i).map((a) => a.alert_id));
      if (releaseError) {
        console.error("releasing alerts failed:", releaseError.message);
      }
      return;
    }
  } catch (e) {
    console.error("discord notify failed:", e instanceof Error ? e.name : "unknown error");
  }
}

// GET ?health: is the webhook set and known to Discord, and are alerts getting out?
// Posts nothing, and answers with status words only.
async function checkHealth() {
  let discord = "unset";
  const url = Deno.env.get("DISCORD_WEBHOOK_URL");
  if (url) {
    try {
      // A GET on a webhook URL describes the webhook without posting to it.
      const res = await fetch(url, { signal: AbortSignal.timeout(DISCORD_TIMEOUT_MS) });
      if (res.ok) discord = "ok";
      else if (res.status === 401 || res.status === 404) discord = "rejected";
      else discord = "unreachable";
    } catch {
      discord = "unreachable";
    }
  }

  let database = "error";
  let alerts = "unknown";
  try {
    const { data, error } = await connect().rpc("report_alert_backlog");
    if (error) {
      console.error("health database check failed:", error.message);
    } else {
      database = "ok";
      alerts = Number(data) === 0 ? "ok" : "backlog";
    }
  } catch (e) {
    console.error("health database check failed:", e instanceof Error ? e.name : "unknown error");
  }

  const ok = discord === "ok" && database === "ok" && alerts === "ok";
  return { ok, discord, database, alerts };
}

let lastHealth: { at: number; result: Awaited<ReturnType<typeof checkHealth>> } | null = null;

Deno.serve(async (req: Request) => {
  if (req.method === "GET" && new URL(req.url).searchParams.has("health")) {
    if (!lastHealth || Date.now() - lastHealth.at >= HEALTH_CACHE_MS) {
      lastHealth = { at: Date.now(), result: await checkHealth() };
    }
    return json(lastHealth.result, lastHealth.result.ok ? 200 : 503);
  }

  if (req.method !== "POST")
    return new Response("method not allowed", { status: 405 });

  const rawText = await req.text();
  if (rawText.length > MAX_BYTES)
    return new Response("payload too large", { status: 413 });

  let body: Record<string, unknown>;
  try {
    body = JSON.parse(rawText);
  } catch {
    return new Response("bad json", { status: 400 });
  }

  if (body?.schema !== 1)
    return new Response("unsupported schema", { status: 400 });

  if (body.trigger !== "user" && body.trigger !== "auto")
    return new Response("unsupported trigger", { status: 400 });

  const supabase = connect();

  const row = {
    schema: 1,
    trigger: body.trigger,
    install_id: str(body.installId, 64),
    plugin_version: str(body.pluginVersion, 64),
    os: str(body.os, 128),
    host_wrapper: str(body.hostWrapper, 32),
    host_name: str(body.hostName, 128),
    sample_rate: num(body.sampleRate),
    block_size: num(body.blockSize),
    non_finite_blocks: num(body.nonFiniteBlocks),
    total_blocks: num(body.totalBlocks),
    message: str(body.message, 4000),
    created_utc: str(body.createdUtc, 40),
    raw: body,
  };

  const { error } = await supabase.from("reports").insert(row);

  if (error) {
    // Raised by the reports_rate_limit trigger. The plugin retries later.
    if (error.code === "PT429") {
      console.warn("report refused:", error.message);
      return new Response("too many reports", { status: 429 });
    }
    console.error("insert failed:", error.message);
    return new Response("db error", { status: 500 });
  }

  // After the insert, off the response path: a slow or failing Discord never delays
  // or breaks the plugin's 200.
  EdgeRuntime.waitUntil(sendAlerts(supabase));

  return json({ ok: true });
});
