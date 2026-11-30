create table if not exists public.reports (
  id                bigint generated always as identity primary key,
  received_at       timestamptz not null default now(),
  schema            integer,
  trigger           text,
  install_id        text,
  plugin_version    text,
  os                text,
  host_wrapper      text,
  host_name         text,
  sample_rate       double precision,
  block_size        integer,
  non_finite_blocks bigint,
  total_blocks      bigint,
  message           text,
  created_utc       text,
  raw               jsonb
);

-- Lock the table down: enable RLS with NO policies, so anon/authenticated clients
-- cannot read or write it. The Edge Function inserts using the service-role key,
-- which bypasses RLS. You read reports via the dashboard / service role only.
alter table public.reports enable row level security;

create index if not exists reports_received_at_idx on public.reports (received_at desc);
create index if not exists reports_install_id_idx  on public.reports (install_id);

comment on table public.reports is 'Monolit Distortion anonymous bug reports (USE-53). Written only by the report Edge Function via service role.';
