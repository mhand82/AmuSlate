"""Validate the exact standalone migration against disposable PostgREST."""

from concurrent.futures import ThreadPoolExecutor
from threading import Barrier
from uuid import uuid4

from handoff2_postgrest_runtime import OWNER, RECIPIENT, OUTSIDER, bearer, expect, rpc


def together(tokens):
    start = Barrier(len(tokens), timeout=10)

    def call(token):
        start.wait()
        return expect(rpc("amuslate_ttt_matchmake", token, {}), 200)

    with ThreadPoolExecutor(max_workers=len(tokens)) as workers:
        return list(workers.map(call, tokens))


def main():
    owner, recipient, outsider = map(bearer, (OWNER, RECIPIENT, OUTSIDER))
    assert rpc("amuslate_ttt_matchmake", None, {})[0] in (401, 403, 404)
    assert together([owner] * 6) == [{"status": "waiting"}] * 6
    assert expect(rpc("amuslate_ttt_matchmake", owner, {"p_cancel": True}), 200) == {
        "status": "cancelled"
    }

    tokens = [owner, recipient] * 4
    responses = together(tokens)
    matches = {reply["match_id"] for reply in responses if reply["status"] == "matched"}
    assert len(matches) == 1, responses
    assert len({token for token, reply in zip(tokens, responses) if reply["status"] == "waiting"}) == 1
    match, = matches
    assert together([owner, recipient]) == [{"status": "matched", "match_id": match}] * 2
    args = {"p_match_id": match}
    snapshots = [expect(rpc("amuslate_ttt_board", token, args), 200) for token in (owner, recipient)]
    assert {snapshot["seat"] for snapshot in snapshots} == {0, 1}
    assert all(snapshot["board"] == "---------" and snapshot["version"] == 1 for snapshot in snapshots)
    expect(rpc("amuslate_ttt_board", outsider, args), 403, "42501")
    x, o = (owner, recipient) if snapshots[0]["seat"] == 0 else (recipient, owner)

    def move_args(version, board):
        return dict(args, p_action_id=str(uuid4()), p_expected_version=version,
                    p_public_state={"board": board}, p_next_active_seat=version % 2)

    first = move_args(1, "X--------")
    expect(rpc("amuslate_ttt_move", outsider, first), 403, "42501")
    expect(rpc("amuslate_ttt_move", o, first), 403, "42501")
    expect(rpc("amuslate_ttt_move", x, move_args(1, "XX-------")), 400, "22023")
    receipt = expect(rpc("amuslate_ttt_move", x, first), 200)
    assert receipt["version"] == 2
    for version, board in enumerate(("X---O----", "XX--O----", "XX--OO---", "XXX-OO---"), 2):
        receipt_after_turn = expect(
            rpc("amuslate_ttt_move", x if version % 2 else o, move_args(version, board)), 200
        )
        snapshot = expect(rpc("amuslate_ttt_board", o, args), 200)
        assert snapshot["board"] == board and snapshot["version"] == receipt_after_turn["version"]
    assert snapshot["completed"] is True
    assert expect(rpc("amuslate_ttt_move", x, first), 200) == receipt
    expect(rpc("amuslate_ttt_move", o, move_args(6, "XXX-OO--O")), 400, "22023")
    assert together([x, o]) == [{"status": "matched", "match_id": match}] * 2

    assert expect(rpc("amuslate_ttt_matchmake", x, {"p_new": True}), 200) == {"status": "waiting"}
    next_match = expect(rpc("amuslate_ttt_matchmake", o, {"p_new": True}), 200)
    assert next_match["status"] == "matched" and next_match["match_id"] != match
    print("H2_STANDALONE_MATCHMAKING_CONCURRENT_PLAY_AND_REMATCH_PASS")


if __name__ == "__main__":
    main()
