-- Records the table that already exists in production (it was made by hand), so the
-- backend can be rebuilt from the repo. A no-op where the table is there.
create table if not exists public.pings (
  id             bigint generated always as identity primary key,
  received_at    timestamptz not null default now(),
  schema         integer,
  install_id     text,
  plugin_version text,
  os             text,
  host_wrapper   text,
  host_name      text,
  created_utc    text
);

-- RLS with no policies: only the service role (the ping Edge Function) gets in.
alter table public.pings enable row level security;

comment on table public.pings is 'Monolit Distortion anonymous launch pings (USE-53 companion). Written only by the ping Edge Function via service role.';
