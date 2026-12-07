import json
import secrets
import subprocess
import sys
from urllib.error import HTTPError
from urllib.request import Request, urlopen


def request(path, expected, *, data=None, bearer=None, method=None):
    headers = {"Content-Type": "application/json"}
    if bearer:
        headers["Authorization"] = f"Bearer {bearer}"
    body = None if data is None else json.dumps(data).encode()
    req = Request("http://127.0.0.1:3200" + path, body, headers, method=method)
    try:
        response = urlopen(req, timeout=5)
    except HTTPError as error:
        response = error
    with response:
        if response.status not in expected:
            raise AssertionError(f"{path}: expected {expected}, received {response.status}")
        result = response.read()
    return json.loads(result) if result else None


def main():
    login = {
        "email": f"{secrets.token_hex(8)}@example.com",
        "password": secrets.token_urlsafe(24),
    }
    request("/signup", {200}, data=login)
    first = request("/token?grant_type=password", {200}, data=login)
    second = request("/token?grant_type=password", {200}, data=login)
    access = first["access_token"]
    print(f"Disposable Auth access token length: {len(access)} bytes", flush=True)
    user = request("/user", {200}, bearer=access)
    assert first["user"]["id"] == second["user"]["id"] == user["id"]
    assert user["is_anonymous"] is False
    subprocess.run(
        [sys.argv[1], "--issued-player"],
        input=f"{access}\n{json.dumps(user)}\n{user['id']}\n",
        text=True,
        check=True,
    )

    request("/user", {401, 403}, bearer="invalid")
    request("/logout?scope=local", {204}, bearer=access, method="POST")
    request(
        "/token?grant_type=refresh_token",
        {400, 401, 403},
        data={"refresh_token": first["refresh_token"]},
    )
    sibling = request(
        "/token?grant_type=refresh_token",
        {200},
        data={"refresh_token": second["refresh_token"]},
    )
    assert sibling["user"]["id"] == user["id"]
    print("H2_DISPOSABLE_AUTH_LOCAL_LOGOUT_PASS")


if __name__ == "__main__":
    main()
