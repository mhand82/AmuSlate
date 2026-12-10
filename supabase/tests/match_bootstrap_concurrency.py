"""Isolated PostgreSQL CI only. Never run against a hosted database.

Hold the first RPC transaction open, observe the second backend actually
blocked by it, then release the first transaction. No sleep-based assumption
that concurrent requests overlapped.
"""
import json
import os
import subprocess
import tempfile
import time

A = "00000000-0000-0000-0000-000000000031"
B = "00000000-0000-0000-0000-000000000032"
C = "00000000-0000-0000-0000-000000000033"
GAME = "bootstrap-concurrency-test"
PSQL = ["psql", "-X", "-qAt", "-v", "ON_ERROR_STOP=1"]
ENV = dict(os.environ, PGOPTIONS="-c statement_timeout=30000 -c lock_timeout=25000")
FIRST = "amuslate-concurrency-first"
SECOND = "amuslate-concurrency-second"


def sql(statement):
    return subprocess.run(
        PSQL + ["-c", statement], env=ENV, text=True,
        capture_output=True, check=True, timeout=35
    ).stdout.strip()


def as_user(actor, statement):
    return (
        "set role authenticated; "
        f"set request.jwt.claim.sub = '{actor}'; "
        + statement + ";"
    )


def eventually(predicate, description, timeout=12):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if predicate():
            return
        time.sleep(0.05)
    raise AssertionError(description)


def race(actor1, statement1, actor2, statement2):
    """Return output of both committed transactions; fail if no real wait."""
    with tempfile.TemporaryFile() as output:
        first = subprocess.Popen(
            PSQL, env=dict(ENV, PGAPPNAME=FIRST), stdin=subprocess.PIPE,
            stdout=output, stderr=subprocess.STDOUT, text=True,
        )
        second = None

        def first_output():
            return os.pread(output.fileno(), 65536, 0).decode()

        try:
            first.stdin.write(
                "begin;\n" + as_user(actor1, statement1)
                + "\n\\echo FIRST_RPC_DONE\n"
            )
            first.stdin.flush()
            eventually(
                lambda: "FIRST_RPC_DONE" in first_output() or first.poll() is not None,
                "first RPC did not reach transaction barrier",
            )
            assert "FIRST_RPC_DONE" in first_output(), first_output()
            second = subprocess.Popen(
                PSQL + ["-c", as_user(actor2, statement2)],
                env=dict(ENV, PGAPPNAME=SECOND), text=True,
                stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            )

            def waiting():
                assert second.poll() is None, "second RPC exited before lock wait"
                return sql(
                    "select exists(select 1 from pg_stat_activity s "
                    "join pg_stat_activity f on f.pid=any(pg_blocking_pids(s.pid)) "
                    f"where s.application_name='{SECOND}' "
                    f"and f.application_name='{FIRST}' "
                    "and s.wait_event_type='Lock')"
                ) == "t"

            eventually(waiting, "second RPC never blocked on first transaction")
            first.stdin.write("commit;\n\\q\n")
            first.stdin.flush()
            first.wait(timeout=15)
            out2, err2 = second.communicate(timeout=15)
            assert first.returncode == 0, first_output()
            assert second.returncode == 0, err2
            out1 = first_output().split("FIRST_RPC_DONE", 1)[0].strip()
            return out1, out2.strip()
        finally:
            for proc in (second, first):
                if proc is not None:
                    if proc.poll() is None:
                        proc.kill()
                    proc.wait(timeout=5)
                    if proc.stdin is not None:
                        proc.stdin.close()
                    if proc.stdout is not None:
                        proc.stdout.close()
                    if proc.stderr is not None:
                        proc.stderr.close()


def create(n, invitees=(B,)):
    key = f"10000000-0000-0000-0000-{n:012d}"
    arr = ",".join(f"'{u}'::uuid" for u in invitees)
    return f"select public.create_match('{key}','{GAME}','async_test',array[{arr}])"


def accept(match):
    return f"select public.accept_match_invitation('{match}')"


def quit_(match):
    return f"select public.quit_match('{match}','self')"


def check(statement):
    assert sql("select (" + statement + ") is true") == "t", statement


