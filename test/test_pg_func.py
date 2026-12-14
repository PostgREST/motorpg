import pytest
import requests
import os
import tempfile
import shutil
import time
from contextlib import closing
from http.client import HTTPConnection

from conftest import nginx_validate_config

TIMEOUT = 2


NGINX_HOST = "127.0.0.1:8080"
BASE_URL = f"http://{NGINX_HOST}"

NGINX_CONF = f"""
daemon off;
worker_processes 1;
pid        ./nginx.pid;

env PGDATA;
env PGHOST;
env PGUSER;
env PGDATABASE;

events {{}}

http {{
  access_log off;
  error_log /dev/stderr warn;
  large_client_header_buffers 4 128m;

  server {{
    listen {NGINX_HOST};

    location /greetings {{
      pg_func greetings $arg_firstname $arg_lastname;
    }}

    location /greetings_mixed {{
      pg_func greetings $arg_var $http_host;
    }}

    location /hello {{
      pg_func hello $arg_name;
    }}

    location /buona_giornata {{
      pg_func buona_giornata;
    }}

    location /wrong1 {{
      pg_func buona_giornata $arg_foo;
    }}

    location /null_result {{
      pg_func null_result;
    }}

    location /ignore_param {{
      pg_func null_result $arg_ignored;
    }}

    location /wrong2 {{
      pg_func some_rows;
    }}

    location /sleep {{
      pg_func sleep $arg_seconds;
    }}

    location /big_resultset {{
      pg_func big_resultset $arg_megabytes;
    }}

    location = /probe {{
      return 204;
    }}
  }}
}}
"""

def test_main_config_valid():
    """The main NGINX_CONF should be valid."""
    error = nginx_validate_config(NGINX_CONF)
    assert error is None

@pytest.mark.parametrize("nginx_server", [{"NGINX_CONF": NGINX_CONF}], indirect=True)
def test_function_no_args(nginx_server):
    """A pg function with no args should succeed."""
    response = requests.get(f"{BASE_URL}/buona_giornata", timeout=TIMEOUT).text
    assert response.strip() == "Buona Giornata"


@pytest.mark.parametrize("nginx_server", [{"NGINX_CONF": NGINX_CONF}], indirect=True)
def test_function_one_arg(nginx_server):
    """A pg function with one arg should succeed."""
    response = requests.get(f"{BASE_URL}/hello", params={"name": "john"}, timeout=TIMEOUT).text
    assert response.strip() == "hello there john"


@pytest.mark.parametrize("nginx_server", [{"NGINX_CONF": NGINX_CONF}], indirect=True)
def test_function_two_args(nginx_server):
    """A pg function with two args should succeed."""
    response = requests.get(f"{BASE_URL}/greetings", params={"firstname": "jane", "lastname": "doe"}, timeout=TIMEOUT).text
    assert response.strip() == "Greetings jane doe"


@pytest.mark.parametrize("nginx_server", [{"NGINX_CONF": NGINX_CONF}], indirect=True)
def test_function_args_empty(nginx_server):
    """A pg function using empty args should succeed."""
    response = requests.get(f"{BASE_URL}/greetings", timeout=TIMEOUT).text
    assert response.strip() == "Greetings"


@pytest.mark.parametrize("nginx_server", [{"NGINX_CONF": NGINX_CONF}], indirect=True)
def test_function_one_arg_one_header(nginx_server):
    """A pg function using one arg and one header should succeed."""
    response = requests.get(f"{BASE_URL}/greetings_mixed", params={"var": "from"}, timeout=TIMEOUT).text
    assert response.strip() == f"Greetings from {NGINX_HOST}"


@pytest.mark.parametrize("nginx_server", [{"NGINX_CONF": NGINX_CONF}], indirect=True)
def test_function_wrong_number_of_args(nginx_server):
    """A pg function with incorrect number of args should fail."""
    response = requests.get(f"{BASE_URL}/wrong1?foo=bar", timeout=TIMEOUT)
    assert response.status_code == 500


@pytest.mark.parametrize("nginx_server", [{"NGINX_CONF": NGINX_CONF}], indirect=True)
def test_only_scalars_supported(nginx_server):
    """Only scalars are supported, a function returning SETOF will fail."""
    response = requests.get(f"{BASE_URL}/wrong2", timeout=TIMEOUT)
    assert response.status_code == 500

@pytest.mark.parametrize("nginx_server", [{"NGINX_CONF": NGINX_CONF}], indirect=True)
def test_function_returns_null(nginx_server):
    """A pg function that returns null just returns an empty response body"""
    response = requests.get(f"{BASE_URL}/null_result", timeout=TIMEOUT)
    assert response.status_code == 200
    assert response.content == b""


@pytest.mark.parametrize("nginx_server", [{"NGINX_CONF": NGINX_CONF}], indirect=True)
def test_slow_function(nginx_server):
    """A slow pg function blocks a worker and makes a subsequent request wait"""
    sleep_seconds = 1

    # we use closing as a simple way (without a thread) to have the /sleep in flight while we send another request
    with closing(HTTPConnection(NGINX_HOST, timeout=sleep_seconds + 1)) as connection:
        connection.request("GET", f"/sleep?seconds={sleep_seconds}")

        wait_time = 0.1

        time.sleep(wait_time) # give some time for the sleep request to reach nginx worker

        start = time.monotonic()
        probe = requests.get(f"{BASE_URL}/probe", timeout=TIMEOUT)
        elapsed = time.monotonic() - start

        assert connection.getresponse().status == 200
        assert probe.status_code == 204
        assert elapsed + wait_time >= sleep_seconds


