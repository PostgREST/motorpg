import pytest
import requests

TIMEOUT = 2


NGINX_HOST = "127.0.0.1:8080"
BASE_URL = f"http://{NGINX_HOST}"

NGINX_CONF = f"""
daemon off;
pid        ./nginx.pid;

env PGDATA;
env PGHOST;
env PGUSER;
env PGDATABASE;

events {{}}

http {{
  access_log /dev/stdout;
  error_log /dev/stderr debug;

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

    location /wrong2 {{
      pg_func some_rows;
    }}
  }}
}}
"""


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
