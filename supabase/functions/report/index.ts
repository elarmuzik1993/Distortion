import "jsr:@supabase/functions-js/edge-runtime.d.ts";
import { createClient } from "jsr:@supabase/supabase-js@2";

// Public webhook (verify_jwt=false): the Monolit Distortion plugin POSTs anonymous
// bug reports with no Authorization header. This function defends itself (POST-only,
// size cap, schema check, field truncation) and inserts via the service-role key,
// which bypasses RLS on the locked-down `reports` table.
const MAX_BYTES = 16_384;

// Discord notification: auto reports are capped per hour so one bad release cannot
// flood the channel. User-submitted reports always notify.
const AUTO_NOTIFY_CAP_PER_HOUR = 5;
const DASHBOARD_URL =
  "https://supabase.com/dashboard/project/nqddxcvorztfgubnwsbg/editor";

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
  const s = v.replace(/[^\w .,:()+\-/]/g, "").trim().slice(0, max);
  return s || "unknown";
}

// Best-effort: never throws, never changes what the plugin receives. The report's
// free-text message is deliberately NOT sent to Discord (it is the one PII vector).
async function notifyDiscord(
  supabase: ReturnType<typeof createClient>,
  r: {
    trigger: string | null;
    plugin_version: string | null;
    os: string | null;
    host_name: string | null;
    non_finite_blocks: number | null;
    total_blocks: number | null;
    has_message: boolean;
  },
): Promise<void> {
  try {
    const url = Deno.env.get("DISCORD_WEBHOOK_URL");
    if (!url) {
      console.error("discord notify skipped: DISCORD_WEBHOOK_URL is not set");
      return;
    }

    const isAuto = r.trigger === "auto";
    let note = "";
    if (isAuto) {
      const since = new Date(Date.now() - 3_600_000).toISOString();
      const { count, error } = await supabase
        .from("reports")
        .select("id", { count: "exact", head: true })
        .eq("trigger", "auto")
        .gte("received_at", since);
      if (error) return;
      const n = count ?? 1;
      if (n > AUTO_NOTIFY_CAP_PER_HOUR) return;
      note = ` (${n} auto in the last hour)`;
    }

    const kind = isAuto ? "Auto report" : "User report";
    const fields = [
      { name: "Version", value: plain(r.plugin_version), inline: true },
      { name: "OS", value: plain(r.os), inline: true },
      { name: "Host", value: plain(r.host_name), inline: true },
    ];
    if (isAuto && r.non_finite_blocks !== null && r.total_blocks !== null) {
      fields.push({
        name: "Non-finite blocks",
        value: `${r.non_finite_blocks} / ${r.total_blocks}`,
        inline: true,
      });
    }
    if (!isAuto) {
      fields.push({
        name: "Message",
        value: r.has_message ? "yes (see table)" : "none",
        inline: true,
      });
    }

    const res = await fetch(url, {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({
        username: "Sledge Reports",
        allowed_mentions: { parse: [] },
        embeds: [{
          title: `${kind}${note}`,
          url: DASHBOARD_URL,
          color: isAuto ? 0xe67e22 : 0xc0392b,
          fields,
        }],
      }),
      signal: AbortSignal.timeout(4000),
    });
    // The status only: the webhook URL is a secret and must never reach the logs.
    console.log("discord webhook status:", res.status);
  } catch (e) {
    console.error("discord notify failed:", e instanceof Error ? e.message : e);
  }
}

Deno.serve(async (req: Request) => {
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

  const supabase = createClient(
    Deno.env.get("SUPABASE_URL")!,
    Deno.env.get("SUPABASE_SERVICE_ROLE_KEY")!,
  );

  const row = {
    schema: 1,
    trigger: str(body.trigger, 16),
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
    console.error("insert failed:", error.message);
    return new Response("db error", { status: 500 });
  }

  // After the insert, off the response path: a slow or failing Discord never delays
  // or breaks the plugin's 200.
  EdgeRuntime.waitUntil(notifyDiscord(supabase, {
    trigger: row.trigger,
    plugin_version: row.plugin_version,
    os: row.os,
    host_name: row.host_name,
    non_finite_blocks: row.non_finite_blocks,
    total_blocks: row.total_blocks,
    has_message: !!row.message,
  }));

  return new Response(JSON.stringify({ ok: true }), {
    status: 200,
    headers: { "Content-Type": "application/json" },
  });
});