@pytest.mark.parametrize("nginx_server", [{"NGINX_CONF": NGINX_CONF}], indirect=True)
def test_big_resultset(nginx_server):
    """Buffering a large function result makes a subsequent request wait"""
    megabytes = 100
    with closing(HTTPConnection(NGINX_HOST, timeout=TIMEOUT)) as connection:
        connection.request("HEAD", f"/big_resultset?megabytes={megabytes}")
        time.sleep(0.1)

        start = time.monotonic()
        probe = requests.get(f"{BASE_URL}/probe", timeout=10)
        elapsed = time.monotonic() - start

        response = connection.getresponse()
        assert response.status == 200
        assert int(response.getheader("Content-Length")) == megabytes * 1024 * 1024
        assert probe.status_code == 204
        assert elapsed >= 0.1


@pytest.mark.parametrize("nginx_server", [{"NGINX_CONF": NGINX_CONF}], indirect=True)
def test_big_request(nginx_server):
    """Bufffering a big parameter makes a subsequent request wait"""
    parameter_size = 100 * 1024 * 1024 # 100mb
    path = "/ignore_param?ignored=" + "x" * parameter_size
    with closing(HTTPConnection(NGINX_HOST, timeout=TIMEOUT)) as connection:
        connection.request("HEAD", path)

        start = time.monotonic()
        probe = requests.get(f"{BASE_URL}/probe", timeout=TIMEOUT)
        elapsed = time.monotonic() - start

        response = connection.getresponse()
        assert response.status == 200
        assert probe.status_code == 204
        assert elapsed >= 0.1


@pytest.mark.parametrize("nginx_server", [{"NGINX_CONF": NGINX_CONF}], indirect=True)
def test_big_request_and_resultset(nginx_server):
    """Bufffering a big parameter and a big result set makes a subsequent request wait"""
    parameter_size = 100 * 1024 * 1024 # 100mb
    path = "/greetings?firstname=" + "x" * parameter_size + "&lastname=Doe"
    with closing(HTTPConnection(NGINX_HOST, timeout=TIMEOUT)) as connection:
        connection.request("HEAD", path)

        start = time.monotonic()
        probe = requests.get(f"{BASE_URL}/probe", timeout=TIMEOUT)
        elapsed = time.monotonic() - start

        response = connection.getresponse()
        assert response.status == 200
        assert int(response.getheader("Content-Length")) == parameter_size + len("Greetings  Doe")
        assert probe.status_code == 204
        assert elapsed >= 0.1


NAMEDATALEN = 64

NGINX_CONF_LONG_FUNC_NAME = f"""
daemon off;
pid        ./nginx.pid;

events {{}}

http {{
  access_log /dev/stdout;
  error_log /dev/stderr debug;

  server {{
    location /long_func_name {{
      pg_func {("x" * (NAMEDATALEN + 1))} $arg_name;
    }}
  }}
}}
"""


def test_function_name_exceeds_max_length_config():
    """A pg function with name exceeding NAMEDATALEN should fail at config parsing."""
    error = nginx_validate_config(NGINX_CONF_LONG_FUNC_NAME)
    assert error is not None
    assert "exceeds the allowed number of characters" in error
    assert "64" in error


FUNC_MAX_ARGS = 100

LONG_ARGS = " ".join(f"$http_host" for i in range(1, FUNC_MAX_ARGS + 2))

NGINX_CONF_LONG_ARGS = f"""
daemon off;
pid        ./nginx.pid;

events {{}}

http {{
  access_log /dev/stdout;
  error_log /dev/stderr debug;

  server {{
    location /long_args {{
      pg_func test_func {LONG_ARGS};
    }}
  }}
}}
"""


def test_function_exceeds_max_args_config():
    """A pg function with more than FUNC_MAX_ARGS (100) should fail at config parsing."""
    error = nginx_validate_config(NGINX_CONF_LONG_ARGS)
    assert error is not None
    assert "exceeds the allowed number" in error
    assert "100" in error


NGINX_CONF_NO_FUNC_NAME = """
daemon off;
pid        ./nginx.pid;

events {}

http {
  access_log /dev/stdout;
  error_log /dev/stderr debug;

  server {
    location /no_func {
      pg_func;
    }
  }
}
"""


def test_function_missing_name():
    """A pg function with missing function name should fail at config parsing."""
    error = nginx_validate_config(NGINX_CONF_NO_FUNC_NAME)
    assert error is not None
    assert "invalid number of arguments" in error


NGINX_CONF_DUPLICATE_PG_FUNC = """
daemon off;
pid        ./nginx.pid;

events {}

http {
  access_log /dev/stdout;
  error_log /dev/stderr debug;

  server {
    location /duplicate {
      pg_func test_func1 $arg_name;
      pg_func test_func2 $arg_name;
    }
  }
}
"""


def test_function_duplicate_pg_func():
    """A location with duplicate pg_func directives should fail at config parsing."""
    error = nginx_validate_config(NGINX_CONF_DUPLICATE_PG_FUNC)
    assert error is not None
    assert "\"pg_func\" directive is duplicated" in error
