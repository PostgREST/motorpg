import os
import shutil
import subprocess
import tempfile
import time
from typing import Optional

import pytest


@pytest.fixture(scope="session")
def nginx_server(request):
    """
    A reusable nginx server, it uses session scope to not start and stop an nginx instance every time
    """
    nginx_conf = request.param.get("NGINX_CONF")

    project_root = os.path.abspath(".")

    nginx_binary = os.path.realpath(os.environ["TEST_NGINX_BINARY"])
    nginx_globals = os.environ.get("TEST_NGINX_GLOBALS", "")

    temp_dir = tempfile.mkdtemp(prefix="nginx_test_")

    with tempfile.NamedTemporaryFile(mode="w", suffix=".conf", delete=False) as temp_config:
        temp_config.write(nginx_conf)
        temp_config_path = temp_config.name

    cmd = [
        nginx_binary,
        "-c", temp_config_path,
        "-p", temp_dir,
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

        os.unlink(temp_config_path)
        shutil.rmtree(temp_dir, ignore_errors=True)


def nginx_validate_config(nginx_conf):
    """
    Validate nginx config via `nginx -t`
    """
    nginx_binary = os.path.realpath(os.environ["TEST_NGINX_BINARY"])
    nginx_globals = os.environ.get("TEST_NGINX_GLOBALS", "")

    temp_dir = tempfile.mkdtemp(prefix="nginx_test_")

    with tempfile.NamedTemporaryFile(mode="w", suffix=".conf", delete=False) as temp_config:
        temp_config.write(nginx_conf)
        temp_config_path = temp_config.name

    cmd = [
        nginx_binary,
        "-t",
        "-c", temp_config_path,
        "-p", temp_dir,
        "-e", "stderr",
        "-g", nginx_globals
    ]

    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    stdout_output, stderr_output = proc.communicate(timeout=1)

    # Clean up temp files
    os.unlink(temp_config_path)
    shutil.rmtree(temp_dir, ignore_errors=True)

    if proc.returncode != 0:
        return stderr_output.decode("utf-8")

    return None
