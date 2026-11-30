import "jsr:@supabase/functions-js/edge-runtime.d.ts";
import { createClient } from "jsr:@supabase/supabase-js@2";

// Public webhook (verify_jwt=false): the Monolit Distortion plugin POSTs an anonymous
// launch ping (at most once per install per day). This function defends itself
// (POST-only, size cap, schema check, field truncation) and inserts via the
// service-role key, which bypasses RLS on the locked-down `pings` table.
const MAX_BYTES = 4_096;

function str(v: unknown, max: number): string | null {
  return typeof v === "string" ? v.slice(0, max) : null;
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

  const { error } = await supabase.from("pings").insert({
    schema: 1,
    install_id: str(body.installId, 64),
    plugin_version: str(body.pluginVersion, 64),
    os: str(body.os, 128),
    host_wrapper: str(body.hostWrapper, 32),
    host_name: str(body.hostName, 128),
    created_utc: str(body.createdUtc, 40),
  });

  if (error) {
    console.error("insert failed:", error.message);
    return new Response("db error", { status: 500 });
  }

  return new Response(JSON.stringify({ ok: true }), {
    status: 200,
    headers: { "Content-Type": "application/json" },
  });
});
