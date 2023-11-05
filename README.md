## Motorpg (Vaporware)

Nginx as the Postgres HTTP Server.

- Like [Oracle's mod_plsql](https://docs.oracle.com/cd/B14099_19/web.1012/b14010/concept.htm) but for Postgres.
- Controls Nginx from PostgreSQL itself, keeps the paradigm of database as source of truth.
- Takes advantage of all the functionality built for Nginx.
- Separate server (doesn't need to be inside PostgreSQL).

## Interface

```sql
create or replace function motor_config() $$
user                    motorpg;
worker_processes        4;

events {
    worker_connections  1024;
}

http {
    default_type        application/octet-stream;

    server {
        listen          8080;
        server_name     main;
        pg_listen       motorpg;

        location / {
           pg_function getallprojects;
           default_type application/json;
        }

        location /all_projects {
           pg_function get_projects_below $arg_id;
           default_type text/html;
        }
    }
}
```

Reload config:

```sql
NOTIFY motorpg;
```

## Future

* examples
  - guarding with auth
  - rate limiting
  - caching
  - Enable `pg_graphql` in an endpoint for jamstack devs

* nginx logs directly to pg

## Research

- https://github.com/webserver-llc/angie
- https://github.com/nginx/unit
- https://github.com/borisovs/pool
- https://github.com/lyokha/nginx-haskell-module
- https://github.com/vstakhov/libucl

## Development

- 1. [ ] consume nginx config from pg
