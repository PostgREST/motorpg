#!/usr/bin/perl

use warnings;
use strict;

use Test::More;
use Socket qw/ CRLF /;

BEGIN { use FindBin; chdir($FindBin::Bin); }

use lib 'lib';
use Test::Nginx;

my $t = Test::Nginx->new()->plan(7);

$t->write_file_expand('nginx.conf', <<'EOF');

%%TEST_GLOBALS%%

daemon off;

env PGDATA;
env PGHOST;
env PGUSER;
env PGDATABASE;

events { }

http {
    %%TEST_GLOBALS_HTTP%%

    access_log /dev/stdout;
    error_log /dev/stderr debug;

    server {
        listen       127.0.0.1:8080;
        server_name  localhost;

        location /greetings {
          pg_func greetings $arg_firstname $arg_lastname;
        }

        location /greetings_mixed {
          pg_func greetings $arg_var $http_host;
        }

        location /hello {
          pg_func hello $arg_name;
        }

        location /buona_giornata {
          pg_func buona_giornata;
        }

        location /wrong1 {
          pg_func buona_giornata $arg_foo;
        }

        location /wrong2 {
          pg_func some_rows;
        }
    }
}

EOF

$t->run();

my $response = http_get('/buona_giornata');
my ($res_body) = $response =~ m{^Buona Giornata\s*$}m;
ok(defined $res_body, "buona_giornata function call");

my $response = http_get('/hello?name=john');
my ($res_body) = $response =~ m{^hello there john\s*$}m;
ok(defined $res_body, "hello function call");

my $response = http_get('/greetings?firstname=jane&lastname=doe');
my ($res_body) = $response =~ m{^Greetings jane doe\s*$}m;
ok(defined $res_body, "greetings function call");

my $response = http_get('/greetings');
my ($res_body) = $response =~ m{^Greetings  \s*$}m;
ok(defined $res_body, "greetings function call with missing args");

my $response = http_get('/greetings_mixed?var=from');
my ($res_body) = $response =~ m{^Greetings from localhost\s*$}m;
ok(defined $res_body, "greetings_mixed function call");

like(http_get('/wrong1?foo=bar'), qr/500 Internal Server Error/, 'function with incorrect number of args');

like(http_get('/wrong2'), qr/500 Internal Server Error/, 'function with incorrect return');
