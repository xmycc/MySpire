#!/usr/bin/env python3
"""Automated STS2 full-instance effect verification driven by spire_cli & God Mode."""

from __future__ import annotations

import argparse
import json
import pathlib
import sys
import time
from typing import Dict, List, Optional

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

from effect_verifier.cli_driver import CaseSession, CliWorker, CliWorkerPool  # noqa: E402
from effect_verifier.models import CaseStatus, TestCaseResult  # noqa: E402
from effect_verifier.reporter import write_reports  # noqa: E402
from effect_verifier.suites_cards import load_cards, run_card_case  # noqa: E402
from effect_verifier.suites_events import build_event_items, run_event_item  # noqa: E402
from effect_verifier.suites_monsters import build_monster_items, run_monster_item  # noqa: E402
from effect_verifier.suites_potions import load_potions, run_potion_case  # noqa: E402
from effect_verifier.suites_powers import build_power_items, run_power_item  # noqa: E402
from effect_verifier.suites_relics import load_relics, run_relic_case, scan_implemented_relic_ids  # noqa: E402


DEFAULT_CLI = REPO_ROOT / "build-win32" / "Release" / "spire_cli.exe"
DEFAULT_DATA = REPO_ROOT / "Resources" / "data"
DEFAULT_OUT = REPO_ROOT / "reports"
ALL_SUITES = ["cards", "monsters", "powers", "potions", "relics", "events"]


def _resolve_cli(cli_arg: Optional[str]) -> str:
    if cli_arg:
        return str(pathlib.Path(cli_arg).resolve())
    candidates = [
        DEFAULT_CLI,
        REPO_ROOT / "build-win32" / "bin" / "spire_cli" / "Release" / "spire_cli.exe",
    ]
    for c in candidates:
        if c.exists():
            return str(c)
    raise FileNotFoundError(f"spire_cli.exe not found in {candidates}")


def _matches_filter(item_id: str, flt: Optional[str]) -> bool:
    if not flt:
        return True
    return flt.lower() in item_id.lower()


def _verify_determinism(cli_exe: str, data_dir: pathlib.Path, sample_results: List[TestCaseResult]) -> tuple[bool, str]:
    picks: List[TestCaseResult] = []
    seen_suites: set[str] = set()
    for r in sample_results:
        if r.suite not in seen_suites and r.status in (CaseStatus.PASS, CaseStatus.FAIL) and r.commands:
            picks.append(r)
            seen_suites.add(r.suite)
    if not picks:
        return True, "no sample cases"
    mismatches: List[str] = []
    w1 = CliWorker(cli_exe, str(data_dir))
    w2 = CliWorker(cli_exe, str(data_dir))
    try:
        for r in picks:
            s1, s2 = CaseSession(w1), CaseSession(w2)
            out1 = [s1.run(c).raw_lines for c in r.commands]
            out2 = [s2.run(c).raw_lines for c in r.commands]
            if out1 != out2:
                mismatches.append(r.case_id)
    finally:
        w1.close()
        w2.close()
    if mismatches:
        return False, f"mismatch on {mismatches}"
    return True, f"({len(picks)}/{len(picks)} cross-suite cases byte-for-byte identical)"


