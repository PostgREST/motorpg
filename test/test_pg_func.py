import os
import signal
import subprocess
import tempfile
import time

import pytest
import requests


NGINX_HOST = "127.0.0.1:8080"
BASE_URL = f"http://{NGINX_HOST}"

NGINX_CONF = """
daemon off;
pid        ./nginx.pid;

env PGDATA;
env PGHOST;
env PGUSER;
env PGDATABASE;

events {}

http {
  access_log /dev/stdout;
  error_log /dev/stderr debug;

  server {
    listen NGINX_HOST;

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
"""


@pytest.fixture(scope="module")
def nginx_server():
    project_root = os.path.abspath(".")

    # Use TEST_NGINX_BINARY from environment
    nginx_binary = os.path.realpath(os.environ["TEST_NGINX_BINARY"])

    # Use TEST_NGINX_GLOBALS from environment for additional nginx flags
    nginx_globals = os.environ.get("TEST_NGINX_GLOBALS", "")

    full_config = NGINX_CONF.replace("NGINX_HOST", NGINX_HOST)

    # Write temp config
    temp_config = tempfile.NamedTemporaryFile(mode="w", suffix=".conf", delete=False)
    temp_config.write(full_config)
    temp_config.close()
    temp_config_path = temp_config.name

    cmd = [
        nginx_binary,
        "-c", temp_config_path,
        "-p", os.path.join(project_root, "nix", "nginx-local"),
        "-e", "stderr",
        "-g", nginx_globals
    ]

    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)

    if proc.poll() is not None:
        _, stderr_output = proc.communicate(timeout=1)
        raise RuntimeError(
            f"{nginx_binary} exited with {proc.returncode}: {stderr_output}"
        )

    # wait for nginx to start
    time.sleep(0.1)

    try:
        yield
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=1)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait()

    # Clean up temp config file
    os.unlink(temp_config_path)

TIMEOUT=2

def test_function_no_args(nginx_server):
    """A pg function with no args should succeed."""
    response = requests.get(f"{BASE_URL}/buona_giornata", timeout=TIMEOUT).text
    assert response.strip() == "Buona Giornata"


def test_function_one_arg(nginx_server):
    """A pg function with one arg should succeed."""
    response = requests.get(f"{BASE_URL}/hello", params={"name": "john"}, timeout=TIMEOUT).text
    assert response.strip() == "hello there john"


def test_function_two_args(nginx_server):
    """A pg function with two args should succeed."""
    response = requests.get(f"{BASE_URL}/greetings", params={"firstname": "jane", "lastname": "doe"}, timeout=TIMEOUT).text
    assert response.strip() == "Greetings jane doe"


def test_function_args_empty(nginx_server):
    """A pg function using empty args should succeed."""
    response = requests.get(f"{BASE_URL}/greetings", timeout=TIMEOUT).text
    assert response.strip() == "Greetings"


def test_function_one_arg_one_header(nginx_server):
    """A pg function using one arg and one header should succeed."""
    response = requests.get(f"{BASE_URL}/greetings_mixed", params={"var": "from"}, timeout=TIMEOUT).text
    assert response.strip() == f"Greetings from {NGINX_HOST}"


def test_function_wrong_number_of_args(nginx_server):
    """A pg function with incorrect number of args should fail."""
    response = requests.get(f"{BASE_URL}/wrong1?foo=bar", timeout=TIMEOUT)
    assert response.status_code == 500


def test_only_scalars_supported(nginx_server):
    """Only scalars are supported, a function returning SETOF will fail."""
    response = requests.get(f"{BASE_URL}/wrong2", timeout=TIMEOUT)
    assert response.status_code == 500