def roster(match, version, count):
    check(
        f"exists(select 1 from public.matches where id='{match}' "
        f"and version={version} and status='pending' and active_seat=0) "
        f"and (select count(*) from public.match_players where match_id='{match}')={count} "
        f"and exists(select 1 from public.match_players where match_id='{match}' "
        f"and seat_index=0 and user_id='{A}' and not is_ai and status='active')"
    )


def ai_seat(match):
    check(
        f"exists(select 1 from public.match_players where match_id='{match}' "
        "and seat_index=1 and user_id is null and is_ai "
        "and ai_tier='intermediate' and status='active')"
    )


def main():
    sql(
        f"insert into auth.users(id) values ('{A}'),('{B}'),('{C}');"
        "insert into public.profiles(id,display_name) "
        f"select id,'concurrency-'||id::text from auth.users where id in ('{A}','{B}','{C}');"
        "insert into public.games(id,title,category,supported_modes,min_players,max_players) "
        f"values ('{GAME}','Concurrency fixture','grid_strategy',array['async_test'],2,3);"
    )
    # Same actor and action: one match, one receipt, identical acknowledgements.
    out1, out2 = race(A, create(31, (B, C)), A, create(31, (B, C)))
    ack = json.loads(out1)
    assert ack == json.loads(out2) and ack["version"] == 1
    match = ack["match_id"]
    roster(match, 1, 3)
    check(
        f"(select count(*) from public.matches where game_id='{GAME}')=1 "
        f"and (select count(*) from private.match_creation_receipts where actor_id='{A}')=1 "
        f"and exists(select 1 from public.match_players where match_id='{match}' "
        f"and seat_index=1 and user_id='{B}' and status='invited') "
        f"and exists(select 1 from public.match_players where match_id='{match}' "
        f"and seat_index=2 and user_id='{C}' and status='invited')"
    )
    # Simultaneous retry by the same invitee: only one version increment.
    out1, out2 = race(B, accept(match), B, accept(match))
    ack = json.loads(out1)
    assert ack == json.loads(out2) and ack["version"] == 2 and ack["seat_index"] == 1
    roster(match, 2, 3)
    check(
        f"(select count(*) from private.match_acceptance_receipts where match_id='{match}')=1 "
        f"and exists(select 1 from public.match_players where match_id='{match}' "
        f"and seat_index=1 and user_id='{B}' and status='active' and not is_ai)"
    )
    # Another invitee accepts while an existing player quits: both effects survive.
    out1, out2 = race(C, accept(match), B, quit_(match))
    assert json.loads(out1)["version"] == 3
    assert json.loads(out2)["version"] == 4
    roster(match, 4, 3)
    ai_seat(match)
    check(
        f"exists(select 1 from public.match_players where match_id='{match}' "
        f"and seat_index=2 and user_id='{C}' and status='active' and not is_ai) "
        f"and (select count(*) from private.match_acceptance_receipts where match_id='{match}')=2"
    )
    # Same invitee, quit wins: acceptance must fail with authorization error.
    match = json.loads(sql(as_user(A, create(32))))["match_id"]
    def denied_acceptance(match):
        return (
            "do $$ begin "
            f"perform public.accept_match_invitation('{match}'); "
            "raise exception 'acceptance after quit unexpectedly succeeded'; "
            "exception when sqlstate '42501' then null; end $$"
        )
    out1, _ = race(B, quit_(match), B, denied_acceptance(match))
    assert json.loads(out1)["version"] == 2
    roster(match, 2, 2)
    ai_seat(match)
    check(f"not exists(select 1 from private.match_acceptance_receipts where match_id='{match}')")
    # Same invitee, acceptance wins: subsequent quit still removes that human.
    match = json.loads(sql(as_user(A, create(33))))["match_id"]
    out1, out2 = race(B, accept(match), B, quit_(match))
    assert json.loads(out1)["version"] == 2 and json.loads(out2)["version"] == 3
    roster(match, 3, 2)
    ai_seat(match)
    check(f"(select count(*) from private.match_acceptance_receipts where match_id='{match}')=1")
    # A historical acceptance receipt must not resurrect a quit seat.
    sql(as_user(B, denied_acceptance(match)))
    print("MATCH_BOOTSTRAP_CONCURRENCY_PASSED")


if __name__ == "__main__":
    main()
