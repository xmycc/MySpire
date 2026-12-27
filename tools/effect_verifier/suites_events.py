from __future__ import annotations

import json
import pathlib
import time
from typing import Any, Dict, List, Optional, Tuple

from .cli_driver import CaseSession
from .models import CaseStatus, TestCaseResult


def load_events(data_dir: pathlib.Path) -> List[Dict[str, Any]]:
    return json.loads((data_dir / "events.json").read_text(encoding="utf-8"))


def load_ancients(data_dir: pathlib.Path) -> List[Dict[str, Any]]:
    return json.loads((data_dir / "ancients.json").read_text(encoding="utf-8"))


def build_event_items(data_dir: pathlib.Path) -> List[Tuple[str, Dict[str, Any], Optional[int], Optional[Dict[str, Any]]]]:
    items: List[Tuple[str, Dict[str, Any], Optional[int], Optional[Dict[str, Any]]]] = []
    for ev in load_events(data_dir):
        for ci, ch in enumerate(ev.get("choices") or []):
            items.append(("event_choice", ev, ci, ch))
    for anc in load_ancients(data_dir):
        items.append(("ancient", anc, 0, None))
    return items


def run_event_item(
    sess: CaseSession,
    item: Tuple[str, Dict[str, Any], Optional[int], Optional[Dict[str, Any]]],
) -> TestCaseResult:
    t0 = time.perf_counter()
    kind, obj, ci, ch = item
    oid = obj["id"]

    if kind == "ancient":
        case_id = f"ancient:{oid}"
        name = obj.get("name", oid)

        def fin(st: CaseStatus, msg: str, exp: str = "", act: str = "") -> TestCaseResult:
            return TestCaseResult(
                case_id=case_id,
                suite="events",
                entity_id=oid,
                name=name,
                status=st,
                summary=msg,
                expected=exp,
                actual=act,
                commands=list(sess.commands),
                replay_cmd=sess.replay_cmd(),
                duration_ms=(time.perf_counter() - t0) * 1000.0,
            )

        res = sess.run_many(["n i ANC_" + oid, "god gold 500", f"god evt {oid}"])
        if res.crashed:
            return fin(CaseStatus.CRASH, f"Crash opening ancient {oid}: {res.err_lines}")
        if not res.ok or not res.state:
            return fin(CaseStatus.FAIL, f"Failed opening ancient {oid}: {res.err_lines}")
        st = res.state
        if st.phase not in ("NEOW", "EVT") or not st.event_choices:
            return fin(CaseStatus.FAIL, f"Ancient {oid} did not load choices", "NEOW/EVT with choices", f"ph={st.phase}, ch={len(st.event_choices)}")
        n_choices = len(st.event_choices)
        pick = sess.run("c 0 0")
        if pick.crashed:
            return fin(CaseStatus.CRASH, f"Crash choosing ancient {oid} boon 0: {pick.err_lines}")
        if not pick.ok:
            # Try another boon if choice 0 had a prerequisite
            pick = sess.run("c 0")
        if pick.state and pick.state.pick_deck_op:
            sess.run("k 0")
        if not pick.ok:
            return fin(CaseStatus.FAIL, f"Ancient {oid} boon 0 failed: {pick.err_lines}")
        return fin(CaseStatus.PASS, f"Ancient {oid} loaded ({n_choices} boons) & resolved boon 0")

    # event_choice
    assert ci is not None and ch is not None
    ch_id = ch.get("id", str(ci))
    eff = ch.get("effect", "")
    case_id = f"event:{oid}:{ch_id}"
    name = f"{obj.get('title', oid)} / {ch.get('label', ch_id)[:30]}"

    def fin(st: CaseStatus, msg: str, exp: str = "", act: str = "") -> TestCaseResult:
        return TestCaseResult(
            case_id=case_id,
            suite="events",
            entity_id=f"{oid}:{ch_id}",
            name=name,
            status=st,
            summary=msg,
            expected=exp,
            actual=act,
            commands=list(sess.commands),
            replay_cmd=sess.replay_cmd(),
            details={"effect": eff},
            duration_ms=(time.perf_counter() - t0) * 1000.0,
        )

    setup = [
        f"n i EVT_{oid}_{ci}",
        "c 0",
        "god hp 50 80",
        "god gold 500",
        "god pot fire_potion",
        "god rel vajra",
    ]
    sr = sess.run_many(setup)
    if sr.crashed or not sr.ok or not sr.state:
        return fin(CaseStatus.CRASH if sr.crashed else CaseStatus.FAIL, f"Setup failed: {sr.err_lines}")
    before = sr.state

    er = sess.run(f"god evt {oid} {ci} 0")
    if er.crashed:
        return fin(CaseStatus.CRASH, f"Crash executing event choice: {er.err_lines}")
    if not er.ok:
        return fin(CaseStatus.FAIL, f"Choice execution failed: {er.err_lines}", eff, "; ".join(er.err_lines))
    if er.state and er.state.pick_deck_op:
        kr = sess.run("k 0")
        if kr.crashed or not kr.ok:
            return fin(CaseStatus.CRASH if kr.crashed else CaseStatus.FAIL, f"Deck pick failed: {kr.err_lines}")
    after = sess.last_state
    if after is None:
        return fin(CaseStatus.FAIL, "Missing state after event choice")

    bp, ap = before.player, after.player
    fails: List[str] = []
    # Validate clear deterministic effect ops
    for part in eff.split(";"):
        part = part.strip()
        if not part:
            continue
        toks = part.split(":")
        op = toks[0]
        if op == "gain_gold" and len(toks) >= 2:
            try:
                want = int(toks[1])
                if want > 0 and ap.gold < bp.gold + want:
                    fails.append(f"gain_gold:{want} got {ap.gold - bp.gold}")
            except ValueError:
                pass
        elif op == "gain_max_hp" and len(toks) >= 2:
            try:
                want = int(toks[1])
                if want > 0 and ap.max_hp < bp.max_hp + want:
                    fails.append(f"gain_max_hp:{want} got {ap.max_hp - bp.max_hp}")
            except ValueError:
                pass
        elif op == "grant_specific_relic" and len(toks) >= 2:
            rid = toks[1]
            if rid not in ap.relics and len(ap.relics) <= len(bp.relics):
                fails.append(f"grant_specific_relic:{rid} not granted")
        elif op == "heal_flat" and len(toks) >= 2:
            try:
                if int(toks[1]) > 0 and ap.hp <= bp.hp and bp.hp < bp.max_hp:
                    fails.append(f"heal_flat:{toks[1]} hp={bp.hp}->{ap.hp}")
            except ValueError:
                pass
        elif op == "heal_percent" and len(toks) >= 2:
            try:
                if int(toks[1]) > 0 and ap.hp <= bp.hp and bp.hp < bp.max_hp:
                    fails.append(f"heal_percent:{toks[1]} hp={bp.hp}->{ap.hp}")
            except ValueError:
                pass
        elif op == "gain_random_potion" or op == "gain_specific_potion":
            if ap.potion_count <= bp.potion_count and bp.potion_count < bp.max_potion_slots:
                fails.append(f"{op} pot={bp.potion_count}->{ap.potion_count}")
        elif op == "pay_gold_relic_specific" and len(toks) >= 3:
            if ap.gold >= bp.gold:
                fails.append(f"{op} did not spend gold")

    if fails:
        return fin(CaseStatus.FAIL, "; ".join(fails), eff, f"hp={bp.hp}->{ap.hp},max={bp.max_hp}->{ap.max_hp},g={bp.gold}->{ap.gold},rel={len(bp.relics)}->{len(ap.relics)}")
    return fin(CaseStatus.PASS, f"OK ({eff[:45]})")
