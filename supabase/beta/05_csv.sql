-- Quote every field and guard spreadsheet formula prefixes.
create function private.beta_csv_cell(v text) returns text language sql immutable set search_path='' as $$
 select '"'||case when v ~ '^[[:space:]]*[=+@-]' or v ~ E'^[\t\r\n]' then '''' else '' end
   ||replace(coalesce(v,''),'"','""')||'"'
$$;
revoke all on function private.beta_csv_cell(text) from public,anon,authenticated,service_role;

create function public.export_beta_feedback() returns text language plpgsql stable security definer set search_path='' as $$
begin
 perform private.beta_owner();
 return 'Identity,Email,Question,Revision,Prompt,Game,Decision,Answers,Comment,Reviewed,UTC'||E'\r\n'||
 coalesce((with rows as (
   select r.label,r.address,h.id::text as id,h.revision::text as revision,q.prompt,h.game,h.decision,
     to_json(h.answer)::text as answers,h.comment,h.reviewed,h.responded as submitted
   from private.beta_prompts h join private.beta_questions q using(id,revision)
   join private.beta_roster r on r.account_id=h.actor where r.number>=0 and h.decision is not null
   union all
   select r.label,r.address,'voluntary-'||f.id,null,f.category,f.game,'submit',null,f.comment,f.reviewed,f.submitted_at
   from private.beta_feedback f join private.beta_roster r using(account_id) where r.number>=0
 ) select string_agg((select string_agg(private.beta_csv_cell(cell),',' order by i)
   from unnest(array[label,address,id,revision,prompt,game,decision,answers,comment,reviewed::text,
     to_char(submitted at time zone 'UTC','YYYY-MM-DD HH24:MI:SS')]) with ordinality u(cell,i)),E'\r\n' order by submitted)
 from rows),'');
end $$;
revoke all on function public.export_beta_feedback() from public,anon,service_role;
grant execute on function public.export_beta_feedback() to authenticated;
