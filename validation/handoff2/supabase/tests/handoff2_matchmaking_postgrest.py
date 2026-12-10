"""Exercise overlapping matchmaking requests through disposable PostgREST."""

from concurrent.futures import ThreadPoolExecutor
from threading import Barrier

from handoff2_postgrest_runtime import OWNER, RECIPIENT, OUTSIDER, bearer, expect, request, rpc


def queue(token):
    return expect(rpc("tic_tac_toe_matchmaking", token, {"p_cancel": False}), 200)


def together(tokens):
    start = Barrier(len(tokens), timeout=10)

    def call(token):
        start.wait()
        return queue(token)

    with ThreadPoolExecutor(max_workers=len(tokens)) as clients:
        return list(clients.map(call, tokens))


def main():
    owner, recipient, outsider = map(bearer, (OWNER, RECIPIENT, OUTSIDER))
    assert together([owner] * 6) == [{"status": "waiting"}] * 6
    expect(rpc("tic_tac_toe_matchmaking", owner, {"p_cancel": True}), 200)

    tokens = [owner, recipient] * 4
    results = together(tokens)
    ids = {result["match_id"] for result in results if result["status"] == "matched"}
    assert len(ids) == 1, results
    waiting = {token for token, result in zip(tokens, results) if result == {"status": "waiting"}}
    assert len(waiting) == 1, results
    match = ids.pop()
    assignment = {"status": "matched", "match_id": match}
    assert queue(owner) == queue(recipient) == assignment

    seats_path = f"/match_players?select=seat_index,user_id&match_id=eq.{match}&order=seat_index"
    seats = expect(request(seats_path, owner), 200)
    assert [seat["seat_index"] for seat in seats] == [0, 1]
    assert {seat["user_id"] for seat in seats} == {OWNER, RECIPIENT}
    assert expect(request(seats_path, recipient), 200) == seats
    expect(request("/match_players", bearer(seats[0]["user_id"]), {
        "match_id": match, "seat_index": 2, "user_id": OUTSIDER, "status": "active",
    }), 403, "42501")
    assert expect(request(seats_path, outsider), 200) == []
    assert queue(outsider) == {"status": "waiting"}
    print("H2_POSTGREST_SIMULTANEOUS_MATCHMAKING_PASS")


if __name__ == "__main__":
    main()
