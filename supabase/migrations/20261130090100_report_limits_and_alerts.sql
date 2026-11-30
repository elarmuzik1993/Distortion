-- Rate limits for the public report endpoint, and bookkeeping for Discord alerts.

-- When the alert for a report was handed to Discord. Null means still owed.
alter table public.reports add column if not exists notified_at timestamptz;

-- Reports from before this column existed are never alerted again.
update public.reports set notified_at = received_at where notified_at is null;

create index if not exists reports_notified_at_idx on public.reports (notified_at);

-- Refuses a report once a limit is reached. SQLSTATE PT429 makes the API answer 429,
-- and the plugin keeps a refused report queued for a later launch. The install ID is
-- client-supplied, so the per-install limit only stops accidents; the overall limits
-- are what bound the table.
create or replace function public.reports_rate_limit()
returns trigger
language plpgsql
set search_path = ''
as $$
begin
  -- One insert at a time, so parallel requests cannot all pass the same count.
  perform pg_catalog.pg_advisory_xact_lock(pg_catalog.hashtext('public.reports_rate_limit'));

  if new.install_id is not null and (
       select count(*) from public.reports
       where install_id = new.install_id and received_at > now() - interval '1 hour') >= 20 then
    raise sqlstate 'PT429' using message = 'rate limit: install';
  end if;

  if (select count(*) from public.reports
      where received_at > now() - interval '1 hour') >= 60 then
    raise sqlstate 'PT429' using message = 'rate limit: hourly';
  end if;

  if (select count(*) from public.reports
      where received_at > now() - interval '24 hours') >= 500 then
    raise sqlstate 'PT429' using message = 'rate limit: daily';
  end if;

  return new;
end;
$$;

drop trigger if exists reports_rate_limit on public.reports;
create trigger reports_rate_limit
  before insert on public.reports
  for each row execute function public.reports_rate_limit();

-- Takes up to five owed alerts and marks them sent, within the hourly caps (auto 5,
-- user 10). The caller sets notified_at back to null for any it fails to deliver.
-- Reports older than seven days are no longer alerted.
create or replace function public.claim_report_alerts()
returns table (
  alert_id       bigint,
  kind           text,
  version        text,
  os_name        text,
  host           text,
  bad_blocks     bigint,
  all_blocks     bigint,
  has_message    boolean,
  auto_last_hour bigint
)
language plpgsql
set search_path = ''
as $$
begin
  -- Count and claim as one step, so parallel calls cannot overrun a cap.
  perform pg_catalog.pg_advisory_xact_lock(pg_catalog.hashtext('public.claim_report_alerts'));

  return query
  with caps(cap_trigger, cap) as (
    values ('user'::text, 10), ('auto'::text, 5)
  ),
  allowance as (
    select c.cap_trigger,
           greatest(c.cap - (select count(*) from public.reports s
                             where s.trigger = c.cap_trigger
                               and s.notified_at > now() - interval '1 hour'), 0) as free
    from caps c
  ),
  owed as (
    select r.id, r.trigger,
           row_number() over (partition by r.trigger order by r.received_at, r.id) as place
    from public.reports r
    where r.notified_at is null
      and r.received_at > now() - interval '7 days'
  ),
  picked as (
    select o.id
    from owed o
    join allowance a on a.cap_trigger = o.trigger
    where o.place <= a.free
    -- 'user' sorts after 'auto', so descending puts user reports first.
    order by o.trigger desc, o.place
    limit 5
  ),
  claimed as (
    update public.reports u
    set notified_at = now()
    from picked
    where u.id = picked.id
    returning u.*
  )
  select c.id, c.trigger, c.plugin_version, c.os, c.host_name,
         c.non_finite_blocks, c.total_blocks,
         coalesce(c.message, '') <> '',
         (select count(*) from public.reports a
          where a.trigger = 'auto' and a.received_at > now() - interval '1 hour')
  from claimed c
  order by c.trigger desc, c.received_at, c.id;
end;
$$;

-- Alerts still owed after 15 minutes. The health check reports on this.
create or replace function public.report_alert_backlog()
returns bigint
language sql
stable
set search_path = ''
as $$
  select count(*) from public.reports
  where notified_at is null
    and received_at between now() - interval '7 days' and now() - interval '15 minutes';
$$;

-- Server only. RLS already blocks the public roles; this removes the calls as well.
revoke execute on function public.reports_rate_limit()     from public, anon, authenticated;
revoke execute on function public.claim_report_alerts()    from public, anon, authenticated;
revoke execute on function public.report_alert_backlog()   from public, anon, authenticated;
grant  execute on function public.claim_report_alerts()    to service_role;
grant  execute on function public.report_alert_backlog()   to service_role;