def _replay_single(cli_exe: str, data_dir: pathlib.Path, out_dir: pathlib.Path, case_id: str) -> int:
    report_path = out_dir / "effect_verification_report.json"
    if not report_path.exists():
        print(f"ERR report not found: {report_path} (run verify_all_effects.py first)")
        return 1
    data = json.loads(report_path.read_text(encoding="utf-8"))
    target = next((c for c in data.get("cases", []) if c.get("case_id") == case_id), None)
    if not target:
        print(f"ERR case_id not found: {case_id}")
        return 1
    print(f"REPLAY {case_id} ({target['name']}) prev_status={target['status']}")
    print(f"  summary: {target['summary']}")
    if target.get("expected"):
        print(f"  expected: {target['expected']}")
    if target.get("actual"):
        print(f"  actual:   {target['actual']}")
    print(f"  exec_cmd: {target['replay_cmd']}")
    w = CliWorker(cli_exe, str(data_dir))
    try:
        sess = CaseSession(w)
        last = None
        for cmd in target.get("commands", []):
            last = sess.run(cmd)
        if last and last.state:
            st = last.state
            print(f"  final_state: ph={st.phase} hp={st.player.hp}/{st.player.max_hp} blk={st.player.blk} e={st.player.energy}/{st.player.max_energy} g={st.player.gold} monsters={len(st.monsters)}")
    finally:
        w.close()
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Verify all STS2 cards/monsters/powers/potions/relics/events via spire_cli")
    parser.add_argument("--cli", help="Path to spire_cli.exe")
    parser.add_argument("--data", default=str(DEFAULT_DATA), help="Path to Resources/data")
    parser.add_argument("--out", default=str(DEFAULT_OUT), help="Output directory for reports")
    parser.add_argument("--suite", choices=ALL_SUITES + ["all"], default="all", help="Suite to run")
    parser.add_argument("--filter", help="Case-insensitive substring filter on entity ID")
    parser.add_argument("--workers", type=int, default=6, help="Parallel persistent spire_cli workers")
    parser.add_argument("--replay", help="Replay a specific case_id from the last JSON report")
    parser.add_argument("--verify-determinism", action="store_true", help="Re-run one sample per suite across two workers and compare raw output")
    parser.add_argument("--strict", action="store_true", help="Exit non-zero if any FAIL, UNIMPLEMENTED, or CRASH")
    parser.add_argument("--fail-on-bug", action="store_true", help="Exit non-zero if any FAIL or CRASH")
    args = parser.parse_args()

    cli_exe = _resolve_cli(args.cli)
    data_dir = pathlib.Path(args.data).resolve()
    out_dir = pathlib.Path(args.out).resolve()

    if args.replay:
        return _replay_single(cli_exe, data_dir, out_dir, args.replay)

    suites = ALL_SUITES if args.suite == "all" else [args.suite]
    pool = CliWorkerPool(cli_exe, str(data_dir), workers=args.workers)
    results: List[TestCaseResult] = []
    t0 = time.perf_counter()

    try:
        if "cards" in suites:
            items = [c for c in load_cards(data_dir) if _matches_filter(c["id"], args.filter)]
            st0 = time.perf_counter()
            res = pool.map(items, run_card_case)
            results.extend(res)
            print(f"[cards]    n={len(res):4d}  PASS={sum(r.status==CaseStatus.PASS for r in res):4d}  FAIL={sum(r.status==CaseStatus.FAIL for r in res):3d}  UNIMPL={sum(r.status==CaseStatus.UNIMPLEMENTED for r in res):3d}  SKIP={sum(r.status==CaseStatus.SKIP for r in res):2d}  CRASH={sum(r.status==CaseStatus.CRASH for r in res):2d}  ({time.perf_counter()-st0:.2f}s)")

        if "monsters" in suites:
            items = [it for it in build_monster_items(data_dir) if _matches_filter(str(it[1]["id"] if isinstance(it[1], dict) else it[1]), args.filter)]
            st0 = time.perf_counter()
            res = pool.map(items, run_monster_item)
            results.extend(res)
            print(f"[monsters] n={len(res):4d}  PASS={sum(r.status==CaseStatus.PASS for r in res):4d}  FAIL={sum(r.status==CaseStatus.FAIL for r in res):3d}  UNIMPL={sum(r.status==CaseStatus.UNIMPLEMENTED for r in res):3d}  SKIP={sum(r.status==CaseStatus.SKIP for r in res):2d}  CRASH={sum(r.status==CaseStatus.CRASH for r in res):2d}  ({time.perf_counter()-st0:.2f}s)")

        if "powers" in suites:
            items = [it for it in build_power_items(data_dir) if _matches_filter(str(it[1][0] if it[0]=="builtin" else it[1]["id"]), args.filter)]
            st0 = time.perf_counter()
            res = pool.map(items, run_power_item)
            results.extend(res)
            print(f"[powers]   n={len(res):4d}  PASS={sum(r.status==CaseStatus.PASS for r in res):4d}  FAIL={sum(r.status==CaseStatus.FAIL for r in res):3d}  UNIMPL={sum(r.status==CaseStatus.UNIMPLEMENTED for r in res):3d}  SKIP={sum(r.status==CaseStatus.SKIP for r in res):2d}  CRASH={sum(r.status==CaseStatus.CRASH for r in res):2d}  ({time.perf_counter()-st0:.2f}s)")

        if "potions" in suites:
            items = [p for p in load_potions(data_dir) if _matches_filter(p["id"], args.filter)]
            st0 = time.perf_counter()
            res = pool.map(items, run_potion_case)
            results.extend(res)
            print(f"[potions]  n={len(res):4d}  PASS={sum(r.status==CaseStatus.PASS for r in res):4d}  FAIL={sum(r.status==CaseStatus.FAIL for r in res):3d}  UNIMPL={sum(r.status==CaseStatus.UNIMPLEMENTED for r in res):3d}  SKIP={sum(r.status==CaseStatus.SKIP for r in res):2d}  CRASH={sum(r.status==CaseStatus.CRASH for r in res):2d}  ({time.perf_counter()-st0:.2f}s)")

        if "relics" in suites:
            impl_ids = scan_implemented_relic_ids(REPO_ROOT)
            items = [(r, r["id"] in impl_ids) for r in load_relics(data_dir) if _matches_filter(r["id"], args.filter)]
            st0 = time.perf_counter()
            res = pool.map(items, run_relic_case)
            results.extend(res)
            print(f"[relics]   n={len(res):4d}  PASS={sum(r.status==CaseStatus.PASS for r in res):4d}  FAIL={sum(r.status==CaseStatus.FAIL for r in res):3d}  UNIMPL={sum(r.status==CaseStatus.UNIMPLEMENTED for r in res):3d}  SKIP={sum(r.status==CaseStatus.SKIP for r in res):2d}  CRASH={sum(r.status==CaseStatus.CRASH for r in res):2d}  ({time.perf_counter()-st0:.2f}s)")

        if "events" in suites:
            items = [it for it in build_event_items(data_dir) if _matches_filter(it[1]["id"], args.filter)]
            st0 = time.perf_counter()
            res = pool.map(items, run_event_item)
            results.extend(res)
            print(f"[events]   n={len(res):4d}  PASS={sum(r.status==CaseStatus.PASS for r in res):4d}  FAIL={sum(r.status==CaseStatus.FAIL for r in res):3d}  UNIMPL={sum(r.status==CaseStatus.UNIMPLEMENTED for r in res):3d}  SKIP={sum(r.status==CaseStatus.SKIP for r in res):2d}  CRASH={sum(r.status==CaseStatus.CRASH for r in res):2d}  ({time.perf_counter()-st0:.2f}s)")
    finally:
        pool.close()

    det_ok: Optional[bool] = None
    det_note = ""
    if args.verify_determinism:
        det_ok, det_note = _verify_determinism(cli_exe, data_dir, results)
        print(f"[determinism] {'PASS' if det_ok else 'FAIL'} {det_note}")

    elapsed = time.perf_counter() - t0
    paths = write_reports(out_dir, results, elapsed, det_ok, det_note)
    n_fail = sum(r.status == CaseStatus.FAIL for r in results)
    n_unimpl = sum(r.status == CaseStatus.UNIMPLEMENTED for r in results)
    n_crash = sum(r.status == CaseStatus.CRASH for r in results)
    print(f"[DONE] total={len(results)} elapsed={elapsed:.2f}s fail={n_fail} unimpl={n_unimpl} crash={n_crash}")
    print(f"       JSON: {paths['json']}")
    print(f"       MD:   {paths['md']}")

    if args.strict and (n_fail or n_unimpl or n_crash or det_ok is False):
        return 1
    if args.fail_on_bug and (n_fail or n_crash or det_ok is False):
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
