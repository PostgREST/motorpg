create or replace function hello(name text) returns text as $$
  select 'hello there ' || name;
$$ language sql;

create or replace function greetings(firstname text, lastname text) returns text as $$
  select 'Greetings ' || firstname || ' ' || lastname;
$$ language sql;

create or replace function buona_giornata() returns text as $$
  select 'Buona Giornata';
$$ language sql;

create or replace function some_rows() returns setof int as $$
  select x from generate_series(1, 10) x;
$$ language sql;

create or replace function null_result() returns text as $$
  select null::text;
$$ language sql;

create or replace function null_result(ignored text) returns text as $$
  select null::text;
$$ language sql;

create or replace function sleep(seconds text) returns text as $$
  select pg_sleep(seconds::int);
$$ language sql;

create or replace function big_resultset(megabytes text) returns text as $$
  select repeat('x', 1024 * 1024 * (megabytes::int));
$$ language sql;
