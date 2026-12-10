"""Isolated PostgreSQL CI only. Never run against a hosted database.

Hold the first RPC transaction open, observe the second backend actually
blocked by it, then release the first transaction. No sleep-based assumption
that concurrent requests overlapped.
"""
import hashlib
import json
import os
import subprocess
import tempfile
import time
from uuid import uuid4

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


def as_user(actor, statement, *, trusted=False):
    # Only the isolated CI database owner may simulate the private initializer.
    return (
        ("" if trusted else "set role authenticated; ")
        + f"set request.jwt.claim.sub = '{actor}'; "
        + statement + ";"
    )


def expect_error(statement, code):
    assert statement.startswith("select ")
    return (
        "do $$ begin perform " + statement[len("select "):] + "; "
        "raise exception 'expected rejection did not occur'; "
        f"exception when sqlstate '{code}' then null; end $$"
    )


def eventually(predicate, description, timeout=12):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if predicate():
            return
        time.sleep(0.05)
    raise AssertionError(description)


def race(actor1, statement1, actor2, statement2, *, trusted1=False, trusted2=False):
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
                "begin;\n" + as_user(actor1, statement1, trusted=trusted1)
                + "\n\\echo FIRST_RPC_DONE\n"
            )
            first.stdin.flush()
            eventually(
                lambda: "FIRST_RPC_DONE" in first_output() or first.poll() is not None,
                "first RPC did not reach transaction barrier",
            )
            assert "FIRST_RPC_DONE" in first_output(), first_output()
            second = subprocess.Popen(
                PSQL + ["-c", as_user(actor2, statement2, trusted=trusted2)],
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
    # Same action ID, different ordered payload: first commit wins, no extra seats.

    out1, _ = race(A, create(34, (B, C)), A,
                   expect_error(create(34, (C, B)), "22023"))
    match = json.loads(out1)["match_id"]
    roster(match, 1, 3)
    check(
        f"exists(select 1 from public.match_players where match_id='{match}' "
        f"and seat_index=1 and user_id='{B}' and status='invited') "
        f"and exists(select 1 from public.match_players where match_id='{match}' "
        f"and seat_index=2 and user_id='{C}' and status='invited') "
        f"and (select count(*) from private.match_creation_receipts where actor_id='{A}' "
        "and action_id='10000000-0000-0000-0000-000000000034')=1 "
        f"and (select count(*) from public.matches where game_id='{GAME}')=4"
    )
    # Administrator writes use scoped RPCs under the authenticated role.
    admin = "00000000-0000-0000-0000-000000000034"
    sql(f"insert into auth.users(id) values ('{admin}');"
        f"insert into public.profiles(id,display_name,role) values "
        f"('{admin}','concurrency-admin','admin');"
        f"select private.set_admin_permission('{admin}','groups.manage',true);"
        f"select private.set_admin_permission('{admin}','restrictions.manage',true);"
        f"select private.set_admin_permission('{admin}','devices.provision',true);")
    restrict = (
        f"select public.admin_create_game_restriction('{GAME}','{B}',null)"
    )
    unrestrict = (
        f"select public.admin_delete_game_restriction(id) from public.game_restrictions "
        f"where game_id='{GAME}' and target_user_id='{B}'"
    )
    # Policy wins: first acceptance observes committed restriction, no mutation.
    match = json.loads(sql(as_user(A, create(35))))["match_id"]
    race(admin, restrict, B, expect_error(accept(match), "42501"))
    roster(match, 1, 2)
    check(
        f"exists(select 1 from public.game_restrictions where game_id='{GAME}' "
        f"and target_user_id='{B}') "
        f"and exists(select 1 from public.match_players where match_id='{match}' "
        f"and seat_index=1 and user_id='{B}' and status='invited') "
        f"and not exists(select 1 from private.match_acceptance_receipts where match_id='{match}')"
    )
    sql(as_user(admin, unrestrict))
    # Acceptance wins: later policy write cannot retroactively alter the receipt.
    out1, _ = race(B, accept(match), admin, restrict)
    ack = json.loads(out1)
    assert ack["version"] == 2
    roster(match, 2, 2)
    check(
        f"exists(select 1 from public.game_restrictions where game_id='{GAME}' "
        f"and target_user_id='{B}') "
        f"and exists(select 1 from public.match_players where match_id='{match}' "
        f"and seat_index=1 and user_id='{B}' and status='active' and not is_ai) "
        f"and (select count(*) from private.match_acceptance_receipts where match_id='{match}')=1"
    )
    assert json.loads(sql(as_user(B, accept(match)))) == ack
    sql(as_user(admin, unrestrict))
    # Creator cancellation wins: a reserved invitee cannot activate a cancelled match.
    def cancel(match):
        return f"select public.quit_match('{match}','end')"

    def cancelled(match, version, player_status, receipts):
        check(
            f"exists(select 1 from public.matches where id='{match}' "
            f"and status='cancelled' and version={version} and active_seat=0) "
            f"and (select count(*) from public.match_players where match_id='{match}')=2 "
            f"and exists(select 1 from public.match_players where match_id='{match}' "
            f"and seat_index=0 and user_id='{A}' and status='active' and not is_ai) "
            f"and exists(select 1 from public.match_players where match_id='{match}' "
            f"and seat_index=1 and user_id='{B}' and status='{player_status}' and not is_ai) "
            f"and (select count(*) from private.match_acceptance_receipts where match_id='{match}')={receipts}"
        )

    match = json.loads(sql(as_user(A, create(36))))["match_id"]
    out1, _ = race(A, cancel(match), B, expect_error(accept(match), "55000"))
    assert json.loads(out1)["version"] == 2
    cancelled(match, 2, "invited", 0)
    # Acceptance wins: cancellation remains terminal, old ack is not current state.
    match = json.loads(sql(as_user(A, create(37))))["match_id"]
    out1, out2 = race(B, accept(match), A, cancel(match))
    ack = json.loads(out1)
    assert ack["version"] == 2 and json.loads(out2)["version"] == 3
    cancelled(match, 3, "active", 1)
    assert json.loads(sql(as_user(B, accept(match)))) == ack
    cancelled(match, 3, "active", 1)
    print("MATCH_BOOTSTRAP_POLICY_CONFLICT_CANCELLATION_PASSED")
    print("MATCH_BOOTSTRAP_CONCURRENCY_PASSED")

    # Private start gate: no role grant or public wrapper. Simulate the future
    # trusted transaction using the CI owner and a human JWT claim. All competing
    # public RPCs and administrator writes still use authenticated RLS.
    def gate(match, version):
        return f"select private.require_match_start_admission('{match}',{version})"

    def ready(n):
        match = json.loads(sql(as_user(A, create(n))))["match_id"]
        assert json.loads(sql(as_user(B, accept(match))))["version"] == 2
        return match

    def empty_pending(match, version):
        roster(match, version, 2)
        check(
            f"exists(select 1 from public.matches where id='{match}' "
            "and public_state='{}'::jsonb) "
            f"and not exists(select 1 from public.match_private_states where match_id='{match}') "
            f"and (select count(*) from private.match_acceptance_receipts where match_id='{match}')=1"
        )

    # Acceptance commits first; admission must observe the new roster/version.
    match = json.loads(sql(as_user(A, create(38))))["match_id"]
    out1, _ = race(B, accept(match), A, gate(match, 2), trusted2=True)
    assert json.loads(out1)["version"] == 2
    empty_pending(match, 2)

    # Two trusted admission checks serialize on the same parent row. Neither
    # activates the match or writes a receipt: this is not start idempotency.
    race(A, gate(match, 2), A, gate(match, 2), trusted1=True, trusted2=True)
    empty_pending(match, 2)

    # Gate wins: its locks survive until transaction commit and block quit.
    _, out2 = race(A, gate(match, 2), B, quit_(match), trusted1=True)
    assert json.loads(out2)["version"] == 3
    empty_pending(match, 3)
    ai_seat(match)
    sql(as_user(A, expect_error(gate(match, 3), "55000"), trusted=True))

    # Quit wins: a current-version start is still denied for unsupported AI.
    match = ready(39)
    out1, _ = race(B, quit_(match), A, expect_error(gate(match, 3), "55000"),
                   trusted2=True)
    assert json.loads(out1)["version"] == 3
    empty_pending(match, 3)
    ai_seat(match)

    # Group restriction already exists; actual admin membership insertion
    # changes eligibility without touching the match version.
    group = sql(as_user(admin, "select public.admin_create_group('start-concurrency')"))
    sql(as_user(admin, f"select public.admin_create_game_restriction('{GAME}',null,'{group}')"))
    join = f"select public.admin_set_group_member('{group}','{B}',true)"
    leave = f"select public.admin_set_group_member('{group}','{B}',false)"
    match = ready(40)
    race(admin, join, A, expect_error(gate(match, 2), "42501"), trusted2=True)
    empty_pending(match, 2)
    check(f"exists(select 1 from public.group_members where group_id='{group}' and user_id='{B}')")
    sql(as_user(admin, leave))
    # Gate wins: membership write waits; a fresh gate after commit must deny.
    race(A, gate(match, 2), admin, join, trusted1=True)
    empty_pending(match, 2)
    sql(as_user(A, expect_error(gate(match, 2), "42501"), trusted=True))
    sql(as_user(admin, leave))

    # Catalog writes contend on the game row, independent of roster version.
    disable = f"update public.games set is_active=false where id='{GAME}'"
    enable = f"update public.games set is_active=true where id='{GAME}'"
    race(admin, disable, A, expect_error(gate(match, 2), "42501"), trusted2=True)
    empty_pending(match, 2)
    check(f"exists(select 1 from public.games where id='{GAME}' and not is_active)")
    sql(as_user(admin, enable))
    race(A, gate(match, 2), admin, disable, trusted1=True)
    empty_pending(match, 2)
    sql(as_user(A, expect_error(gate(match, 2), "42501"), trusted=True))
    sql(as_user(admin, enable))
    sql(as_user(A, gate(match, 2), trusted=True))
    empty_pending(match, 2)
    print("MATCH_START_ADMISSION_CONCURRENCY_PASSED")




    # Actual private authoritative transactions, not admission-only simulation.
    # No new grants: only isolated CI owner executes private functions with JWT.
    sql("insert into public.games(id,title,category,supported_modes,min_players,max_players) "
        "values ('connect_four','Connect Four','grid_strategy',array['online'],2,2)")
    def key(n):
        return f"30000000-0000-0000-0000-{n:012d}"

    def new_match(n, *, accepted=True):
        cmd = f"select public.create_match('{key(n)}','connect_four','online',array['{B}'::uuid])"
        m = json.loads(sql(as_user(A, cmd)))["match_id"]
        if accepted:
            assert json.loads(sql(as_user(B, accept(m))))["version"] == 2
        return m

    def start(m, n, v=2):
        return f"select private.start_authoritative_match('{m}','{key(n)}',{v})"

    def move(m, n, v, col):
        return (f"select private.apply_authoritative_command('{m}','{key(n)}',{v},"
                + json.dumps({"column": col}).join(["'", "'::jsonb)"]))

    def trusted(actor, cmd):
        return sql(as_user(actor, cmd, trusted=True))

    def state(m, version, history, receipts, status="active"):
        hist = json.dumps(history)
        turn = f"active_seat={len(history)%2}" if status == "active" else "active_seat is null"
        check(
            f"exists(select 1 from public.matches where id='{m}' and version={version} "
            f"and status='{status}' and {turn} and engine_id='connect_four' and rules_version=1 "
            f"and public_state=private.connect_four_v1_replay('{hist}'::jsonb)) "
            f"and (select count(*) from private.authoritative_action_receipts where match_id='{m}')={receipts} "
            f"and (select count(*) from public.match_players where match_id='{m}' and status='active' and not is_ai)=2 "
            f"and not exists(select 1 from public.match_private_states where match_id='{m}')"
        )

    def txrace(actor1, cmd1, actor2, cmd2):
        return race(actor1, cmd1, actor2, cmd2, trusted1=True, trusted2=True)

    # Acceptance must commit before actual activation; start observes version 2.
    m = new_match(101, accepted=False)
    a1, a2 = race(B, accept(m), A, start(m, 201), trusted2=True)
    assert json.loads(a1)["version"] == 2 and json.loads(a2)["version"] == 3
    state(m, 3, [], 1)

    # Same start action produces exactly one initialization and one receipt.
    m = new_match(102)
    a1, a2 = txrace(A, start(m, 202), A, start(m, 202))
    start_ack = json.loads(a1)
    assert start_ack == json.loads(a2) and start_ack["version"] == 3
    state(m, 3, [], 1)

    # Same start action with changed version rejects, even after activation.
    m = new_match(103)
    txrace(A, start(m, 203), A, expect_error(start(m, 203, 3), "22023"))
    state(m, 3, [], 1)

    # Independent second start cannot reset an active match.
    m = new_match(104)
    txrace(A, start(m, 204), A, expect_error(start(m, 205, 3), "55000"))
    state(m, 3, [], 1)

    # Policy commits first: start fails without pin or receipt.
    m = new_match(105)
    restrict_cf = restrict.replace(GAME, "connect_four")
    unrestrict_cf = unrestrict.replace(GAME, "connect_four")
    race(admin, restrict_cf, A, expect_error(start(m, 206), "42501"), trusted2=True)
    empty_pending(m, 2)
    check(f"not exists(select 1 from private.authoritative_action_receipts where match_id='{m}') "
          f"and exists(select 1 from public.matches where id='{m}' and engine_id is null)")
    sql(as_user(admin, unrestrict_cf))

    # Start commits first: later restriction does not retroactively undo it.
    a1, _ = race(A, start(m, 206), admin, restrict_cf, trusted1=True)
    state(m, 3, [], 1)
    assert json.loads(trusted(A, start(m, 206))) == json.loads(a1)
    sql(as_user(admin, unrestrict_cf))

    # Actual start and first move serialize on the match lock.
    m = new_match(106)
    a1, a2 = txrace(A, start(m, 207), A, move(m, 208, 3, 0))
    assert json.loads(a1)["version"] == 3 and json.loads(a2)["version"] == 4
    state(m, 4, [0], 2)

    # Duplicate command retry under contention changes board/version once.
    m = new_match(107)
    trusted(A, start(m, 209))
    a1, a2 = txrace(A, move(m, 210, 3, 0), A, move(m, 210, 3, 0))
    first_ack = json.loads(a1)
    assert first_ack == json.loads(a2) and first_ack["version"] == 4
    state(m, 4, [0], 2)

    # Conflicting same-ID command and distinct stale command cannot advance.
    txrace(B, move(m, 211, 4, 0), B, expect_error(move(m, 211, 4, 1), "22023"))
    state(m, 5, [0, 0], 3)
    txrace(A, move(m, 212, 5, 1), A, expect_error(move(m, 213, 5, 2), "40001"))
    state(m, 6, [0, 0, 1], 4)

    # Two different actors with valid sequential versions both survive.
    a1, a2 = txrace(B, move(m, 214, 6, 1), A, move(m, 215, 7, 2))
    assert json.loads(a1)["version"] == 7 and json.loads(a2)["version"] == 8
    state(m, 8, [0, 0, 1, 1, 2], 6)
    assert json.loads(trusted(A, move(m, 210, 3, 0))) == first_ack

    # Winning move and identical retry serialize; final state cannot reopen.
    trusted(B, move(m, 216, 8, 2))
    a1, a2 = txrace(A, move(m, 217, 9, 3), A, move(m, 217, 9, 3))
    assert json.loads(a1) == json.loads(a2) and json.loads(a1)["status"] == "completed"
    state(m, 10, [0, 0, 1, 1, 2, 2, 3], 8, "completed")
    check(f"exists(select 1 from public.matches where id='{m}' and public_state->>'winner_seat'='0')")
    trusted(B, expect_error(move(m, 218, 10, 4), "55000"))
    state(m, 10, [0, 0, 1, 1, 2, 2, 3], 8, "completed")
    print("AUTHORITATIVE_ACTION_CONCURRENCY_PASSED: 12 races")


    # Actual creator cancellation races use the same lock and receipt namespace.
    # All private calls remain CI-owner simulations; no client privileges added.
    def end_all(m, n, v):
        return f"select private.cancel_authoritative_match('{m}','{key(n)}',{v})"

    def cancelled_state(m, version, history, receipts, cancel_key):
        state(m, version, history, receipts, "cancelled")
        check(
            f"exists(select 1 from public.match_players where match_id='{m}' "
            f"and seat_index=0 and user_id='{A}' and status='active' and not is_ai) "
            f"and exists(select 1 from public.match_players where match_id='{m}' "
            f"and seat_index=1 and user_id='{B}' and status='active' and not is_ai) "
            f"and exists(select 1 from private.authoritative_action_receipts where match_id='{m}' "
            f"and actor_id='{A}' and action_id='{key(cancel_key)}' "
            "and request_payload->>'kind'='cancel' "
            f"and (acknowledgement->>'version')::integer={version} "
            "and acknowledgement->>'status'='cancelled' "
            "and acknowledgement->'active_seat'='null'::jsonb)"
        )

    m = new_match(301)
    trusted(A, start(m, 401))
    # Duplicate end-for-all: exactly one terminal transition and receipt.
    a1, a2 = txrace(A, end_all(m, 402, 3), A, end_all(m, 402, 3))
    ack = json.loads(a1)
    assert ack == json.loads(a2) and ack["version"] == 4
    assert ack["action"] == "ended_for_everyone" and ack["active_seat"] is None
    cancelled_state(m, 4, [], 2, 402)

    # Conflicting same action ID is rejected even though already terminal.
    m = new_match(302)
    trusted(A, start(m, 403))
    txrace(A, end_all(m, 404, 3), A, expect_error(end_all(m, 404, 4), "22023"))
    cancelled_state(m, 4, [], 2, 404)

    # A distinct second cancellation cannot mutate a terminal game.
    m = new_match(303)
    trusted(A, start(m, 405))
    txrace(A, end_all(m, 406, 3), A, expect_error(end_all(m, 407, 4), "55000"))
    cancelled_state(m, 4, [], 2, 406)

    # Cancellation wins against the other player's valid next move.
    m = new_match(304)
    trusted(A, start(m, 408))
    trusted(A, move(m, 409, 3, 0))
    txrace(A, end_all(m, 410, 4), B, expect_error(move(m, 411, 4, 0), "55000"))
    cancelled_state(m, 5, [0], 3, 410)

    # Move wins: stale cancellation is rejected, then a fresh cancellation works.
    m = new_match(305)
    trusted(A, start(m, 412))
    trusted(A, move(m, 413, 3, 0))
    txrace(B, move(m, 414, 4, 0), A, expect_error(end_all(m, 415, 4), "40001"))
    state(m, 5, [0, 0], 3)
    trusted(A, end_all(m, 415, 5))
    cancelled_state(m, 6, [0, 0], 4, 415)

    # An exact historical command retry after cancellation returns only its old ack.
    m = new_match(306)
    trusted(A, start(m, 416))
    prior = json.loads(trusted(A, move(m, 417, 3, 0)))
    _, a2 = txrace(A, end_all(m, 418, 4), A, move(m, 417, 3, 0))
    assert json.loads(a2) == prior and prior["status"] == "active"
    cancelled_state(m, 5, [0], 3, 418)

    def near_win(n, first_key):
        m = new_match(n)
        trusted(A, start(m, first_key))
        for i, col in enumerate([0, 0, 1, 1, 2, 2]):
            trusted(A if i % 2 == 0 else B, move(m, first_key+i+1, 3+i, col))
        state(m, 9, [0, 0, 1, 1, 2, 2], 7)
        return m

    # Cancellation before the winning command retains an unfinished board.
    m = near_win(307, 430)
    txrace(A, end_all(m, 437, 9), A, expect_error(move(m, 438, 9, 3), "55000"))
    cancelled_state(m, 10, [0, 0, 1, 1, 2, 2], 8, 437)
    check(f"exists(select 1 from public.matches where id='{m}' "
          "and public_state->'winner_seat'='null'::jsonb)")

    # A natural win commits first; a competing cancellation cannot erase it.
    m = near_win(308, 440)
    a1, _ = txrace(A, move(m, 447, 9, 3), A, expect_error(end_all(m, 448, 9), "55000"))
    assert json.loads(a1)["status"] == "completed"
    state(m, 10, [0, 0, 1, 1, 2, 2, 3], 8, "completed")
    check(f"exists(select 1 from public.matches where id='{m}' and public_state->>'winner_seat'='0')")
    print("AUTHORITATIVE_CANCEL_CONCURRENCY_PASSED: 8 races")


    def quit_match(m, n, v):
        return f"select private.quit_authoritative_match('{m}','{key(n)}',{v})"

    def ai(m, v):
        return f"select private.execute_authoritative_ai_turn('{m}',{v})"

    def ai_fixture(n, *, ready=True):
        m = new_match(n)
        trusted(A, start(m, n + 1))
        trusted(B, quit_match(m, n + 2, 3))
        if ready:
            trusted(A, move(m, n + 3, 4, 0))
        return m

    def ai_state(m, version, history, human_receipts, ai_receipts, humans, status="active"):
        turn = f"active_seat={len(history)%2}" if status == "active" else "active_seat is null"
        check(
            f"exists(select 1 from public.matches where id='{m}' and version={version} "
            f"and status='{status}' and {turn} and creator_id='{A}' "
            f"and public_state=private.connect_four_v1_replay('{json.dumps(history)}'::jsonb)) "
            f"and (select count(*) from private.authoritative_action_receipts where match_id='{m}')={human_receipts} "
            f"and (select count(*) from private.authoritative_ai_receipts where match_id='{m}')={ai_receipts} "
            f"and (select count(*) from public.match_players where match_id='{m}' and status='active' and not is_ai)={humans} "
            f"and not exists(select 1 from private.authoritative_ai_jobs where match_id='{m}')"
        )

    # Both workers see the same committed receipt; the board advances once.
    m = ai_fixture(501)
    a1, a2 = txrace("", ai(m, 5), "", ai(m, 5))
    ack = json.loads(a1)
    assert ack == json.loads(a2) and ack["version"] == 6
    ai_state(m, 6, [0, ack["command"]["column"]], 3, 1, 1)

    # A human move commits the AI job before the worker can acquire the match lock.
    m = ai_fixture(511, ready=False)
    _, a2 = txrace(A, move(m, 514, 4, 0), "", ai(m, 5))
    ack = json.loads(a2)
    ai_state(m, 6, [0, ack["command"]["column"]], 3, 1, 1)

    # An AI move rotates the turn back to the human under the same lock.
    m = ai_fixture(521)
    a1, a2 = txrace("", ai(m, 5), A, move(m, 525, 6, 1))
    ack = json.loads(a1)
    assert json.loads(a2)["version"] == 7
    check(
        f"exists(select 1 from public.matches m join private.authoritative_ai_jobs j on j.match_id=m.id "
        f"where m.id='{m}' and m.version=7 and j.expected_version=7 "
        f"and m.public_state=private.connect_four_v1_replay('[0,{ack['command']['column']},1]'::jsonb))"
    )
    trusted(A, end_all(m, 526, 7))

    # Cancellation removes a pending AI job. If AI wins the lock first,
    # the old cancellation version is stale and a fresh request can proceed.
    m = ai_fixture(531)
    _, a2 = txrace(A, end_all(m, 535, 5), "", f"select ({ai(m, 5)}) is null")
    assert a2 == "t"
    ai_state(m, 6, [0], 4, 0, 1, "cancelled")

    m = ai_fixture(541)
    a1, _ = txrace("", ai(m, 5), A, expect_error(end_all(m, 545, 5), "40001"))
    ack = json.loads(a1)
    trusted(A, end_all(m, 545, 6))
    assert json.loads(trusted("", ai(m, 5))) == ack
    ai_state(m, 7, [0, ack["command"]["column"]], 4, 1, 1, "cancelled")

    # The last human can terminate before AI runs, or after a committed move.
    m = ai_fixture(551)
    _, a2 = txrace(A, quit_match(m, 555, 5), "", f"select ({ai(m, 5)}) is null")
    assert a2 == "t"
    ai_state(m, 6, [0], 4, 0, 0, "cancelled")

    m = ai_fixture(561)
    a1, _ = txrace("", ai(m, 5), A, expect_error(quit_match(m, 565, 5), "40001"))
    ack = json.loads(a1)
    trusted(A, quit_match(m, 565, 6))
    ai_state(m, 7, [0, ack["command"]["column"]], 4, 1, 0, "cancelled")

    # The creator permanently loses cancellation authority after self-quit.
    m = new_match(571)
    trusted(A, start(m, 572))
    txrace(A, quit_match(m, 573, 3), A, expect_error(end_all(m, 574, 4), "42501"))
    result = subprocess.run(
        ["bash", "supabase/review-drafts/run_authoritative_ai_worker.sh", "--once"],
        env=dict(ENV, PGUSER="amuslate_ai_worker_test"),
        text=True, capture_output=True, check=True, timeout=35,
    )
    assert result.stdout.strip() == "t"
    ack = json.loads(trusted("", ai(m, 4)))
    assert ack["match_id"] == m and ack["expected_version"] == 4
    ai_state(m, 5, [ack["command"]["column"]], 2, 1, 1)
    print("AUTHORITATIVE_AI_CONCURRENCY_PASSED: 8 races")


    def account(n):
        actor = key(n)
        sql(f"insert into auth.users(id) values ('{actor}'); "
            f"insert into public.profiles(id,display_name) values ('{actor}','erasable-{n}')")
        return actor

    def erase(actor):
        return f"set local role amuslate_auth_admin_test; delete from auth.users where id='{actor}'"

    def invitation(n, invitee):
        return f"select public.create_match('{key(n)}','connect_four','online',array['{invitee}'::uuid])"

    def erasure_match(n, creator, invitee):
        m = json.loads(sql(as_user(creator, invitation(n, invitee))))["match_id"]
        sql(as_user(invitee, accept(m)))
        trusted(creator, start(m, n + 1))
        return m

    def assert_erased(actor):
        check(f"not exists(select 1 from auth.users where id='{actor}') "
              f"and not exists(select 1 from public.profiles where id='{actor}') "
              f"and exists(select 1 from private.account_identities where id='{actor}' and retired_at is not null)")

    # Erasure advances the pinned roster version; a queued stale human move sees the new version.
    actor = account(601)
    m = erasure_match(602, A, actor)
    txrace("", erase(actor), A, expect_error(move(m, 604, 3, 0), "40001"))
    ai_state(m, 4, [], 1, 0, 1)
    assert_erased(actor)

    # A committed human move is retained, and erasure schedules the newly replaced next seat.
    actor = account(611)
    m = erasure_match(612, A, actor)
    txrace(A, move(m, 614, 3, 0), "", erase(actor))
    check(f"exists(select 1 from public.matches m join private.authoritative_ai_jobs j on j.match_id=m.id "
          f"where m.id='{m}' and m.version=5 and j.expected_version=5 "
          "and m.public_state=private.connect_four_v1_replay('[0]'))")
    trusted(A, end_all(m, 615, 5))
    assert_erased(actor)

    def erasure_ai_fixture(n):
        actor = account(n)
        m = erasure_match(n + 1, actor, B)
        trusted(B, quit_match(m, n + 3, 3))
        trusted(actor, move(m, n + 4, 4, 0))
        return actor, m

    # If last-human erasure owns the match lock, no AI command is processed.
    actor, m = erasure_ai_fixture(621)
    _, out = txrace("", erase(actor), "", f"select ({ai(m, 5)}) is null")
    assert out == "t"
    check(f"exists(select 1 from public.matches where id='{m}' and version=6 and status='cancelled' "
          "and active_seat is null and public_state=private.connect_four_v1_replay('[0]')) "
          f"and not exists(select 1 from private.authoritative_ai_jobs where match_id='{m}') "
          f"and not exists(select 1 from private.authoritative_ai_receipts where match_id='{m}')")
    assert_erased(actor)

    # If AI owns the lock first, erasure preserves the committed board and AI receipt.
    actor, m = erasure_ai_fixture(631)
    out, _ = txrace("", ai(m, 5), "", erase(actor))
    ack = json.loads(out)
    check(f"exists(select 1 from public.matches where id='{m}' and version=7 and status='cancelled' "
          f"and active_seat is null and public_state=private.connect_four_v1_replay('[0,{ack['command']['column']}]')) "
          f"and not exists(select 1 from private.authoritative_ai_jobs where match_id='{m}')")
    assert json.loads(trusted("", ai(m, 5))) == ack
    assert_erased(actor)

    # Simultaneous erasures serialize through the match and the last human closes it.
    first_actor, second_actor = account(641), account(642)
    m = erasure_match(643, first_actor, second_actor)
    txrace("", erase(first_actor), "", erase(second_actor))
    check(f"exists(select 1 from public.matches where id='{m}' and version=5 and status='cancelled') "
          f"and (select count(*) from private.authoritative_departures where match_id='{m}' and reason='account_deleted')=2 "
          f"and not exists(select 1 from private.authoritative_ai_jobs where match_id='{m}')")
    assert_erased(first_actor)
    assert_erased(second_actor)

    # Concurrent invitations either get denied or become a closed pending roster.
    actor = account(651)
    race("", erase(actor), A, expect_error(invitation(652, actor), "42501"), trusted1=True)
    check(f"not exists(select 1 from private.match_creation_receipts where actor_id='{A}' and action_id='{key(652)}')")
    assert_erased(actor)

    actor = account(661)
    out, _ = race(A, invitation(662, actor), "", erase(actor), trusted2=True)
    m = json.loads(out)["match_id"]
    check(f"exists(select 1 from public.matches where id='{m}' and version=2 and status='cancelled') "
          f"and exists(select 1 from public.match_players where match_id='{m}' and seat_index=1 "
          "and user_id is null and status='account_deleted') "
          f"and exists(select 1 from private.match_creation_receipts where match_id='{m}' and not (request ? 'invitees'))")
    assert_erased(actor)

    def pairing_fixture(n):
        uid = f"console-pairing-{n}"
        attempt = key(10000 + n)
        code = f"{n:016x}"
        poll_token = hashlib.sha256(f"poll:{n}".encode()).hexdigest()
        checkin_token = hashlib.sha256(f"checkin:{n}".encode()).hexdigest()
        digest = lambda value: hashlib.sha256(value.encode()).hexdigest()
        provision = f"select public.admin_provision_device('{uid}','Inventory')"
        enrollment = json.loads(sql(as_user(admin, provision)))
        begin = ("set local role service_role; "
                 f"select public.begin_device_pairing('{uid}','{enrollment['setup_key']}','{attempt}',"
                 f"'{digest(code)}','{digest(poll_token)}','{digest(checkin_token)}')")
        confirm = f"select public.confirm_device_pairing('{uid}','{code}')"
        poll = f"select public.poll_device_pairing('{attempt}','{poll_token}')"
        return enrollment["device_id"], begin, confirm, provision, poll, checkin_token

    actor = account(671)
    device, begin, claim, _, _, _ = pairing_fixture(671)
    sql(begin)
    race("", erase(actor), actor, expect_error(claim, "42501"), trusted1=True)
    check(f"exists(select 1 from public.devices where id='{device}' and owner_id is null and credential_hash is null) "
          f"and exists(select 1 from private.device_pairing_attempts where device_id='{device}' and paired_at is null)")
    assert_erased(actor)

    actor = account(681)
    device, begin, claim, _, _, _ = pairing_fixture(681)
    sql(begin)
    race(actor, claim, "", erase(actor), trusted2=True)
    check(f"exists(select 1 from public.devices where id='{device}' and owner_id is null and credential_hash is null) "
          f"and not exists(select 1 from private.device_pairing_attempts where device_id='{device}')")
    assert_erased(actor)

    print("ACCOUNT_ERASURE_CONCURRENCY_PASSED: 9 races")


    # Test two authenticated clients with the API's future grants in this
    # disposable database. The draft and fixture both close the grants.
    client_functions = (
        "public.start_authoritative_match(uuid,uuid,integer),"
        "public.apply_authoritative_command(uuid,uuid,integer,jsonb),"
        "public.quit_authoritative_match(uuid,uuid,integer),"
        "public.get_authoritative_match(uuid)"
    )
    sql(f"grant execute on function {client_functions} to authenticated")
    try:
        m = new_match(701)
        sql(as_user(A, start(m, 702).replace("private.", "public.", 1)))
        first_move = move(m, 703, 3, 0).replace("private.", "public.", 1)
        a1, a2 = race(A, first_move, A, first_move)
        assert json.loads(a1) == json.loads(a2) and json.loads(a1)["version"] == 4
        state(m, 4, [0], 2)

        opponent_move = move(m, 704, 4, 1).replace("private.", "public.", 1)
        conflicting = move(m, 705, 4, 2).replace("private.", "public.", 1)
        race(B, opponent_move, B, expect_error(conflicting, "40001"))
        state(m, 5, [0, 1], 3)

        departure = quit_match(m, 706, 5).replace("private.", "public.", 1)
        departing_move = move(m, 707, 5, 0).replace("private.", "public.", 1)
        race(A, departure, A, expect_error(departing_move, "42501"))
        sql(as_user(A, expect_error(f"select public.get_authoritative_match('{m}')", "42501")))
        latest = json.loads(sql(as_user(B, f"select public.get_authoritative_match('{m}')")))
        assert latest["version"] == 6 and latest["your_seat"] == 1 and not latest["can_cancel"]
        assert latest["seats"][0]["is_ai"] and latest["active_seat"] == 0
        sql(as_user(B, quit_match(m, 708, 6).replace("private.", "public.", 1)))
    finally:
        sql(f"revoke execute on function {client_functions} from authenticated")

    print("AUTHORITATIVE_API_CONCURRENCY_PASSED: 3 races")


    account_functions = (
        "public.register_player_account(text,text,text,text),"
        "public.set_my_display_preference(text)"
    )

    def raw_auth_account(n):
        actor = key(n)
        sql(f"insert into auth.users(id) values ('{actor}')")
        return actor

    def register(username):
        return f"select public.register_player_account('Concurrent','Registration','{username}','username')"

    sql(f"grant execute on function {account_functions} to authenticated")
    try:
        actor = raw_auth_account(801)
        a1, a2 = race(actor, register("retry_801"), actor, register("retry_801"))
        assert json.loads(a1) == json.loads(a2)
        check(f"(select count(*) from private.account_details where account_id='{actor}')=1")

        winning_actor, losing_actor = raw_auth_account(811), raw_auth_account(812)
        race(winning_actor, register("HandleCase"), losing_actor,
             expect_error(register("handlecase"), "23505"))
        check(f"exists(select 1 from private.account_details where account_id='{winning_actor}' "
              "and username='HandleCase') "
              f"and not exists(select 1 from private.account_details where account_id='{losing_actor}') "
              f"and not exists(select 1 from public.profiles where id='{losing_actor}')")

        actor = raw_auth_account(821)
        sql(as_user(actor, register("privacy821")))
        update_preference = "select public.set_my_display_preference('first_name')"
        race("", erase(actor), actor, expect_error(update_preference, "42501"), trusted1=True)
        assert_erased(actor)
        check(f"not exists(select 1 from private.account_details where account_id='{actor}')")
    finally:
        sql(f"revoke execute on function {account_functions} from authenticated")

    print("ACCOUNT_PROFILE_CONCURRENCY_PASSED: 3 races")


    def location_fixture(n):
        device = key(n)
        token = "isolated-location-race-token"
        sql("insert into public.devices(id,hardware_uid,friendly_name,owner_id,credential_hash) "
            f"values ('{device}','consent-race-{n}','Test console','{A}',"
            f"encode(extensions.digest('{token}','sha256'),'hex'))")
        sql(as_user(A, f"select public.set_device_location_tracking('{device}',true)"))
        result = sql(as_user(A, f"select public.request_device_location_once('{device}')"))
        generation = json.loads(result)["location_request_version"]
        estimate = json.dumps({"lat": 14, "lon": 15, "accuracy_m": 100, "confidence": 0.9, "provider": "fixture"})
        record = ("set local role service_role; "
                  f"select public.record_device_checkin('{device}','{token}',now(),88,'[]',"
                  f"'{json.dumps(['nearby'])}','{estimate}',true,{generation})")
        found = f"select public.set_device_lost('{device}',false)"
        return device, record, found

    device, record, found = location_fixture(901)
    _, out = race(A, found, "", record, trusted2=True)
    checkin = json.loads(out)["checkin_id"]
    check(f"exists(select 1 from public.device_checkins where id='{checkin}' "
          "and nearby_units is null and resolved_location is null) "
          f"and not exists(select 1 from public.device_location_events where device_id='{device}')")

    device, record, found = location_fixture(911)
    out, _ = race("", record, A, found, trusted1=True)
    checkin = json.loads(out)["checkin_id"]
    check(f"exists(select 1 from public.device_checkins where id='{checkin}' and resolved_location is not null) "
          f"and exists(select 1 from public.device_location_events where device_id='{device}') "
          f"and not exists(select 1 from public.device_alert_outbox where device_id='{device}')")

    print("DEVICE_LOCATION_CONSENT_CONCURRENCY_PASSED: 2 races")


    # Revocation waits for an in-flight command, and a queued command behind
    # a committed revoke cannot rely on its original session claims.
    grant_group = f"select private.set_admin_permission('{admin}','groups.manage',true)"
    revoke_group = f"select private.set_admin_permission('{admin}','groups.manage',false)"
    create_group = "select public.admin_create_group('revocation-fixture')"
    race("", revoke_group, admin, expect_error(create_group, "42501"), trusted1=True)
    check("not exists(select 1 from public.groups where name='revocation-fixture')")
    sql(grant_group)
    raced_group, _ = race(admin, create_group, "", revoke_group, trusted2=True)
    check(f"exists(select 1 from private.admin_audit_events where actor_id='{admin}' "
          f"and resource='groups' and after_state->>'group_id'='{raced_group}') "
          f"and not exists(select 1 from private.admin_permissions where account_id='{admin}' "
          "and permission='groups.manage')")
    sql(grant_group)

    # A restriction and deletion of its target group serialize on the group.
    raced_group = sql(as_user(admin, "select public.admin_create_group('target-race')"))
    add_rule = f"select public.admin_create_game_restriction('connect_four',null,'{raced_group}')"
    remove_group = f"select public.admin_delete_group('{raced_group}')"
    rule, _ = race(admin, add_rule, admin, expect_error(remove_group, "55000"))
    check(f"exists(select 1 from public.game_restrictions where id='{rule}' and target_group_id='{raced_group}')")
    sql(as_user(admin, f"select public.admin_delete_game_restriction('{rule}')"))
    race(admin, remove_group, admin, expect_error(add_rule, "23503"))
    check(f"not exists(select 1 from public.groups where id='{raced_group}') "
          f"and not exists(select 1 from public.game_restrictions where target_group_id='{raced_group}')")

    print("SCOPED_ADMIN_POLICY_CONCURRENCY_PASSED: 4 races")


    device, begin, confirm, _, _, _ = pairing_fixture(931)
    first, second = txrace("", begin, "", begin)
    assert json.loads(first) == json.loads(second)
    check(f"(select count(*) from public.device_audit_events "
          f"where device_id='{device}' and action='pairing_started')=1")
    race(A, confirm, B, expect_error(confirm, "42501"))
    check(f"exists(select 1 from public.devices where id='{device}' and owner_id='{A}') "
          f"and (select count(*) from public.device_audit_events where device_id='{device}' and action='claimed')=1")

    device, begin, confirm, _, _, _ = pairing_fixture(941)
    sql(begin)
    first, second = race(B, confirm, B, confirm)
    assert json.loads(first) == json.loads(second)
    check(f"(select count(*) from public.device_audit_events where device_id='{device}' and action='claimed')=1")

    device, begin, _, provision, poll, _ = pairing_fixture(951)
    # An older provisioning key must fail after reissue.
    begin_call = begin.split("; ", 1)[1]
    race(admin, provision, "", expect_error(begin_call, "42501"), trusted2=True)
    check(f"not exists(select 1 from private.device_pairing_attempts where device_id='{device}')")

    device, begin, _, provision, poll, _ = pairing_fixture(961)
    race("", begin, admin, provision, trusted1=True)
    sql(as_user("", expect_error(poll, "42501"), trusted=True))
    check(f"not exists(select 1 from private.device_pairing_attempts where device_id='{device}')")

    for n, revoke_first in [(971, True), (981, False)]:
        device, begin, confirm, _, _, token = pairing_fixture(n)
        sql(begin)
        sql(as_user(A, confirm))
        revoke = f"select public.revoke_device_pairing('{device}')"
        checkin = f"select public.record_device_checkin('{device}','{token}',now(),85,'[]')"
        if revoke_first:
            race(A, revoke, "", expect_error(checkin, "28000"), trusted2=True)
        else:
            race("", "set local role service_role; " + checkin, A, revoke, trusted1=True)
        check(f"exists(select 1 from public.devices where id='{device}' "
              "and owner_id is null and credential_hash is null) "
              f"and not exists(select 1 from public.device_checkins where device_id='{device}') "
              f"and not exists(select 1 from private.device_pairing_attempts where device_id='{device}')")

    print("DEVICE_PAIRING_CONCURRENCY_PASSED: 7 races")


    device = key(995)
    sql(f"insert into public.devices(id,hardware_uid,friendly_name,owner_id,location_tracking_enabled) "
        f"values ('{device}','recovery-scope-fixture','Owner console','{A}',true)")
    grant_recovery = f"select private.set_admin_permission('{admin}','devices.recover',true)"
    revoke_recovery = f"select private.set_admin_permission('{admin}','devices.recover',false)"
    request_location = f"select public.request_device_location_once('{device}')"

    sql(grant_recovery)
    race("", revoke_recovery, admin, expect_error(request_location, "42501"), trusted1=True)
    check(f"exists(select 1 from public.devices where id='{device}' and not request_location_next_wake) "
          f"and not exists(select 1 from public.device_audit_events where device_id='{device}')")

    sql(grant_recovery)
    race(admin, request_location, "", revoke_recovery, trusted2=True)
    check(f"exists(select 1 from public.devices where id='{device}' and request_location_next_wake) "
          f"and exists(select 1 from public.device_audit_events where device_id='{device}' "
          f"and actor_id='{admin}' and owner_id='{A}' and action='location_requested') "
          f"and not exists(select 1 from private.admin_permissions where account_id='{admin}' "
          "and permission='devices.recover')")

    print("DEVICE_RECOVERY_SCOPE_CONCURRENCY_PASSED: 2 races")

    check_cloud_checkpoint_races()


def check_cloud_checkpoint_races():
    game = "cloud-checkpoint-lock-fixture"
    first_actor, write_first, erase_first = (str(uuid4()) for _ in range(3))
    users = ",".join(f"('{account}')" for account in (first_actor, write_first, erase_first))
    sql(f"insert into auth.users(id) values {users}; "
        "insert into public.profiles(id,display_name) "
        "select id,'cloud-concurrency-'||id::text from auth.users "
        f"where id in ('{first_actor}','{write_first}','{erase_first}'); "
        "insert into public.games(id,title,category) values "
        f"('{game}','Cloud lock fixture','grid_strategy') on conflict(id) do nothing")

    def write(version, turn):
        state = json.dumps({"turn": turn})
        return f"select public.write_my_cloud_checkpoint('{game}','{uuid4()}',{version},1,'{state}')"

    def erase(account):
        return f"delete from auth.users where id='{account}'"

    # The first revision has no row to lock. Both writes acquire the same
    # checkpoint transaction lock and compare revisions after acquiring it.
    out, _ = race(first_actor, write(0, 1), first_actor, expect_error(write(0, 2), "PT409"))
    assert json.loads(out)["revision"] == 1
    check(f"exists(select 1 from private.owner_cloud_checkpoints where owner_id='{first_actor}' "
          f"and game_id='{game}' and revision=1 and state->>'turn'='1')")

    retry = write(1, 3)
    first, second = race(first_actor, retry, first_actor, retry)
    assert json.loads(first) == json.loads(second) and json.loads(first)["revision"] == 2

    # The first transaction holds the lifecycle lock until commit. Account
    # erasure either removes the committed save or causes the waiting write to fail.
    out, _ = race(write_first, write(0, 4), "", erase(write_first), trusted2=True)
    assert json.loads(out)["revision"] == 1
    race("", erase(erase_first), erase_first, expect_error(write(0, 5), "42501"), trusted1=True)
    for actor in (write_first, erase_first):
        check(f"not exists(select 1 from private.owner_cloud_checkpoints where owner_id='{actor}') "
              f"and not exists(select 1 from auth.users where id='{actor}') "
              f"and exists(select 1 from private.account_identities where id='{actor}' and retired_at is not null)")

    print("CLOUD_CHECKPOINT_CONCURRENCY_PASSED: 4 races")


if __name__ == "__main__":
    main()
